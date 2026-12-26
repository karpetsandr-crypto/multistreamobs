#include "full.h"
#include "ui.h"

#include <obs-module.h>
#include <obs-frontend-api.h>
#include <util/platform.h>
#include <curl/curl.h>

#include <QCheckBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QElapsedTimer>
#include <QFile>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

#include <mutex>
#include <thread>
#include <vector>

namespace {

FullHooks hooks;
QPointer<QWidget> page;
std::vector<std::thread> threads; // сетевые запросы, ждём их при выходе
std::mutex authLock;
obs_hotkey_id markKey = OBS_INVALID_HOTKEY_ID;

struct Ui {
	QLineEdit *clientId, *tgToken, *tgChat, *discord, *youtube, *markText;
	QPlainTextEdit *message, *manual;
	QCheckBox *announce;
	QSpinBox *delay;
	QLabel *status, *twitch, *marks;
} ui;

void setStatus(const QString &text)
{
	if (page)
		ui.status->setText(text);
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

// ---------- HTTP ----------

struct Reply {
	long code = 0;
	QByteArray body;
	bool ok() const { return code >= 200 && code < 300; }
};

size_t collect(char *data, size_t size, size_t count, void *target)
{
	static_cast<QByteArray *>(target)->append(data, (qsizetype)(size * count));
	return size * count;
}

// post == nullptr означает GET.
Reply http(const QString &url, const QByteArray *post, const char *type, const QStringList &headers = {})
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
	const QByteArray address = url.toUtf8();
	curl_easy_setopt(curl, CURLOPT_URL, address.constData());
	curl_easy_setopt(curl, CURLOPT_HTTPHEADER, list);
	curl_easy_setopt(curl, CURLOPT_TIMEOUT, 10L);
	curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
	curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, collect);
	curl_easy_setopt(curl, CURLOPT_WRITEDATA, &reply.body);
	if (curl_easy_perform(curl) == CURLE_OK)
		curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &reply.code);
	curl_slist_free_all(list);
	curl_easy_cleanup(curl);
	return reply;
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

// ---------- Вход в Twitch (код устройства, без секрета приложения) ----------

void saveTokens(const QString &access, const QString &refresh)
{
	obs_data_t *d = obs_data_create();
	obs_data_set_string(d, "access", access.toUtf8().constData());
	obs_data_set_string(d, "refresh", refresh.toUtf8().constData());
	obs_data_save_json_safe(d, configFile("twitch_auth.json").toUtf8().constData(), "tmp", "bak");
	obs_data_release(d);
}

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

// Название и категория канала. Обновляет токен, если старый истёк.
bool channelInfo(const QString &clientId, QString &title, QString &game)
{
	std::lock_guard<std::mutex> lock(authLock); // refresh-токен одноразовый
	obs_data_t *auth = obs_data_create_from_json_file_safe(configFile("twitch_auth.json").toUtf8().constData(), "bak");
	QString access = field(auth, "access");
	const QString refresh = field(auth, "refresh");
	obs_data_release(auth);
	if (access.isEmpty() || clientId.isEmpty())
		return false;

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
				return false;
			obs_data_t *d = obs_data_create_from_json(token.body.constData());
			access = field(d, "access_token");
			saveTokens(access, field(d, "refresh_token"));
			obs_data_release(d);
			continue;
		}
		if (!user.ok())
			return false;

		auto first = [](const QByteArray &json, const char *name) {
			obs_data_t *d = obs_data_create_from_json(json.constData());
			obs_data_array_t *a = d ? obs_data_get_array(d, "data") : nullptr;
			obs_data_t *item = a && obs_data_array_count(a) ? obs_data_array_item(a, 0) : nullptr;
			const QString value = field(item, name);
			obs_data_release(item);
			obs_data_array_release(a);
			obs_data_release(d);
			return value;
		};
		const Reply channel = http("https://api.twitch.tv/helix/channels?broadcaster_id=" + first(user.body, "id"),
					   nullptr, nullptr, headers);
		if (!channel.ok())
			return false;
		title = first(channel.body, "title");
		game = first(channel.body, "game_name");
		return true;
	}
	return false;
}

void login()
{
	const QString clientId = ui.clientId->text().trimmed();
	if (clientId.isEmpty()) {
		setStatus("Сначала впишите Client ID");
		return;
	}
	setStatus("Запрашиваю код у Twitch...");
	threads.emplace_back([clientId] {
		const QByteArray body = form({{"client_id", clientId}, {"scopes", ""}});
		const Reply r = http("https://id.twitch.tv/oauth2/device", &body, "application/x-www-form-urlencoded");
		obs_data_t *d = obs_data_create_from_json(r.body.constData());
		const QString device = field(d, "device_code");
		const QString code = field(d, "user_code");
		const QString url = field(d, "verification_uri");
		obs_data_release(d);
		if (!r.ok() || device.isEmpty()) {
			onUi([] { setStatus("Twitch не выдал код. Проверьте Client ID и тип приложения (Public)"); });
			return;
		}
		onUi([clientId, device, code, url] {
			QDesktopServices::openUrl(QUrl(url));
			ui.twitch->setText("Подтвердите в браузере, код: " + code);
			// Проверяем каждые 5 секунд, не дольше 10 минут.
			auto *poll = new QTimer(page);
			auto *tries = new int(0);
			QObject::connect(poll, &QObject::destroyed, [tries] { delete tries; });
			QObject::connect(poll, &QTimer::timeout, page, [poll, tries, clientId, device] {
				if (++*tries > 120) {
					ui.twitch->setText("Время вышло, нажмите «Войти» ещё раз");
					poll->deleteLater();
					return;
				}
				const QByteArray body = form({{"client_id", clientId},
							      {"scopes", ""},
							      {"device_code", device},
							      {"grant_type", "urn:ietf:params:oauth:grant-type:device_code"}});
				QPointer<QTimer> guard(poll);
				threads.emplace_back([body, guard] {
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
					onUi([guard] {
						if (guard)
							guard->deleteLater();
						ui.twitch->setText("Вход в Twitch выполнен");
					});
				});
			});
			poll->start(5000);
		});
	});
}

// ---------- Анонс ----------

struct Announce {
	QString clientId, tgToken, tgChat, discord, youtube, twitch, text;
};

Announce readAnnounce()
{
	Announce a;
	a.clientId = ui.clientId->text().trimmed();
	a.tgToken = ui.tgToken->text().trimmed();
	a.tgChat = ui.tgChat->text().trimmed();
	a.discord = ui.discord->text().trimmed();
	a.youtube = ui.youtube->text().trimmed();
	a.twitch = "https://twitch.tv/" + hooks.twitchNick();
	a.text = ui.message->toPlainText();
	return a;
}

QString render(const Announce &a, const QString &title, const QString &game)
{
	QStringList lines;
	for (QString line : a.text.split('\n')) {
		// Строки, для которых нет данных, убираются целиком.
		if ((a.youtube.isEmpty() && line.contains("{youtube}")) || (title.isEmpty() && line.contains("{title}")) ||
		    (game.isEmpty() && line.contains("{game}")))
			continue;
		line.replace("{youtube}", a.youtube).replace("{twitch}", a.twitch);
		line.replace("{game}", game).replace("{title}", title);
		lines << line;
	}
	return lines.join('\n');
}

// send == false только показывает, что будет отправлено.
void announce(bool send)
{
	const Announce a = readAnnounce();
	setStatus(send ? "Отправляю анонс..." : "Готовлю предпросмотр...");
	threads.emplace_back([a, send] {
		QString title, game;
		const bool fromTwitch = channelInfo(a.clientId, title, game);
		const QString text = render(a, title, game);
		QStringList result;
		if (!fromTwitch)
			result << "название и игру из Twitch получить не удалось";
		if (send) {
			if (!a.tgToken.isEmpty() && !a.tgChat.isEmpty()) {
				const QByteArray body = toJson("chat_id", a.tgChat, "text", text);
				const Reply r = http("https://api.telegram.org/bot" + a.tgToken + "/sendMessage", &body,
						     "application/json");
				result << (r.ok() ? "Telegram: отправлено" : QString("Telegram: ошибка %1").arg(r.code));
			}
			if (!a.discord.isEmpty()) {
				const QByteArray body = toJson("content", text);
				const Reply r = http(a.discord, &body, "application/json");
				result << (r.ok() ? "Discord: отправлено" : QString("Discord: ошибка %1").arg(r.code));
			}
		}
		const QString summary = result.isEmpty() ? QString("Готово") : result.join(", ");
		onUi([send, text, summary] {
			setStatus("Анонс: " + summary);
			if (!send)
				QMessageBox::information(page, "Так будет выглядеть анонс", text);
		});
	});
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
	bool live = false, announcePending = false;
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
		return QString("<tr><td>%1</td><td colspan=4>не запускался</td></tr>").arg(name);
	const qint64 seconds = t.lastSecond - t.firstSecond;
	return QString("<tr><td>%1</td><td>%2</td><td>%3 Кбит/с</td><td>%4 (%5%)</td><td>%6 МБ</td></tr>")
		.arg(name, hms(seconds))
		.arg(seconds > 0 ? t.bytes * 8 / 1000 / seconds : 0)
		.arg(t.dropped)
		.arg(t.frames > 0 ? 100.0 * t.dropped / t.frames : 0.0, 0, 'f', 1)
		.arg(t.bytes / 1048576.0, 0, 'f', 1);
}

void writeReport()
{
	// Тайм-коды считаются от начала записи YouTube (или Twitch, если YouTube не запускался).
	const qint64 zero = session.youtube.firstSecond >= 0 ? session.youtube.firstSecond : 0;
	QString codes = "00:00:00 Начало\n";
	for (const Mark &m : session.marks)
		if (m.second > zero)
			codes += hms(m.second - zero) + " " + m.label + "\n";

	const QString dir = configFile("reports");
	os_mkdirs(dir.toUtf8().constData());
	QFile file(dir + "/" + session.started.toString("yyyy-MM-dd_HH-mm-ss") + ".html");
	if (!file.open(QIODevice::WriteOnly)) {
		setStatus("Не удалось сохранить отчёт");
		return;
	}
	const QString html =
		QString("<!DOCTYPE html><meta charset=utf-8><title>Отчёт о стриме</title>"
			"<style>body{font:16px sans-serif;margin:30px}td,th{border:1px solid #ccc;padding:6px 12px}"
			"table{border-collapse:collapse}</style><h1>Стрим %1</h1>"
			"<table><tr><th></th><th>Длительность</th><th>Средний битрейт</th><th>Выпавшие кадры</th>"
			"<th>Отправлено</th></tr>%2%3</table><p>Лаги рендера за эфир: %4</p>"
			"<h2>Тайм-коды для YouTube</h2><pre>%5</pre>"
			"<p>Чтобы YouTube сделал из них главы, нужно не меньше трёх строк с интервалом от 10 секунд.</p>")
			.arg(session.started.toString("dd.MM.yyyy HH:mm"), row("YouTube", session.youtube),
			     row("Twitch", session.twitch))
			.arg(obs_get_lagged_frames() - session.lagged)
			.arg(codes.toHtmlEscaped());
	file.write(html.toUtf8());
	setStatus("Отчёт сохранён");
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
	dialog.setWindowTitle("Проверка перед стартом");
	auto *layout = new QVBoxLayout(&dialog);
	auto check = [&](bool ok, const QString &text) {
		layout->addWidget(new QLabel((ok ? "✅ " : "❌ ") + text, &dialog));
	};
	obs_source_t *scene = obs_frontend_get_current_scene();
	check(micOn(), "Микрофон включён");
	check(scene, QString("Сцена: %1").arg(scene ? obs_source_get_name(scene) : "не выбрана"));
	obs_source_release(scene);
	check(hooks.hasTwitchKey(), "Ключ Twitch вписан");
	check(obs_frontend_replay_buffer_active(), "Буфер повтора запущен");

	for (const QString &item : ui.manual->toPlainText().split('\n', Qt::SkipEmptyParts))
		layout->addWidget(new QCheckBox(item, &dialog));

	auto *buttons = new QDialogButtonBox(&dialog);
	buttons->addButton("Начать трансляцию", QDialogButtonBox::AcceptRole);
	buttons->addButton("Отмена", QDialogButtonBox::RejectRole);
	QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
	QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
	layout->addWidget(buttons);
	if (dialog.exec() == QDialog::Accepted && !obs_frontend_streaming_active())
		obs_frontend_streaming_start();
}

// ---------- Настройки и панель ----------

void save()
{
	os_mkdirs(configFile("").toUtf8().constData());
	obs_data_t *d = obs_data_create();
	auto set = [d](const char *name, const QString &value) {
		obs_data_set_string(d, name, value.toUtf8().constData());
	};
	set("clientId", ui.clientId->text());
	set("tgToken", ui.tgToken->text());
	set("tgChat", ui.tgChat->text());
	set("discord", ui.discord->text());
	set("youtube", ui.youtube->text());
	set("message", ui.message->toPlainText());
	set("manual", ui.manual->toPlainText());
	obs_data_set_bool(d, "announce", ui.announce->isChecked());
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
				    "🔴 Стрим начался!\n{title}\nИгра: {game}\n\nTwitch: {twitch}\nYouTube: {youtube}");
	obs_data_set_default_string(d, "manual", "Интернет свободен (загрузки выключены)\nНазвание и категория заполнены");
	obs_data_set_default_int(d, "delay", 60);
	ui.clientId->setText(field(d, "clientId"));
	ui.tgToken->setText(field(d, "tgToken"));
	ui.tgChat->setText(field(d, "tgChat"));
	ui.discord->setText(field(d, "discord"));
	ui.youtube->setText(field(d, "youtube"));
	ui.message->setPlainText(field(d, "message"));
	ui.manual->setPlainText(field(d, "manual"));
	ui.announce->setChecked(obs_data_get_bool(d, "announce"));
	ui.delay->setValue((int)obs_data_get_int(d, "delay"));
	obs_data_array_t *keys = obs_data_get_array(d, "markKey");
	obs_hotkey_load(markKey, keys);
	obs_data_array_release(keys);
	obs_data_release(d);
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

	button(layout, "Проверить и начать", [] { checklist(); })->setObjectName("primary");

	QFormLayout *marks, *announceForm, *accounts, *items;
	QWidget *marksBox = group(marks), *announceBox = group(announceForm), *accountsBox = group(accounts),
		*itemsBox = group(items);

	ui.markText = line(false);
	ui.markText->setPlaceholderText("Подпись (не обязательно)");
	marks->addRow(ui.markText);
	button(marks, "Поставить метку", [] {
		if (fullAddMark(ui.markText->text()))
			ui.markText->clear();
		else
			setStatus("Метки ставятся только во время эфира");
	});
	marks->addRow(ui.marks = new QLabel(widget));
	button(marks, "Открыть папку отчётов", [] {
		const QString dir = configFile("reports");
		os_mkdirs(dir.toUtf8().constData());
		QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
	});

	ui.announce = new QCheckBox("Отправлять при старте", widget);
	announceForm->addRow(ui.announce);
	ui.delay = new QSpinBox(widget);
	ui.delay->setRange(10, 600);
	ui.delay->setSuffix(" сек");
	announceForm->addRow("Задержка", ui.delay);
	announceForm->addRow("Текст ({title} {game} {twitch} {youtube})", ui.message = text());
	announceForm->addRow("Ссылка YouTube (…/@канал/live)", ui.youtube = line(false));
	button(announceForm, "Предпросмотр", [] { announce(false); });

	accounts->addRow("Telegram: токен бота", ui.tgToken = line(true));
	accounts->addRow("Telegram: канал (@имя или ID)", ui.tgChat = line(false));
	accounts->addRow("Discord: адрес вебхука", ui.discord = line(true));
	accounts->addRow("Twitch: Client ID", ui.clientId = line(false));
	ui.twitch = new QLabel(QFile::exists(configFile("twitch_auth.json")) ? "Вход в Twitch сохранён"
									      : "Вход в Twitch не выполнен",
			       widget);
	ui.twitch->setObjectName("muted");
	ui.twitch->setWordWrap(true);
	ui.twitch->setTextInteractionFlags(Qt::TextSelectableByMouse);
	accounts->addRow(ui.twitch);
	button(accounts, "Войти в Twitch", [] {
		save();
		login();
	});

	items->addRow("По одному пункту в строке", ui.manual = text());

	layout->addWidget(uiSection("Метки и отчёты", marksBox, true));
	layout->addWidget(uiSection("Анонс", announceBox, false));
	layout->addWidget(uiSection("Telegram, Discord, Twitch", accountsBox, false));
	layout->addWidget(uiSection("Пункты чек-листа", itemsBox, false));
	button(layout, "Сохранить", [] {
		save();
		setStatus("Настройки сохранены");
	});
	ui.status = new QLabel(widget);
	ui.status->setWordWrap(true);
	layout->addWidget(ui.status);
	layout->addStretch();
	return widget;
}

} // namespace

QWidget *fullInit(const FullHooks &h)
{
	hooks = h;
	curl_global_init(CURL_GLOBAL_DEFAULT);
	markKey = obs_hotkey_register_frontend("twitch_second.mark", "Twitch Second: поставить метку", onMarkKey,
					       nullptr);
	auto *scroll = uiScroll(build());
	load();
	return scroll;
}

bool fullAddMark(const QString &label)
{
	if (!page || !session.live)
		return false;
	const QString name = label.trimmed().isEmpty() ? QString("Метка %1").arg(session.marks.size() + 1)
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

	if (live && !session.live) {
		session = Session();
		session.live = true;
		session.clock.start();
		session.started = QDateTime::currentDateTime();
		session.lagged = obs_get_lagged_frames();
		session.announcePending = ui.announce->isChecked();
		updateMarks();
	}
	if (live) {
		const qint64 second = session.clock.elapsed() / 1000;
		session.youtube.sample(main, second);
		session.twitch.sample(twitch, second);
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
	for (std::thread &t : threads)
		if (t.joinable())
			t.join();
	threads.clear();
	obs_hotkey_unregister(markKey);
	curl_global_cleanup();
	page = nullptr;
}
