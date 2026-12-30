#include "twitch.h"
#include "secret.h"
#include "i18n.h"
#include "version.h"

#include <obs-module.h>
#include <curl/curl.h>
#include <util/platform.h>

#include <QDesktopServices>
#include <QFile>
#include <QJsonDocument>
#include <QJsonValue>
#include <QJsonArray>
#include <QJsonObject>
#include <QPointer>
#include <QTimer>
#include <QUrl>

#include <atomic>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace twitch {
namespace {

QPointer<QObject> context;
Hooks hooks;
std::vector<std::function<void()>> listeners;
// Сетевые запросы: законченные убираются при следующем, остальные ждём при выходе.
struct Job {
	std::thread thread;
	std::shared_ptr<std::atomic<bool>> done;
};
std::vector<Job> threads;
std::mutex authLock;
std::atomic<bool> closing{false};

// channel:read:stream_key — чтобы ключ не приходилось копировать с сайта.
const char *Scopes = "channel:manage:broadcast channel:read:stream_key";

QString configFile(const char *name)
{
	char *path = obs_module_config_path(name);
	const QString result = QString::fromUtf8(path);
	bfree(path);
	return result;
}

QString field(obs_data_t *data, const char *name)
{
	return data ? QString::fromUtf8(obs_data_get_string(data, name)) : QString();
}

void status(const QString &text)
{
	if (hooks.status)
		hooks.status(text);
}

size_t collect(char *data, size_t size, size_t count, void *target)
{
	static_cast<QByteArray *>(target)->append(data, (qsizetype)(size * count));
	return size * count;
}

// OBS закрывается: незаконченные запросы прерываются, чтобы окно не висело.
int abortOnExit(void *, curl_off_t, curl_off_t, curl_off_t, curl_off_t)
{
	return closing ? 1 : 0;
}

} // namespace

// post == nullptr означает GET.
Reply http(const QString &url, const QByteArray *post, const char *type, const QStringList &headers, const char *method)
{
	Reply reply;
	CURL *curl = curl_easy_init();
	if (!curl)
		return reply;
	curl_slist *list = nullptr;
	for (const QString &h : headers)
		list = curl_slist_append(list, h.toUtf8().constData());
	if (post) {
		list = curl_slist_append(list, (QByteArray("Content-Type: ") + type).constData());
		curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, (long)post->size());
		curl_easy_setopt(curl, CURLOPT_COPYPOSTFIELDS, post->constData());
	}
	if (method)
		curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, method);
	const QByteArray address = url.toUtf8();
	curl_easy_setopt(curl, CURLOPT_URL, address.constData());
	curl_easy_setopt(curl, CURLOPT_HTTPHEADER, list);
	curl_easy_setopt(curl, CURLOPT_TIMEOUT, 10L);
	curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
	curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
	curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, abortOnExit);
	if (!post && !method) {
		curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
		curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 5L);
	}
	curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, collect);
	curl_easy_setopt(curl, CURLOPT_WRITEDATA, &reply.body);
	if (curl_easy_perform(curl) == CURLE_OK)
		curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &reply.code);
	curl_slist_free_all(list);
	curl_easy_cleanup(curl);
	return reply;
}

namespace {

void saveTokens(const QString &access, const QString &refresh)
{
	os_mkdirs(configFile("").toUtf8().constData());
	obs_data_t *d = obs_data_create();
	obs_data_set_string(d, "access", sealSecret(access).toUtf8().constData());
	obs_data_set_string(d, "refresh", sealSecret(refresh).toUtf8().constData());
	obs_data_save_json_safe(d, configFile("twitch_auth.json").toUtf8().constData(), "tmp", "bak");
	obs_data_release(d);
}

} // namespace

QByteArray form(std::initializer_list<std::pair<const char *, QString>> pairs)
{
	QByteArray body;
	for (const auto &p : pairs) {
		if (!body.isEmpty())
			body += '&';
		body += p.first;
		body += '=';
		body += QUrl::toPercentEncoding(p.second);
	}
	return body;
}

// Запрос к Twitch API от имени вошедшего пользователя. Обновляет токен, если старый истёк.
// Подставляет id канала вместо %ID%. code == 0 — нет входа или связи.
Reply helix(const QString &clientId, QString path, const QByteArray *json, const char *method)
{
	std::lock_guard<std::mutex> lock(authLock); // refresh-токен одноразовый
	obs_data_t *auth = obs_data_create_from_json_file_safe(configFile("twitch_auth.json").toUtf8().constData(), "bak");
	const bool plain = !field(auth, "access").isEmpty() && !isSealed(field(auth, "access"));
	QString access = openSecret(field(auth, "access"));
	const QString refresh = openSecret(field(auth, "refresh"));
	obs_data_release(auth);
	// Вход из прошлой версии перезаписывается зашифрованным (дважды — чтобы и копия .bak).
	if (plain) {
		saveTokens(access, refresh);
		saveTokens(access, refresh);
	}
	if (access.isEmpty() || clientId.isEmpty())
		return {};

	for (int attempt = 0; attempt < 2; attempt++) {
		const QStringList headers = {"Authorization: Bearer " + access, "Client-Id: " + clientId};
		const Reply user = http("https://api.twitch.tv/helix/users", nullptr, nullptr, headers);
		if (user.code == 401 && attempt == 0) {
			const QByteArray body = form({{"client_id", clientId},
						      {"grant_type", "refresh_token"},
						      {"refresh_token", refresh}});
			const Reply token = http("https://id.twitch.tv/oauth2/token", &body,
						 "application/x-www-form-urlencoded");
			if (!token.ok())
				return token;
			obs_data_t *d = obs_data_create_from_json(token.body.constData());
			access = field(d, "access_token");
			saveTokens(access, field(d, "refresh_token"));
			obs_data_release(d);
			continue;
		}
		if (!user.ok())
			return user;
		const QString id = QJsonDocument::fromJson(user.body)["data"][0]["id"].toString();
		path.replace("%ID%", id);
		return http("https://api.twitch.tv/helix/" + path, json, "application/json", headers, method);
	}
	return {};
}

void init(QObject *owner, const Hooks &h)
{
	context = owner;
	hooks = h;
	curl_global_init(CURL_GLOBAL_DEFAULT);
}

void listen(std::function<void()> loggedIn)
{
	listeners.push_back(loggedIn);
}

bool builtInClientId()
{
	return !QString(TSS_TWITCH_CLIENT_ID).isEmpty();
}

QString clientId()
{
	if (builtInClientId())
		return TSS_TWITCH_CLIENT_ID;
	return hooks.clientIdField ? hooks.clientIdField() : QString();
}

bool signedIn()
{
	return QFile::exists(configFile("twitch_auth.json"));
}

void async(std::function<void()> job)
{
	for (size_t i = 0; i < threads.size();) {
		if (!*threads[i].done) {
			i++;
			continue;
		}
		threads[i].thread.join();
		threads.erase(threads.begin() + i);
	}
	auto done = std::make_shared<std::atomic<bool>>(false);
	threads.push_back({std::thread([job, done] {
				   job();
				   *done = true;
			   }),
			   done});
}

void post(std::function<void()> action)
{
	if (context)
		QMetaObject::invokeMethod(context.data(), action, Qt::QueuedConnection);
}

void shutdown()
{
	closing = true;
	for (Job &job : threads)
		job.thread.join();
	threads.clear();
	listeners.clear();
	curl_global_cleanup();
}

void refreshAccount()
{
	const QString id = clientId();
	async([id] {
		const Reply user = helix(id, "users");
		if (!user.ok())
			return;
		const QString login = QJsonDocument::fromJson(user.body)["data"][0]["login"].toString();
		// Старый вход без права на ключ вернёт ошибку: тогда ключ остаётся как был.
		const Reply r = helix(id, "streams/key?broadcaster_id=%ID%");
		const QString key = r.ok() ? QJsonDocument::fromJson(r.body)["data"][0]["stream_key"].toString()
					   : QString();
		post([login, key] {
			if (hooks.account)
				hooks.account(login, key);
			status(key.isEmpty() ? T("Twitch.NoKey") : T("Twitch.Done"));
		});
	});
}

void login()
{
	const QString id = clientId();
	if (id.isEmpty()) {
		status(T("Twitch.NoClientId"));
		return;
	}
	status(T("Twitch.Requesting"));
	async([id] {
		const QByteArray body = form({{"client_id", id}, {"scopes", Scopes}});
		const Reply r = http("https://id.twitch.tv/oauth2/device", &body, "application/x-www-form-urlencoded");
		obs_data_t *d = obs_data_create_from_json(r.body.constData());
		const QString device = field(d, "device_code");
		const QString code = field(d, "user_code");
		const QString url = field(d, "verification_uri");
		obs_data_release(d);
		if (!r.ok() || device.isEmpty()) {
			post([] { status(T("Twitch.NoCode")); });
			return;
		}
		post([id, device, code, url] {
			QDesktopServices::openUrl(QUrl(url));
			status(T("Twitch.Confirm").arg(code));
			// Проверяем каждые 5 секунд, не дольше 10 минут. Новая попытка отменяет старую.
			static QPointer<QTimer> current;
			delete current.data();
			auto *poll = new QTimer(context);
			current = poll;
			auto *tries = new int(0);
			QObject::connect(poll, &QObject::destroyed, [tries] { delete tries; });
			QObject::connect(poll, &QTimer::timeout, context.data(), [poll, tries, id, device] {
				if (++*tries > 120) {
					status(T("Twitch.Timeout"));
					poll->deleteLater();
					return;
				}
				const QByteArray body = form({{"client_id", id},
							      {"scopes", Scopes},
							      {"device_code", device},
							      {"grant_type", "urn:ietf:params:oauth:grant-type:device_code"}});
				QPointer<QTimer> guard(poll);
				async([body, guard] {
					const Reply r = http("https://id.twitch.tv/oauth2/token", &body,
							     "application/x-www-form-urlencoded");
					if (!r.ok())
						return; // пользователь ещё не подтвердил
					obs_data_t *d = obs_data_create_from_json(r.body.constData());
					{
						std::lock_guard<std::mutex> lock(authLock);
						saveTokens(field(d, "access_token"), field(d, "refresh_token"));
					}
					obs_data_release(d);
					post([guard] {
						if (guard)
							guard->deleteLater();
						status(T("Twitch.Done"));
						refreshAccount();
						for (const auto &listener : listeners)
							listener();
					});
				});
			});
			poll->start(5000);
		});
	});
}

} // namespace twitch
