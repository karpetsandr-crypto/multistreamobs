#include "ytads.h"
#include "secret.h"
#include "twitch.h"
#include "i18n.h"

#include <obs-module.h>
#include <util/platform.h>

#include <QCryptographicHash>
#include <QDateTime>
#include <QDesktopServices>
#include <QFile>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>

#include <mutex>

using twitch::form;
using twitch::http;
using twitch::Reply;

namespace ytads {
namespace {

const char *Scope = "https://www.googleapis.com/auth/youtube.force-ssl";
const char *TokenUrl = "https://oauth2.googleapis.com/token";
const char *FormType = "application/x-www-form-urlencoded";

QPointer<QObject> context;
std::function<void()> changed;
// Меняются только из потока интерфейса под замком: сетевые потоки читают копию.
QString clientId, clientSecret, refreshToken, message;
std::mutex dataLock, accessLock;
QString accessToken, accessFor;
qint64 accessUntil = 0;
QPointer<QTcpServer> server;
bool busy = false;
qint64 adEnds = 0;

QString configFile(const char *name)
{
	char *path = obs_module_config_path(name);
	const QString result = QString::fromUtf8(path);
	bfree(path);
	return result;
}

void save()
{
	const QString dir = configFile("");
	os_mkdirs(dir.toUtf8().constData());
	const QJsonObject data{{"clientId", clientId},
			       {"clientSecret", clientSecret},
			       {"token", sealSecret(refreshToken)}};
	// Запись через временный файл: сбой посреди сохранения не оставит пустой вход.
	QSaveFile file(configFile("youtube.json"));
	if (file.open(QIODevice::WriteOnly)) {
		file.write(QJsonDocument(data).toJson());
		file.commit();
	}
}

void load()
{
	QFile file(configFile("youtube.json"));
	if (!file.open(QIODevice::ReadOnly))
		return;
	const QJsonObject data = QJsonDocument::fromJson(file.readAll()).object();
	clientId = data["clientId"].toString();
	clientSecret = data["clientSecret"].toString();
	QString token = data["token"].toString();
	if (!token.isEmpty() && !isSealed(token))
		token.prepend("dpapi:"); // прошлая версия писала без пометки
	refreshToken = openSecret(token);
}

void setToken(const QString &token)
{
	std::lock_guard<std::mutex> lock(dataLock);
	refreshToken = token;
}

void say(const QString &text)
{
	message = text;
	blog(LOG_INFO, "[twitch-second] %s", text.toUtf8().constData());
	if (changed)
		changed();
}

QString googleError(const Reply &r)
{
	if (r.code == 0)
		return T("Ads.NoNetwork");
	const QJsonObject body = QJsonDocument::fromJson(r.body).object();
	QString text = body["error"].toObject()["message"].toString();
	if (text.isEmpty())
		text = body["error_description"].toString(body["error"].toString());
	return T("Ads.Error").arg(text.isEmpty() ? QString::number(r.code) : text);
}

QString randomString()
{
	quint32 data[8];
	QRandomGenerator::system()->fillRange(data);
	return QString::fromLatin1(QByteArray(reinterpret_cast<const char *>(data), sizeof(data))
					   .toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
}

void closeServer()
{
	if (server) {
		server->close();
		server->deleteLater();
		server = nullptr;
	}
}

void exchange(const QString &code, const QString &verifier, const QString &redirect)
{
	const QByteArray body = form({{"client_id", clientId},
				      {"client_secret", clientSecret},
				      {"code", code},
				      {"code_verifier", verifier},
				      {"grant_type", "authorization_code"},
				      {"redirect_uri", redirect}});
	say(T("Ads.SigningIn"));
	twitch::async([body] {
		const Reply r = http(TokenUrl, &body, FormType);
		twitch::post([r] {
			const QJsonObject data = QJsonDocument::fromJson(r.body).object();
			const QString token = data["refresh_token"].toString();
			if (!r.ok() || token.isEmpty()) {
				say(googleError(r));
				return;
			}
			// На экране Google разрешение можно снять галочкой.
			if (!data["scope"].toString().contains(Scope)) {
				say(T("Ads.NoScope"));
				return;
			}
			setToken(token);
			save();
			say(T("Ads.SignedIn"));
		});
	});
}

// ---------- Запросы к YouTube (в сетевом потоке) ----------

void expired()
{
	setToken(QString());
	save();
	say(T("Ads.Expired"));
}

// Заголовок с токеном доступа; пустой список — входа нет. Токен живёт час и переиспользуется.
QStringList authorize(QString *error = nullptr)
{
	QString id, secret, token;
	{
		std::lock_guard<std::mutex> lock(dataLock);
		id = clientId;
		secret = clientSecret;
		token = refreshToken;
	}
	if (token.isEmpty())
		return {};
	std::lock_guard<std::mutex> lock(accessLock);
	const qint64 now = QDateTime::currentSecsSinceEpoch();
	if (accessFor != token || now >= accessUntil) {
		const QByteArray body = form({{"client_id", id},
					      {"client_secret", secret},
					      {"refresh_token", token},
					      {"grant_type", "refresh_token"}});
		const Reply r = http(TokenUrl, &body, FormType);
		if (!r.ok()) {
			const bool revoked = r.body.contains("invalid_grant");
			if (revoked)
				twitch::post([] { expired(); });
			if (error)
				*error = revoked ? T("Ads.Expired") : googleError(r);
			return {};
		}
		const QJsonObject data = QJsonDocument::fromJson(r.body).object();
		accessToken = data["access_token"].toString();
		accessUntil = now + qMax(60, data["expires_in"].toInt(3600) - 120);
		accessFor = token;
	}
	return {"Authorization: Bearer " + accessToken};
}

Reply broadcasts(const QStringList &auth, const char *status)
{
	return http(QString("https://www.googleapis.com/youtube/v3/liveBroadcasts"
			    "?part=id,snippet,status&broadcastType=all&broadcastStatus=") +
			    status,
		    nullptr, nullptr, auth);
}

struct Result {
	QString text;
	bool ok = false;
};

Result request(int seconds)
{
	QString error;
	const QStringList auth = authorize(&error);
	if (auth.isEmpty())
		return {error.isEmpty() ? T("Ads.NeedSignIn") : error};
	const Reply list = broadcasts(auth, "active");
	if (!list.ok())
		return {googleError(list)};
	const QJsonArray items = QJsonDocument::fromJson(list.body)["items"].toArray();
	if (items.isEmpty())
		return {T("Ads.NotLive")};

	const QByteArray body = QJsonDocument(QJsonObject{{"cueType", "cueTypeAd"}, {"durationSecs", seconds}})
					.toJson(QJsonDocument::Compact);
	// Эфиров может идти несколько (например, горизонтальный и вертикальный): реклама во все.
	bool inserted = false;
	for (const QJsonValue &item : items) {
		const QString id = item["id"].toString();
		const Reply r = http("https://www.googleapis.com/youtube/v3/liveBroadcasts/cuepoint?id=" + id, &body,
				     "application/json", auth);
		if (r.ok())
			inserted = true;
		else
			error = googleError(r);
	}
	return inserted ? Result{T("Ads.Inserted").arg(seconds), true} : Result{error};
}

} // namespace

void init(QObject *owner, std::function<void()> onChanged)
{
	context = owner;
	changed = std::move(onChanged);
	load();
}

bool loadClientFile(const QString &path)
{
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly) || file.size() > 100000) {
		say(T("Ads.BadFile"));
		return false;
	}
	// Подходит только клиент типа «Desktop app»: у него раздел "installed".
	const QJsonObject data = QJsonDocument::fromJson(file.readAll())["installed"].toObject();
	const QString id = data["client_id"].toString(), secret = data["client_secret"].toString();
	if (id.isEmpty() || secret.isEmpty()) {
		say(T("Ads.BadFile"));
		return false;
	}
	{
		std::lock_guard<std::mutex> lock(dataLock);
		if (id != clientId)
			refreshToken.clear();
		clientId = id;
		clientSecret = secret;
	}
	save();
	say(T("Ads.FileLoaded"));
	return true;
}

bool hasClient()
{
	return !clientId.isEmpty();
}

bool signedIn()
{
	return hasClient() && !refreshToken.isEmpty();
}

void login()
{
	if (!context)
		return;
	if (!hasClient()) {
		say(T("Ads.NeedFile"));
		return;
	}
	closeServer();
	server = new QTcpServer(context);
	if (!server->listen(QHostAddress::LocalHost)) {
		say(T("Ads.NoPort"));
		closeServer();
		return;
	}
	const QString redirect = QString("http://127.0.0.1:%1").arg(server->serverPort());
	const QString verifier = randomString(), state = randomString();
	const QString challenge = QString::fromLatin1(
		QCryptographicHash::hash(verifier.toLatin1(), QCryptographicHash::Sha256)
			.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));

	QTcpServer *current = server;
	QObject::connect(current, &QTcpServer::newConnection, current, [current, redirect, verifier, state] {
		while (QTcpSocket *socket = current->nextPendingConnection()) {
			// Ответ должен уйти и после того, как сервер закрыт.
			socket->setParent(current->parent());
			QObject::connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
			QObject::connect(socket, &QTcpSocket::readyRead, current, [socket, redirect, verifier, state] {
				if (!socket->canReadLine())
					return;
				// GET /?state=...&code=... HTTP/1.1
				const QList<QByteArray> parts = socket->readLine().split(' ');
				const QUrlQuery query(QUrl::fromEncoded(parts.value(1)));
				// Посторонние запросы (значок сайта и чужие обращения) пропускаем.
				if (query.queryItemValue("state") != state) {
					socket->disconnectFromHost();
					return;
				}
				const QString code = query.queryItemValue("code", QUrl::FullyDecoded);
				const QByteArray page = "<!DOCTYPE html><meta charset=utf-8><h2>" +
							T(code.isEmpty() ? "Ads.PageFailed" : "Ads.PageDone")
								.toHtmlEscaped()
								.toUtf8() +
							"</h2>";
				socket->write("HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\n"
					      "Connection: close\r\nContent-Length: " +
					      QByteArray::number(page.size()) + "\r\n\r\n" + page);
				socket->disconnectFromHost();
				closeServer();
				if (code.isEmpty())
					say(T("Ads.Cancelled"));
				else
					exchange(code, verifier, redirect);
			});
		}
	});
	QTimer::singleShot(5 * 60 * 1000, current, [] {
		closeServer();
		say(T("Ads.Cancelled"));
	});

	QUrl url("https://accounts.google.com/o/oauth2/v2/auth");
	QByteArray query = form({{"client_id", clientId},
				 {"redirect_uri", redirect},
				 {"response_type", "code"},
				 {"scope", Scope},
				 {"state", state},
				 {"code_challenge", challenge},
				 {"code_challenge_method", "S256"},
				 {"access_type", "offline"},
				 {"prompt", "consent"}});
	url.setQuery(QString::fromLatin1(query), QUrl::StrictMode);
	say(T("Ads.InBrowser"));
	QDesktopServices::openUrl(url);
}

void logout()
{
	closeServer();
	setToken(QString());
	save();
	say(QString());
}

void insert(int seconds)
{
	if (!signedIn()) {
		say(T("Ads.NeedSignIn"));
		return;
	}
	// Двойное нажатие не должно ставить вторую рекламу поверх первой.
	if (busy || secondsLeft() > 0) {
		say(T("Ads.Already"));
		return;
	}
	seconds = qBound(15, seconds, 180);
	busy = true;
	say(T("Ads.Sending"));
	twitch::async([seconds] {
		const Result result = request(seconds);
		twitch::post([result, seconds] {
			busy = false;
			if (result.ok)
				adEnds = QDateTime::currentSecsSinceEpoch() + seconds;
			say(result.text);
		});
	});
}

bool findLive(Live &live, bool upcoming)
{
	const QStringList auth = authorize();
	if (auth.isEmpty())
		return false;
	for (const char *status : {"active", "upcoming"}) {
		if (!upcoming && qstrcmp(status, "upcoming") == 0)
			break;
		const Reply r = broadcasts(auth, status);
		if (!r.ok())
			return false;
		const QJsonValue item = QJsonDocument::fromJson(r.body)["items"][0];
		if (!item.isObject())
			continue;
		live.id = item["id"].toString();
		live.title = item["snippet"]["title"].toString();
		live.isPrivate = item["status"]["privacyStatus"].toString() == "private";
		return true;
	}
	return false;
}

int viewers(const QString &videoId)
{
	const QStringList auth = authorize();
	if (auth.isEmpty() || videoId.isEmpty())
		return -1;
	const Reply r = http("https://www.googleapis.com/youtube/v3/videos?part=liveStreamingDetails&id=" + videoId,
			     nullptr, nullptr, auth);
	// Число приходит строкой; его нет, если счётчик скрыт или зрителей ноль.
	bool ok = false;
	const int count = QJsonDocument::fromJson(r.body)["items"][0]["liveStreamingDetails"]["concurrentViewers"]
				  .toString()
				  .toInt(&ok);
	return r.ok() && ok ? count : -1;
}

int secondsLeft()
{
	return (int)qMax<qint64>(0, adEnds - QDateTime::currentSecsSinceEpoch());
}

QString statusText()
{
	return message;
}

} // namespace ytads
