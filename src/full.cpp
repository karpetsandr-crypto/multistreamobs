#include "full.h"
#include "ui.h"
#include "i18n.h"
#include "twitch.h"
#include "youtube.h"
#include "ytads.h"
#include "secret.h"
#include "obsdialog.h"

#include <obs-module.h>
#include <obs-frontend-api.h>
#include <util/platform.h>

#include <QCheckBox>
#include <QApplication>
#include <QComboBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QElapsedTimer>
#include <QFile>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QFormLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QSpinBox>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <utility>
#include <vector>

using twitch::helix;
using twitch::http;
using twitch::Reply;

namespace {

FullHooks hooks;
QPointer<QWidget> page;
obs_hotkey_id markKey = OBS_INVALID_HOTKEY_ID;

struct Ui {
	QLineEdit *tgToken, *tgChat, *discord, *youtube, *markText;
	QPlainTextEdit *message, *manual;
	QCheckBox *announce, *linkYoutube, *linkTwitch, *syncTitle;
	QSpinBox *delay;
	QLabel *status, *dayStatus, *marks, *infoStatus;
	QComboBox *title, *category;
	QLineEdit *tags;
	QPushButton *saveInfo;
	QWidget *adRow;
	QComboBox *adLength;
	QPushButton *adButton, *adLogin, *adLogout;
	QLabel *adStatus, *adDayStatus;
} ui;

// Название из окна трансляции OBS. Действует до конца эфира, но не дольше шести часов.
QString pickedTitle;
QDateTime pickedAt;

QString youtubePicked()
{
	return pickedAt.isValid() && pickedAt.secsTo(QDateTime::currentDateTime()) < 6 * 3600 ? pickedTitle : QString();
}

void setStatus(const QString &text)
{
	if (page) {
		// Видно и там, где нажимали тест, и на вкладке эфира.
		ui.status->setText(text);
		ui.dayStatus->setText(text);
	}
	blog(LOG_INFO, "[twitch-second] %s", text.toUtf8().constData());
}

template<typename F> void onUi(F action)
{
	if (page)
		QMetaObject::invokeMethod(page.data(), action, Qt::QueuedConnection);
}

QString configFile(const char *name)
{
	char *path = obs_module_config_path(name);
	const QString result = QString::fromUtf8(path);
	bfree(path);
	return result;
}

void save();
void loadInfo();

// Из «@имя», «имя» или готового адреса получается постоянная ссылка на текущий эфир.
QString youtubeLink(QString value)
{
	value = value.trimmed();
	if (value.isEmpty() || value.startsWith("http://") || value.startsWith("https://"))
		return value;
	if (value.contains("youtube.com/") || value.contains("youtu.be/"))
		return "https://" + value;
	while (value.startsWith('@'))
		value.remove(0, 1);
	return "https://youtube.com/@" + value + "/live";
}

QString field(obs_data_t *data, const char *name)
{
	return data ? QString::fromUtf8(obs_data_get_string(data, name)) : QString();
}

QByteArray toJson(const char *key1, const QString &value1, const char *key2 = nullptr, const QString &value2 = {})
{
	obs_data_t *d = obs_data_create();
	obs_data_set_string(d, key1, value1.toUtf8().constData());
	if (key2)
		obs_data_set_string(d, key2, value2.toUtf8().constData());
	const QByteArray json = obs_data_get_json(d);
	obs_data_release(d);
	return json;
}

// YouTube — основная площадка: название и ссылка на эфир берутся оттуда.
// error объясняет, почему названия нет.
bool youtubeLive(const QString &page, QString &link, QString &title, bool upcoming = false, QString *error = nullptr)
{
	// Кто вошёл в YouTube, тому название и ссылку отдаёт сам YouTube — видно и эфиры «по ссылке».
	ytads::Live live;
	if (ytads::findLive(live, upcoming) && !live.isPrivate) {
		link = "https://youtu.be/" + live.id;
		title = live.title;
		return true;
	}
	if (page.isEmpty()) {
		if (error)
			*error = T("Announce.NoYoutube");
		return false;
	}
	const Reply r = http(page, nullptr, nullptr,
			     {"User-Agent: Mozilla/5.0 (Windows NT 10.0; Win64; x64)", "Accept-Language: en",
			      "Cookie: SOCS=CAI"}); // без него в Европе открывается окно согласия
	blog(LOG_INFO, "[twitch-second] YouTube %s: HTTP %ld, %d bytes", page.toUtf8().constData(), r.code,
	     (int)r.body.size());
	if (!r.ok()) {
		if (error)
			*error = T("Announce.YoutubeError").arg(r.code);
		return false;
	}
	QString id;
	if (!youtubeParseLive(QString::fromUtf8(r.body), id, title, upcoming)) {
		if (error)
			*error = T("Announce.NoYoutube");
		return false;
	}
	link = "https://youtu.be/" + id;
	return true;
}

// Категории на странице YouTube нет — она остаётся из Twitch.
bool channelInfo(const QString &clientId, QString &title, QString &game)
{
	const Reply r = helix(clientId, "channels?broadcaster_id=%ID%");
	if (!r.ok())
		return false;
	const QJsonValue channel = QJsonDocument::fromJson(r.body)["data"][0];
	title = channel["title"].toString();
	game = channel["game_name"].toString();
	return true;
}

// ---------- Эфир Twitch: название, категория, теги ----------

void infoStatus(const QString &text)
{
	if (page)
		ui.infoStatus->setText(text);
}

QString apiError(const Reply &r)
{
	if (r.code == 401 || r.code == 0)
		return T("Info.Relogin");
	const QString message = QJsonDocument::fromJson(r.body)["message"].toString();
	return T("Info.Error").arg(message.isEmpty() ? QString::number(r.code) : message);
}

// Последние значения остаются в выпадающем списке.
void remember(QComboBox *box, const QString &text, const QVariant &data = {})
{
	if (text.isEmpty())
		return;
	const int old = box->findText(text);
	if (old >= 0)
		box->removeItem(old);
	box->insertItem(0, text, data);
	while (box->count() > 8)
		box->removeItem(box->count() - 1);
	box->setCurrentIndex(0);
}

void loadInfo()
{
	const QString clientId = twitch::clientId();
	infoStatus(T("Info.Loading"));
	twitch::async([clientId] {
		const Reply r = helix(clientId, "channels?broadcaster_id=%ID%");
		onUi([r] {
			if (!r.ok()) {
				infoStatus(apiError(r));
				return;
			}
			const QJsonValue channel = QJsonDocument::fromJson(r.body)["data"][0];
			remember(ui.title, channel["title"].toString());
			remember(ui.category, channel["game_name"].toString(), channel["game_id"].toString());
			QStringList tags;
			for (const QJsonValue &tag : channel["tags"].toArray())
				tags << tag.toString();
			ui.tags->setText(tags.join(", "));
			infoStatus(QString());
		});
	});
}

void saveInfo();

// Поиск Twitch отдаёт похожие названия вперемешку: точное совпадение и начинающиеся так же ставим выше.
int categoryRank(const QString &name, const QString &query)
{
	if (name.compare(query, Qt::CaseInsensitive) == 0)
		return 0;
	return name.startsWith(query, Qt::CaseInsensitive) ? 1 : 2;
}

// thenSave: поиск начат из «Сохранить», и при точном совпадении категория ставится сразу.
void findCategory(bool thenSave = false)
{
	const QString clientId = twitch::clientId();
	const QString query = ui.category->currentText().trimmed();
	if (query.isEmpty())
		return;
	infoStatus(T("Info.Searching"));
	twitch::async([clientId, query, thenSave] {
		const QString encoded = QString::fromLatin1(QUrl::toPercentEncoding(query));
		const Reply r = helix(clientId, "search/categories?first=100&query=" + encoded);
		// Запрос по точному названию: в поиске нужная игра может оказаться далеко.
		const Reply exact = helix(clientId, "games?name=" + encoded);
		onUi([r, exact, query, thenSave] {
			if (!r.ok()) {
				infoStatus(apiError(r));
				return;
			}
			std::vector<std::pair<QString, QString>> found; // название, id
			auto add = [&found](const Reply &reply) {
				for (const QJsonValue &item : QJsonDocument::fromJson(reply.body)["data"].toArray()) {
					const std::pair<QString, QString> game{item["name"].toString(),
									       item["id"].toString()};
					if (std::find(found.begin(), found.end(), game) == found.end())
						found.push_back(game);
				}
			};
			if (exact.ok())
				add(exact);
			add(r);
			if (found.empty()) {
				infoStatus(T("Info.NoCategory"));
				return;
			}
			std::stable_sort(found.begin(), found.end(), [&query](const auto &a, const auto &b) {
				return categoryRank(a.first, query) < categoryRank(b.first, query);
			});
			// Весь найденный список; прежние варианты вернутся после сохранения.
			ui.category->clear();
			for (const auto &game : found)
				ui.category->addItem(game.first, game.second);
			ui.category->setCurrentIndex(0);
			if (thenSave && categoryRank(found.front().first, query) == 0) {
				saveInfo();
				return;
			}
			infoStatus(T("Info.Choose"));
			ui.category->showPopup();
		});
	});
}

void saveInfo()
{
	const QString clientId = twitch::clientId();
	const QString title = ui.title->currentText().trimmed();
	const QString game = ui.category->currentText().trimmed();
	const int index = ui.category->findText(game, Qt::MatchFixedString);
	if (title.isEmpty()) {
		infoStatus(T("Info.NoTitle"));
		return;
	}
	const bool unknownGame = !game.isEmpty() && index < 0; // вписана вручную
	QJsonArray tags;
	QStringList sent;
	static const QRegularExpression separators("[,\\s#]+"), extra("[^\\p{L}\\p{N}]");
	for (QString tag : ui.tags->text().split(separators, Qt::SkipEmptyParts)) {
		tag.remove(extra);
		if (!tag.isEmpty() && tags.size() < 10 && !sent.contains(tag.left(25), Qt::CaseInsensitive)) {
			sent << tag.left(25);
			tags.append(sent.last());
		}
	}
	// Незнакомая категория не должна мешать сохранить название и теги.
	QJsonObject body{{"title", title.left(140)}, {"tags", tags}};
	if (index >= 0)
		body["game_id"] = ui.category->itemData(index).toString();
	const QByteArray json = QJsonDocument(body).toJson(QJsonDocument::Compact);

	infoStatus(T("Info.Saving"));
	ui.saveInfo->setEnabled(false);
	const QString gameId = body["game_id"].toString();
	twitch::async([clientId, json, title, game, gameId, sent, unknownGame] {
		const Reply r = helix(clientId, "channels?broadcaster_id=%ID%", &json, "PATCH");
		onUi([r, title, game, gameId, sent, unknownGame] {
			ui.saveInfo->setEnabled(true);
			if (!r.ok()) {
				infoStatus(apiError(r));
				return;
			}
			remember(ui.title, title);
			ui.tags->setText(sent.join(", "));
			if (unknownGame) {
				findCategory(true);
				return;
			}
			remember(ui.category, game, gameId);
			save();
			infoStatus(T("Info.Saved") + (sent.isEmpty() ? QString() : "\n" + T("Info.SavedTags").arg(sent.join(", "))));
		});
	});
}

// ---------- Название Twitch вслед за YouTube ----------

void patchTitle(const QString &clientId, const QString &title) // из сетевого потока
{
	const QByteArray json = QJsonDocument(QJsonObject{{"title", title.left(140)}}).toJson(QJsonDocument::Compact);
	const Reply r = helix(clientId, "channels?broadcaster_id=%ID%", &json, "PATCH");
	onUi([r, title] {
		if (!r.ok()) {
			setStatus(apiError(r));
			return;
		}
		remember(ui.title, title);
		save();
		setStatus(T("Sync.Done").arg(title));
	});
}

// Запасной путь для тех, кто стримит по ключу без окна трансляции: название со страницы канала.
void syncTitle()
{
	const QString clientId = twitch::clientId();
	const QString channel = youtubeLink(ui.youtube->text());
	twitch::async([clientId, channel] {
		QString link, title;
		if (youtubeLive(channel, link, title))
			patchTitle(clientId, title);
	});
}

// Следит за окном трансляции YouTube в OBS: после «Создать» забирает название.
class DialogWatch : public QObject {
public:
	bool eventFilter(QObject *object, QEvent *event) override
	{
		if (event->type() != QEvent::Show || !isYoutubeDialog(object))
			return false;
		auto *dialog = qobject_cast<QDialog *>(object);
		if (!dialog || dialog->property("tssWatched").toBool())
			return false;
		dialog->setProperty("tssWatched", true);
		QObject::connect(dialog, &QDialog::finished, page.data(), [dialog](int result) {
			const QString title = result == QDialog::Accepted ? youtubeDialogTitle(dialog) : QString();
			if (title.isEmpty())
				return;
			pickedTitle = title;
			pickedAt = QDateTime::currentDateTime();
			blog(LOG_INFO, "[twitch-second] YouTube title taken from the OBS dialog");
			if (ui.syncTitle->isChecked() && twitch::signedIn()) {
				const QString clientId = twitch::clientId();
				twitch::async([clientId, title] { patchTitle(clientId, title); });
			}
		});
		return false;
	}
} dialogWatch;

// ---------- Анонс ----------

struct Announce {
	QString clientId, tgToken, tgChat, discord, channel, youtube, twitch, picked, text;
	bool wantYoutube = false, signedIn = false;
};

Announce readAnnounce()
{
	Announce a;
	a.clientId = twitch::clientId();
	a.tgToken = ui.tgToken->text().trimmed();
	a.tgChat = ui.tgChat->text().trimmed();
	a.discord = ui.discord->text().trimmed();
	// Без галочки (или без ника) строка со ссылкой убирается из анонса.
	a.channel = youtubeLink(ui.youtube->text());
	a.picked = youtubePicked();
	a.wantYoutube = ui.linkYoutube->isChecked();
	a.signedIn = ytads::signedIn();
	if (a.wantYoutube)
		a.youtube = a.channel;
	if (ui.linkTwitch->isChecked() && !hooks.twitchNick().isEmpty())
		a.twitch = "https://twitch.tv/" + hooks.twitchNick();
	a.text = ui.message->toPlainText();
	return a;
}

QString render(const Announce &a, const QString &title, const QString &game)
{
	QStringList lines;
	for (QString line : a.text.split('\n')) {
		// Строки, для которых нет данных, убираются целиком.
		if ((a.youtube.isEmpty() && line.contains("{youtube}")) || (a.twitch.isEmpty() && line.contains("{twitch}")) ||
		    (title.isEmpty() && line.contains("{title}")) ||
		    (game.isEmpty() && line.contains("{game}")))
			continue;
		line.replace("{youtube}", a.youtube).replace("{twitch}", a.twitch);
		line.replace("{game}", game).replace("{title}", title);
		lines << line;
	}
	return lines.join('\n');
}

// send == false только показывает, что будет отправлено.
void announce(bool send, bool test = false)
{
	const Announce a = readAnnounce();
	setStatus(send ? T("Announce.Sending") : T("Announce.Previewing"));
	twitch::async([a, send, test] {
		QString title, game;
		const bool fromTwitch = channelInfo(a.clientId, title, game);
		Announce now = a;
		QString link, youtubeTitle, youtubeError;
		// Предпросмотр и тест видят и запланированную трансляцию.
		const bool onYoutube = youtubeLive(a.channel, link, youtubeTitle, !send || test, &youtubeError);
		// Канал YouTube указан — название только оттуда, из Twitch не подставляется.
		if (!a.channel.isEmpty() || a.signedIn)
			title = youtubeTitle;
		// Название, выбранное в окне OBS, точнее и есть ещё до начала эфира.
		if (!a.picked.isEmpty())
			title = a.picked;
		if (onYoutube) {
			if (now.wantYoutube)
				now.youtube = link; // прямая ссылка на этот эфир
		}
		const QString text = render(now, title, game);
		QStringList result;
		if (!youtubeError.isEmpty() && a.picked.isEmpty())
			result << youtubeError;
		if (!fromTwitch && !onYoutube)
			result << T("Announce.NoTwitch");
		if (send) {
			if (!a.tgToken.isEmpty() && !a.tgChat.isEmpty()) {
				const QByteArray body = toJson("chat_id", a.tgChat, "text", text);
				const Reply r = http("https://api.telegram.org/bot" + a.tgToken + "/sendMessage", &body,
						     "application/json");
				result << (r.ok() ? T("Announce.Sent").arg("Telegram") : T("Announce.Failed").arg("Telegram").arg(r.code));
			}
			if (!a.discord.isEmpty()) {
				const QByteArray body = toJson("content", text);
				const Reply r = http(a.discord, &body, "application/json");
				result << (r.ok() ? T("Announce.Sent").arg("Discord") : T("Announce.Failed").arg("Discord").arg(r.code));
			}
		}
		const QString summary = result.isEmpty() ? T("Done") : result.join(", ");
		onUi([send, text, summary] {
			setStatus(T("Announce.Result").arg(summary));
			if (!send)
				QMessageBox::information(page, T("Announce.PreviewTitle"), text);
		});
	});
}

// Тест публикуется по-настоящему, поэтому сначала спрашиваем.
void testAnnounce()
{
	const Announce a = readAnnounce();
	if ((a.tgToken.isEmpty() || a.tgChat.isEmpty()) && a.discord.isEmpty()) {
		setStatus(T("Announce.NoTarget"));
		return;
	}
	if (QMessageBox::question(page, T("Announce.Test"), T("Announce.TestConfirm")) == QMessageBox::Yes) {
		save();
		announce(true, true);
	}
}

// ---------- Эфир: метки и отчёт ----------

struct Totals {
	uint64_t bytes = 0;
	int frames = 0, dropped = 0;
	qint64 firstSecond = -1, lastSecond = 0;

	void sample(obs_output_t *output, qint64 second)
	{
		if (!output || !obs_output_active(output))
			return;
		if (firstSecond < 0)
			firstSecond = second;
		lastSecond = second;
		bytes = obs_output_get_total_bytes(output);
		frames = obs_output_get_total_frames(output);
		dropped = obs_output_get_frames_dropped(output);
	}
};

struct Mark {
	qint64 second;
	QString label;
};

struct Session {
	bool live = false, announcePending = false, synced = false;
	qint64 nextSync = 20;
	QElapsedTimer clock;
	QDateTime started;
	Totals youtube, twitch;
	std::vector<Mark> marks;
	uint32_t lagged = 0;
} session;
qint64 lastAnnounce = 0;

QString hms(qint64 s)
{
	return QString("%1:%2:%3")
		.arg(s / 3600, 2, 10, QChar('0'))
		.arg(s / 60 % 60, 2, 10, QChar('0'))
		.arg(s % 60, 2, 10, QChar('0'));
}

QString row(const QString &name, const Totals &t)
{
	if (t.firstSecond < 0)
		return QString("<tr><td>%1</td><td colspan=4>%2</td></tr>").arg(name, T("Report.NotStarted"));
	const qint64 seconds = t.lastSecond - t.firstSecond;
	return QString("<tr><td>%1</td><td>%2</td><td>%3</td><td>%4 (%5%)</td><td>%6</td></tr>")
		.arg(name, hms(seconds))
		.arg(T("Fmt.Kbps").arg(seconds > 0 ? t.bytes * 8 / 1000 / seconds : 0))
		.arg(t.dropped)
		.arg(t.frames > 0 ? 100.0 * t.dropped / t.frames : 0.0, 0, 'f', 1)
		.arg(T("Fmt.MB").arg(t.bytes / 1048576.0, 0, 'f', 1));
}

void writeReport()
{
	// Тайм-коды считаются от начала записи YouTube (или Twitch, если YouTube не запускался).
	const qint64 zero = session.youtube.firstSecond >= 0 ? session.youtube.firstSecond : 0;
	QString codes = "00:00:00 " + T("Report.Start") + "\n";
	for (const Mark &m : session.marks)
		if (m.second > zero)
			codes += hms(m.second - zero) + " " + m.label + "\n";

	const QString dir = configFile("reports");
	os_mkdirs(dir.toUtf8().constData());
	QFile file(dir + "/" + session.started.toString("yyyy-MM-dd_HH-mm-ss") + ".html");
	if (!file.open(QIODevice::WriteOnly)) {
		setStatus(T("Report.Failed"));
		return;
	}
	QString html = "<!DOCTYPE html><meta charset=utf-8><title>" + T("Report.Title") +
		       "</title><style>body{font:16px sans-serif;margin:30px}td,th{border:1px solid #ccc;"
		       "padding:6px 12px}table{border-collapse:collapse}</style>";
	html += "<h1>" + T("Report.Heading").arg(session.started.toString("dd.MM.yyyy HH:mm")) + "</h1>";
	html += "<table><tr><th></th><th>" + T("Report.Duration") + "</th><th>" + T("Report.AvgBitrate") +
		"</th><th>" + T("Stats.Dropped") + "</th><th>" + T("Stats.Sent") + "</th></tr>";
	html += row("YouTube", session.youtube) + row("Twitch", session.twitch) + "</table>";
	html += "<p>" + T("Report.Lag").arg(obs_get_lagged_frames() - session.lagged) + "</p>";
	html += "<h2>" + T("Report.Codes") + "</h2><pre>" + codes.toHtmlEscaped() + "</pre>";
	html += "<p>" + T("Report.Chapters") + "</p>";
	file.write(html.toUtf8());
	setStatus(T("Report.Saved"));
}

void updateMarks()
{
	QStringList lines;
	for (const Mark &m : session.marks)
		lines << hms(m.second) + " " + m.label;
	ui.marks->setText(lines.join('\n'));
}

void onMarkKey(void *, obs_hotkey_id, obs_hotkey_t *, bool pressed)
{
	if (pressed)
		onUi([] { fullAddMark(QString()); });
}

// ---------- Чек-лист ----------

bool micOn()
{
	for (uint32_t channel = 3; channel <= 6; channel++) {
		obs_source_t *source = obs_get_output_source(channel);
		const bool on = source && !obs_source_muted(source);
		obs_source_release(source);
		if (on)
			return true;
	}
	return false;
}

void checklist()
{
	QDialog dialog(page);
	dialog.setWindowTitle(T("Check.Title"));
	auto *layout = new QVBoxLayout(&dialog);
	auto check = [&](bool ok, const QString &text) {
		layout->addWidget(new QLabel((ok ? "✅ " : "❌ ") + text, &dialog));
	};
	obs_source_t *scene = obs_frontend_get_current_scene();
	check(micOn(), T("Check.Mic"));
	check(scene, T("Check.Scene").arg(scene ? QString::fromUtf8(obs_source_get_name(scene)) : T("Check.NoScene")));
	obs_source_release(scene);
	check(hooks.hasTwitchKey(), T("Check.Key"));
	check(obs_frontend_replay_buffer_active(), T("Check.Replay"));

	for (const QString &item : ui.manual->toPlainText().split('\n', Qt::SkipEmptyParts))
		layout->addWidget(new QCheckBox(item, &dialog));

	auto *buttons = new QDialogButtonBox(&dialog);
	buttons->addButton(T("Check.Start"), QDialogButtonBox::AcceptRole);
	buttons->addButton(T("Cancel"), QDialogButtonBox::RejectRole);
	QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
	QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
	layout->addWidget(buttons);
	if (dialog.exec() == QDialog::Accepted && !obs_frontend_streaming_active())
		obs_frontend_streaming_start();
}

// ---------- Реклама YouTube ----------

QPointer<QDialog> adGuide;
QPointer<QLabel> adGuideStatus;

void chooseClientFile(QWidget *parent)
{
	const QString path = QFileDialog::getOpenFileName(parent, T("Ads.ChooseFile"), QString(), "JSON (*.json)");
	if (!path.isEmpty())
		ytads::loadClientFile(path);
}

void updateAds()
{
	if (!page)
		return;
	const bool ready = ytads::signedIn();
	const int left = ytads::secondsLeft();
	ui.adRow->setVisible(ready);
	ui.adDayStatus->setVisible(ready);
	ui.adButton->setEnabled(left == 0);
	ui.adButton->setText(left > 0 ? T("Ads.Running").arg(left) : T("Ads.Show"));
	ui.adDayStatus->setText(ytads::statusText());
	ui.adStatus->setText(ytads::statusText().isEmpty() && ready ? T("Ads.SignedIn") : ytads::statusText());
	ui.adLogout->setVisible(ready);
	if (adGuide) {
		adGuideStatus->setText(ui.adStatus->text());
	}
}

// Пошаговая настройка прямо в OBS. Окно не блокирует работу: по пути нужен браузер.
void showAdGuide()
{
	if (adGuide) {
		adGuide->raise();
		adGuide->activateWindow();
		return;
	}
	auto *dialog = new QDialog(static_cast<QWidget *>(obs_frontend_get_main_window()));
	adGuide = dialog;
	dialog->setAttribute(Qt::WA_DeleteOnClose);
	dialog->setWindowTitle(T("Ads.Guide"));
	dialog->setStyleSheet(uiStyle());
	dialog->resize(500, 640);

	auto *body = new QWidget(dialog);
	auto *layout = new QVBoxLayout(body);
	auto text = [body](QVBoxLayout *into, const char *key, const char *name = nullptr) {
		auto *label = new QLabel(T(key), body);
		label->setWordWrap(true);
		label->setTextFormat(Qt::RichText);
		label->setTextInteractionFlags(Qt::TextBrowserInteraction);
		label->setOpenExternalLinks(true);
		if (name)
			label->setObjectName(name);
		into->addWidget(label);
		return label;
	};
	auto button = [body](QVBoxLayout *into, const char *key, std::function<void()> action) {
		auto *b = new QPushButton(T(key), body);
		QObject::connect(b, &QPushButton::clicked, body, [action] { action(); });
		into->addWidget(b);
		return b;
	};

	text(layout, "Ads.GIntro", "muted");
	text(layout, "Ads.GStep1", "big");
	text(layout, "Ads.GText1");
	text(layout, "Ads.GStep2", "big");
	text(layout, "Ads.GText2");
	text(layout, "Ads.GStep3", "big");
	text(layout, "Ads.GText3");
	button(layout, "Ads.ChooseFile", [dialog] { chooseClientFile(dialog); });
	button(layout, "Ads.SignIn", [] { ytads::login(); })->setObjectName("primary");
	adGuideStatus = text(layout, "Ads.GIntro", "muted");
	text(layout, "Ads.GUse");

	auto *help = new QWidget(body);
	auto *helpLayout = new QVBoxLayout(help);
	text(helpLayout, "Ads.GHelp");
	layout->addWidget(uiSection(T("Ads.GHelpTitle"), help, false));
	layout->addStretch();

	auto *outer = new QVBoxLayout(dialog);
	outer->addWidget(uiScroll(body));
	updateAds();
	dialog->show();
}

// ---------- Настройки и панель ----------

QByteArray history(QComboBox *box)
{
	QJsonArray items;
	for (int i = 0; i < box->count() && i < 8; i++)
		items.append(QJsonObject{{"text", box->itemText(i)}, {"id", box->itemData(i).toString()}});
	return QJsonDocument(items).toJson(QJsonDocument::Compact);
}

void restore(QComboBox *box, const QString &json)
{
	for (const QJsonValue &item : QJsonDocument::fromJson(json.toUtf8()).array())
		box->addItem(item["text"].toString(), item["id"].toString());
}

void save()
{
	os_mkdirs(configFile("").toUtf8().constData());
	obs_data_t *d = obs_data_create();
	auto set = [d](const char *name, const QString &value) {
		obs_data_set_string(d, name, value.toUtf8().constData());
	};
	set("tgToken", sealSecret(ui.tgToken->text()));
	set("tgChat", ui.tgChat->text());
	set("discord", sealSecret(ui.discord->text()));
	set("youtube", ui.youtube->text());
	set("message", ui.message->toPlainText());
	set("manual", ui.manual->toPlainText());
	set("titles", QString::fromUtf8(history(ui.title)));
	set("categories", QString::fromUtf8(history(ui.category)));
	obs_data_set_int(d, "adLength", ui.adLength->currentData().toInt());
	obs_data_set_bool(d, "announce", ui.announce->isChecked());
	obs_data_set_bool(d, "linkYoutube", ui.linkYoutube->isChecked());
	obs_data_set_bool(d, "linkTwitch", ui.linkTwitch->isChecked());
	obs_data_set_bool(d, "syncTitle", ui.syncTitle->isChecked());
	obs_data_set_int(d, "delay", ui.delay->value());
	obs_data_array_t *keys = obs_hotkey_save(markKey);
	obs_data_set_array(d, "markKey", keys);
	obs_data_array_release(keys);
	obs_data_save_json_safe(d, configFile("full.json").toUtf8().constData(), "tmp", "bak");
	obs_data_release(d);
}

void load()
{
	obs_data_t *d = obs_data_create_from_json_file_safe(configFile("full.json").toUtf8().constData(), "bak");
	if (!d)
		d = obs_data_create();
	obs_data_set_default_string(d, "message",
				    obs_module_text("Template.Message"));
	obs_data_set_default_string(d, "manual", obs_module_text("Template.Checklist"));
	obs_data_set_default_int(d, "delay", 60);
	obs_data_set_default_int(d, "adLength", 60);
	obs_data_set_default_bool(d, "linkYoutube", true);
	obs_data_set_default_bool(d, "linkTwitch", true);
	obs_data_set_default_bool(d, "syncTitle", true);
	ui.tgToken->setText(openSecret(field(d, "tgToken")));
	ui.tgChat->setText(field(d, "tgChat"));
	ui.discord->setText(openSecret(field(d, "discord")));
	ui.youtube->setText(field(d, "youtube"));
	ui.message->setPlainText(field(d, "message"));
	ui.manual->setPlainText(field(d, "manual"));
	restore(ui.title, field(d, "titles"));
	restore(ui.category, field(d, "categories"));
	ui.adLength->setCurrentIndex(ui.adLength->findData((int)obs_data_get_int(d, "adLength")));
	ui.announce->setChecked(obs_data_get_bool(d, "announce"));
	ui.linkYoutube->setChecked(obs_data_get_bool(d, "linkYoutube"));
	ui.syncTitle->setChecked(obs_data_get_bool(d, "syncTitle"));
	ui.linkTwitch->setChecked(obs_data_get_bool(d, "linkTwitch"));
	ui.delay->setValue((int)obs_data_get_int(d, "delay"));
	// Открытые значения из прошлой версии перешифровываются сразу (дважды — и копия .bak).
	const auto plain = [d](const char *name) {
		const QString value = field(d, name);
		return !value.isEmpty() && !isSealed(value);
	};
	const bool reseal = plain("tgToken") || plain("discord");
	obs_data_array_t *keys = obs_data_get_array(d, "markKey");
	obs_hotkey_load(markKey, keys);
	obs_data_array_release(keys);
	obs_data_release(d);
	if (reseal) {
		save();
		save();
	}
}

QWidget *build()
{
	auto *widget = new QWidget();
	auto *layout = new QVBoxLayout(widget);
	page = widget;

	auto line = [widget](bool secret) {
		auto *edit = new QLineEdit(widget);
		if (secret)
			edit->setEchoMode(QLineEdit::Password);
		return edit;
	};
	auto button = [widget](QLayout *into, const QString &text, std::function<void()> action) {
		auto *b = new QPushButton(text, widget);
		QObject::connect(b, &QPushButton::clicked, widget, [action] { action(); });
		into->addWidget(b);
		return b;
	};
	auto text = [widget] {
		auto *edit = new QPlainTextEdit(widget);
		edit->setMaximumHeight(110);
		return edit;
	};
	auto group = [widget](QFormLayout *&form) {
		auto *box = new QWidget(widget);
		form = new QFormLayout(box);
		form->setContentsMargins(0, 0, 0, 4);
		form->setRowWrapPolicy(QFormLayout::WrapAllRows);
		return box;
	};

	QFormLayout *info;
	QWidget *infoBox = group(info);
	auto combo = [widget] {
		auto *box = new QComboBox(widget);
		box->setEditable(true);
		box->setInsertPolicy(QComboBox::NoInsert);
		box->setCompleter(nullptr);
		// Длинное название не должно растягивать док
		box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
		box->setMinimumContentsLength(12);
		return box;
	};
	info->addRow(T("Info.Title"), ui.title = combo());
	ui.title->lineEdit()->setMaxLength(140);
	info->addRow(T("Info.Category"), ui.category = combo());
	QObject::connect(ui.category->lineEdit(), &QLineEdit::returnPressed, widget, [] { findCategory(); });
	button(info, T("Info.Find"), [] { findCategory(); });
	info->addRow(T("Info.Tags"), ui.tags = line(false));
	QObject::connect(ui.tags, &QLineEdit::returnPressed, widget, [] { saveInfo(); });
	ui.saveInfo = button(info, T("Info.Save"), [] { saveInfo(); });
	ui.saveInfo->setObjectName("primary");
	button(info, T("Info.Reload"), [] { loadInfo(); });
	ui.infoStatus = new QLabel(widget);
	ui.infoStatus->setWordWrap(true);
	info->addRow(ui.infoStatus);

	auto hint = [widget](const char *key) {
		auto *label = new QLabel(T(key), widget);
		label->setObjectName("muted");
		label->setWordWrap(true);
		return label;
	};

	// ----- Вкладка «Эфир»: то, что выбирают перед каждым стримом -----
	ui.announce = new QCheckBox(T("Announce.OnStart"), widget);
	ui.linkTwitch = new QCheckBox(T("Announce.LinkTwitch"), widget);
	ui.linkYoutube = new QCheckBox(T("Announce.LinkYouTube"), widget);
	ui.syncTitle = new QCheckBox(T("Sync.Title"), widget);
	auto *before = new QWidget(widget);
	auto *beforeLayout = new QVBoxLayout(before);
	beforeLayout->setContentsMargins(0, 0, 0, 4);
	beforeLayout->addWidget(hint("Sync.Hint"));
	beforeLayout->addWidget(ui.syncTitle);
	beforeLayout->addWidget(ui.announce);
	auto *links = new QVBoxLayout();
	links->setContentsMargins(22, 0, 0, 0);
	links->addWidget(ui.linkYoutube);
	links->addWidget(ui.linkTwitch);
	beforeLayout->addLayout(links);
	// Видна только после входа в YouTube (раздел в настройках).
	ui.adRow = new QWidget(widget);
	auto *ad = new QHBoxLayout(ui.adRow);
	ad->setContentsMargins(0, 0, 0, 0);
	ui.adLength = new QComboBox(widget);
	for (int seconds : {30, 60, 90, 120, 180})
		ui.adLength->addItem(QString::number(seconds) + T("Suffix.Sec"), seconds);
	ad->addWidget(ui.adLength);
	ui.adButton = button(ad, T("Ads.Show"), [] { ytads::insert(ui.adLength->currentData().toInt()); });
	layout->addWidget(ui.adRow);
	ui.adDayStatus = new QLabel(widget);
	ui.adDayStatus->setWordWrap(true);
	layout->addWidget(ui.adDayStatus);
	layout->addWidget(uiSection(T("Section.Before"), before, false));
	layout->addWidget(uiSection(T("Section.Info"), infoBox, true));

	QFormLayout *marks;
	QWidget *marksBox = group(marks);
	ui.markText = line(false);
	ui.markText->setPlaceholderText(T("Marks.Placeholder"));
	marks->addRow(ui.markText);
	button(marks, T("Marks.Add"), [] {
		if (fullAddMark(ui.markText->text()))
			ui.markText->clear();
		else
			setStatus(T("Marks.OnlyLive"));
	});
	marks->addRow(ui.marks = new QLabel(widget));
	button(marks, T("Marks.Reports"), [] {
		const QString dir = configFile("reports");
		os_mkdirs(dir.toUtf8().constData());
		QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
	});
	layout->addWidget(uiSection(T("Section.Marks"), marksBox, false));
	ui.dayStatus = new QLabel(widget);
	ui.dayStatus->setWordWrap(true);
	layout->addWidget(ui.dayStatus);
	layout->addStretch();

	// ----- Разделы вкладки «Настройки»: заполняются один раз -----
	QFormLayout *announceForm, *telegram, *discord, *items;
	QWidget *announceBox = group(announceForm), *telegramBox = group(telegram), *discordBox = group(discord),
		*itemsBox = group(items);

	announceForm->addRow(T("Announce.YouTube"), ui.youtube = line(false));
	announceForm->addRow(hint("Hint.YouTube"));
	announceForm->addRow(T("Announce.Text"), ui.message = text());
	announceForm->addRow(hint("Hint.Text"));
	ui.delay = new QSpinBox(widget);
	ui.delay->setRange(10, 600);
	ui.delay->setSuffix(T("Suffix.Sec"));
	announceForm->addRow(T("Announce.Delay"), ui.delay);
	button(announceForm, T("Announce.Preview"), [] { announce(false); });
	button(announceForm, T("Announce.Test"), [] { testAnnounce(); });
	ui.status = new QLabel(widget);
	ui.status->setWordWrap(true);
	announceForm->addRow(ui.status);

	telegram->addRow(T("Account.TgToken"), ui.tgToken = line(true));
	telegram->addRow(T("Account.TgChat"), ui.tgChat = line(false));
	telegram->addRow(hint("Hint.Telegram"));

	discord->addRow(T("Account.Discord"), ui.discord = line(true));
	discord->addRow(hint("Hint.Discord"));

	items->addRow(T("Check.Items"), ui.manual = text());

	QFormLayout *ads;
	QWidget *adsBox = group(ads);
	ads->addRow(hint("Ads.Hint"));
	button(ads, T("Ads.Guide"), [] { showAdGuide(); })->setObjectName("primary");
	button(ads, T("Ads.ChooseFile"), [] { chooseClientFile(page); });
	ui.adLogin = button(ads, T("Ads.SignIn"), [] { ytads::login(); });
	ui.adLogout = button(ads, T("Ads.SignOut"), [] { ytads::logout(); });
	ui.adStatus = new QLabel(widget);
	ui.adStatus->setWordWrap(true);
	ads->addRow(ui.adStatus);

	hooks.addSettings(uiSection(T("Ads.Section"), adsBox, false), true);
	hooks.addSettings(uiSection("Telegram", telegramBox, false), true);
	hooks.addSettings(uiSection("Discord", discordBox, false), true);
	hooks.addSettings(uiSection(T("Section.Announce"), announceBox, false), false);
	hooks.addSettings(uiSection(T("Section.Checklist"), itemsBox, false), false);
	return widget;
}

// Изменения сохраняются сами. Подключается после load(), чтобы загрузка ничего не перезаписала.
void autosave()
{
	for (QLineEdit *edit : {ui.tgToken, ui.tgChat, ui.discord, ui.youtube})
		QObject::connect(edit, &QLineEdit::editingFinished, page, [] { save(); });
	for (QCheckBox *box : {ui.announce, ui.linkTwitch, ui.linkYoutube, ui.syncTitle})
		QObject::connect(box, &QCheckBox::clicked, page, [] { save(); });
	for (QPlainTextEdit *edit : {ui.message, ui.manual})
		QObject::connect(edit, &QPlainTextEdit::textChanged, page, [] { save(); });
	QObject::connect(ui.delay, &QSpinBox::valueChanged, page, [] { save(); });
	QObject::connect(ui.adLength, &QComboBox::activated, page, [] { save(); });
}

// Ссылка на идущий эфир YouTube для пульта: по ней в приложении открывается чат.
QString liveLink, liveChannel;
qint64 liveSince = 0, liveNext = 0;
int liveGeneration = 0; // отбрасывает ответы, пришедшие после конца эфира
int liveViewers = -1;
qint64 viewersNext = 0;

void watchLive(bool streaming)
{
	const QString channel = youtubeLink(ui.youtube->text());
	if (!streaming || channel != liveChannel) {
		liveChannel = channel;
		liveLink.clear();
		liveSince = liveNext = 0;
		liveViewers = -1;
		liveGeneration++;
	}
	if (!streaming || (channel.isEmpty() && !ytads::signedIn()))
		return;
	if (!liveLink.isEmpty()) {
		const qint64 time = QDateTime::currentSecsSinceEpoch();
		if (!ytads::signedIn() || time < viewersNext)
			return;
		viewersNext = time + 30;
		const QString id = liveLink.section('/', -1);
		const int current = liveGeneration;
		twitch::async([id, current] {
			const int count = ytads::viewers(id);
			onUi([count, current] {
				if (current == liveGeneration)
					liveViewers = count;
			});
		});
		return;
	}
	const qint64 now = QDateTime::currentSecsSinceEpoch();
	if (now < liveNext)
		return;
	if (!liveSince)
		liveSince = now;
	// Эфир появляется на странице не сразу. Через десять минут проверяем реже.
	liveNext = now + (now - liveSince < 600 ? 20 : 120);
	const int generation = liveGeneration;
	twitch::async([channel, generation] {
		QString link, title;
		ytads::Live live; // свой эфир нужен чату и зрителям, даже если он приватный
		if (ytads::findLive(live, false))
			link = "https://youtu.be/" + live.id;
		else if (!youtubeLive(channel, link, title))
			return;
		onUi([link, generation] {
			if (generation == liveGeneration)
				liveLink = link;
		});
	});
}

} // namespace

void fullAd(int seconds)
{
	if (page)
		ytads::insert(seconds);
}

FullAdState fullAdState()
{
	if (!page)
		return {};
	return {ytads::signedIn(), ytads::secondsLeft(), ytads::statusText()};
}

void fullStart()
{
	if (page)
		checklist();
}

int fullViewers()
{
	return liveViewers;
}

QString fullLiveLink()
{
	return liveLink;
}

QString fullYoutube()
{
	return page ? ui.youtube->text() : QString();
}

void fullSetYoutube(const QString &value)
{
	if (!page || ui.youtube->text() == value)
		return;
	ui.youtube->setText(value);
	save();
}

QWidget *fullInit(const FullHooks &h)
{
	hooks = h;
	markKey = obs_hotkey_register_frontend("twitch_second.mark", obs_module_text("Hotkey.Mark"), onMarkKey,
					       nullptr);
	auto *scroll = uiScroll(build());
	load();
	autosave();
	ytads::init(page, [] { updateAds(); });
	updateAds();
	qApp->installEventFilter(&dialogWatch);
	twitch::listen([] { loadInfo(); });
	if (twitch::signedIn())
		loadInfo();
	else
		infoStatus(T("Info.Relogin"));
	return scroll;
}

bool fullAddMark(const QString &label)
{
	if (!page || !session.live)
		return false;
	const QString name = label.trimmed().isEmpty() ? T("Marks.Default").arg(session.marks.size() + 1)
						       : label.trimmed().left(80);
	session.marks.push_back({session.clock.elapsed() / 1000, name});
	updateMarks();
	return true;
}

void fullTick(obs_output_t *twitch)
{
	if (!page)
		return;
	obs_output_t *main = obs_frontend_get_streaming_output();
	const bool live = (main && obs_output_active(main)) || (twitch && obs_output_active(twitch));
	watchLive(main && obs_output_active(main));
	updateAds();

	if (live && !session.live) {
		session = Session();
		session.live = true;
		session.clock.start();
		session.started = QDateTime::currentDateTime();
		session.lagged = obs_get_lagged_frames();
		session.announcePending = ui.announce->isChecked();
		session.synced = !youtubePicked().isEmpty();
		updateMarks();
	}
	if (live) {
		const qint64 second = session.clock.elapsed() / 1000;
		session.youtube.sample(main, second);
		session.twitch.sample(twitch, second);
		// Эфир на YouTube появляется не сразу: пробуем несколько раз в первые пять минут.
		if (!session.synced && second >= session.nextSync && second <= 300 && main && obs_output_active(main) &&
		    ui.syncTitle->isChecked() && (!ui.youtube->text().trimmed().isEmpty() || ytads::signedIn()) &&
		    twitch::signedIn()) {
			session.nextSync = second + 40;
			session.synced = second + 40 > 300; // дальше уже не пробуем
			syncTitle();
		}
		if (session.announcePending && second >= ui.delay->value()) {
			session.announcePending = false;
			// Перезапуск трансляции в течение 15 минут не шлёт анонс повторно.
			const qint64 now = QDateTime::currentSecsSinceEpoch();
			if (now - lastAnnounce > 900) {
				lastAnnounce = now;
				announce(true);
			}
		}
	} else if (session.live) {
		session.live = false;
		pickedAt = QDateTime();
		writeReport();
	}
	obs_output_release(main);
}

void fullExit()
{
	if (!page)
		return;
	if (session.live) {
		session.live = false;
		writeReport();
	}
	save();
	qApp->removeEventFilter(&dialogWatch);
	obs_hotkey_unregister(markKey);
	page = nullptr;
}
