// Twitch Second Stream: второй поток на Twitch + чат и менеджер трансляции в док-панелях.
// Основные настройки OBS (YouTube) не меняются.
#include <obs-module.h>
#include <obs-frontend-api.h>
#include <util/platform.h>
#include <browser-panel.hpp>
#include "obs-websocket-api.h"
#ifdef TSS_FULL
#include "full.h"
#endif

#include <mutex>
#include <string>

#include <QCheckBox>
#include <QComboBox>
#include <QElapsedTimer>
#include <QFormLayout>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QSpinBox>
#include <QTimer>
#include <QVBoxLayout>

OBS_DECLARE_MODULE()

namespace {

// ---------- Поток ----------

struct Stream {
	obs_output_t *output = nullptr;
	obs_encoder_t *video = nullptr;
	obs_encoder_t *audio = nullptr;
	obs_service_t *service = nullptr;

	bool active() const { return output && obs_output_active(output); }

	void release()
	{
		if (output) {
			if (obs_output_active(output))
				obs_output_force_stop(output);
			obs_output_release(output);
		}
		obs_encoder_release(video);
		obs_encoder_release(audio);
		obs_service_release(service);
		output = nullptr;
		video = audio = nullptr;
		service = nullptr;
	}
} stream;

// ---------- Панель настроек ----------

struct Ui {
	QLineEdit *nick, *key, *server;
	QComboBox *encoder, *size, *preset;
	QSpinBox *vbitrate, *abitrate;
	QCheckBox *autoStart;
	QLabel *status;
} ui;

QPointer<QWidget> settingsPage, chatHost, managerHost;
QPointer<QTimer> timer;
QCef *cef = nullptr;
QCefCookieManager *cookies = nullptr;
QCefWidget *chatView = nullptr;
QCefWidget *managerView = nullptr;
os_cpu_usage_info_t *cpu = nullptr;
bool wanted = false;

void setStatus(const QString &text)
{
	if (settingsPage)
		ui.status->setText(text);
	blog(LOG_INFO, "[twitch-second] %s", text.toUtf8().constData());
}

void saveSettings()
{
	char *dir = obs_module_config_path("");
	char *file = obs_module_config_path("settings.json");
	os_mkdirs(dir);

	obs_data_t *d = obs_data_create();
	obs_data_set_string(d, "nick", ui.nick->text().trimmed().toUtf8().constData());
	obs_data_set_string(d, "key", ui.key->text().trimmed().toUtf8().constData());
	obs_data_set_string(d, "server", ui.server->text().trimmed().toUtf8().constData());
	obs_data_set_string(d, "encoder", ui.encoder->currentData().toString().toUtf8().constData());
	obs_data_set_int(d, "size", ui.size->currentIndex());
	obs_data_set_string(d, "preset", ui.preset->currentText().toUtf8().constData());
	obs_data_set_int(d, "vbitrate", ui.vbitrate->value());
	obs_data_set_int(d, "abitrate", ui.abitrate->value());
	obs_data_set_bool(d, "auto", ui.autoStart->isChecked());
	if (!obs_data_save_json_safe(d, file, "tmp", "bak"))
		setStatus("Не удалось сохранить настройки");

	obs_data_release(d);
	bfree(file);
	bfree(dir);
}

void loadSettings()
{
	char *file = obs_module_config_path("settings.json");
	obs_data_t *d = obs_data_create_from_json_file_safe(file, "bak");
	bfree(file);
	if (!d)
		d = obs_data_create();

	obs_data_set_default_string(d, "server", "rtmp://live.twitch.tv/app");
	obs_data_set_default_string(d, "encoder", "obs_nvenc_h264_tex");
	obs_data_set_default_string(d, "preset", "p5");
	obs_data_set_default_int(d, "vbitrate", 6000);
	obs_data_set_default_int(d, "abitrate", 160);
	obs_data_set_default_bool(d, "auto", true);

	ui.nick->setText(obs_data_get_string(d, "nick"));
	ui.key->setText(obs_data_get_string(d, "key"));
	ui.server->setText(obs_data_get_string(d, "server"));
	int i = ui.encoder->findData(QString(obs_data_get_string(d, "encoder")));
	ui.encoder->setCurrentIndex(i < 0 ? 0 : i);
	ui.size->setCurrentIndex((int)obs_data_get_int(d, "size"));
	ui.preset->setCurrentText(obs_data_get_string(d, "preset"));
	ui.vbitrate->setValue((int)obs_data_get_int(d, "vbitrate"));
	ui.abitrate->setValue((int)obs_data_get_int(d, "abitrate"));
	ui.autoStart->setChecked(obs_data_get_bool(d, "auto"));
	obs_data_release(d);
}

void startStream()
{
	if (!settingsPage)
		return;
	if (stream.active()) {
		setStatus("Twitch уже запущен");
		return;
	}
	const QByteArray key = ui.key->text().trimmed().toUtf8();
	const QByteArray server = ui.server->text().trimmed().toUtf8();
	const QByteArray encoder = ui.encoder->currentData().toString().toUtf8();
	if (key.isEmpty()) {
		setStatus("Впишите ключ трансляции Twitch");
		return;
	}
	stream.release();

	obs_data_t *s = obs_data_create();
	obs_data_set_string(s, "server", server.constData());
	obs_data_set_string(s, "key", key.constData());
	stream.service = obs_service_create("rtmp_custom", "twitch_second_service", s, nullptr);
	obs_data_release(s);

	obs_data_t *v = obs_data_create();
	obs_data_set_string(v, "rate_control", "CBR");
	obs_data_set_int(v, "bitrate", ui.vbitrate->value());
	obs_data_set_int(v, "keyint_sec", 2);
	obs_data_set_string(v, "profile", "high");
	if (encoder.contains("nvenc")) {
		obs_data_set_string(v, "preset", ui.preset->currentText().toUtf8().constData());
		obs_data_set_string(v, "tune", "hq");
		obs_data_set_int(v, "bf", 2);
	} else if (encoder == "obs_x264") {
		obs_data_set_string(v, "preset", "veryfast");
	}
	stream.video = obs_video_encoder_create(encoder.constData(), "twitch_second_video", v, nullptr);
	obs_data_release(v);

	obs_data_t *a = obs_data_create();
	obs_data_set_int(a, "bitrate", ui.abitrate->value());
	stream.audio = obs_audio_encoder_create("ffmpeg_aac", "twitch_second_audio", a, 0, nullptr);
	obs_data_release(a);

	stream.output = obs_output_create("rtmp_output", "twitch_second_output", nullptr, nullptr);

	if (!stream.output || !stream.video || !stream.audio || !stream.service) {
		stream.release();
		setStatus("Не удалось создать поток. Попробуйте другой энкодер");
		return;
	}

	const int size = ui.size->currentIndex();
	if (size == 0 || size == 1) {
		obs_encoder_set_gpu_scale_type(stream.video, OBS_SCALE_LANCZOS);
		obs_encoder_set_scaled_size(stream.video, size == 0 ? 1920 : 1280, size == 0 ? 1080 : 720);
	}
	obs_encoder_set_video(stream.video, obs_get_video());
	obs_encoder_set_audio(stream.audio, obs_get_audio());
	obs_output_set_video_encoder(stream.output, stream.video);
	obs_output_set_audio_encoder(stream.output, stream.audio, 0);
	obs_output_set_service(stream.output, stream.service);
	obs_output_set_reconnect_settings(stream.output, 20, 5);

	if (obs_output_start(stream.output)) {
		wanted = true;
		setStatus("Подключаюсь к Twitch...");
	} else {
		const char *error = obs_output_get_last_error(stream.output);
		setStatus(QString("Запуск не удался: %1").arg(error ? error : "подробности в журнале OBS"));
	}
}

void stopStream()
{
	wanted = false;
	if (stream.active()) {
		obs_output_stop(stream.output);
		setStatus("Twitch остановлен");
	}
}

void updateStatus()
{
	if (!settingsPage || !stream.output || !wanted)
		return;
	if (obs_output_reconnecting(stream.output)) {
		ui.status->setText("Переподключение...");
		return;
	}
	if (stream.active()) {
		ui.status->setText("В эфире");
		return;
	}
	const char *error = obs_output_get_last_error(stream.output);
	wanted = false;
	setStatus(QString("Поток оборвался: %1")
			  .arg(error && *error ? error : "проверьте ключ, сервер и журнал OBS"));
}

// ---------- Панель статуса ----------

struct Meter {
	QLabel *state, *time, *bitrate, *dropped, *total;
	QElapsedTimer clock, sample;
	uint64_t bytes = 0;

	void update(obs_output_t *output)
	{
		if (!output || !obs_output_active(output)) {
			clock.invalidate();
			sample.invalidate();
			state->setText("● не в эфире");
			state->setStyleSheet("color: gray");
			time->setText("00:00:00");
			bitrate->setText("0 Кбит/с");
			// Счётчики прошлого эфира остаются на экране, чтобы их можно было посмотреть.
			return;
		}
		const uint64_t now = obs_output_get_total_bytes(output);
		if (!clock.isValid()) {
			clock.start();
			sample.start();
			bytes = now;
		}
		const qint64 ms = sample.elapsed();
		if (ms >= 1000) {
			const uint64_t delta = now >= bytes ? now - bytes : 0;
			bitrate->setText(QString("%1 Кбит/с").arg(delta * 8 / (uint64_t)ms));
			bytes = now;
			sample.restart();
		}

		// Цвет по загруженности сети, как квадратик в строке состояния OBS.
		const float congestion = obs_output_get_congestion(output);
		if (obs_output_reconnecting(output)) {
			state->setText("● переподключение");
			state->setStyleSheet("color: #e0a000");
		} else {
			state->setText("● в эфире");
			state->setStyleSheet(congestion > 0.8f   ? "color: #e04040"
					     : congestion > 0.3f ? "color: #e0a000"
								 : "color: #30b050");
		}

		const qint64 sec = clock.elapsed() / 1000;
		time->setText(QString("%1:%2:%3")
				      .arg(sec / 3600, 2, 10, QChar('0'))
				      .arg(sec / 60 % 60, 2, 10, QChar('0'))
				      .arg(sec % 60, 2, 10, QChar('0')));

		const int frames = obs_output_get_total_frames(output);
		const int lost = obs_output_get_frames_dropped(output);
		dropped->setText(QString("%1 (%2%)").arg(lost).arg(frames > 0 ? 100.0 * lost / frames : 0.0, 0, 'f', 1));
		total->setText(QString("%1 МБ").arg(now / 1048576.0, 0, 'f', 1));
	}
};

Meter twitchMeter, youtubeMeter;
QLabel *systemLabel = nullptr;
QPointer<QWidget> statsPage;

QWidget *makeStatsPage()
{
	auto *page = new QWidget();
	auto *grid = new QGridLayout(page);
	const char *names[] = {"", "Состояние", "Время", "Битрейт", "Выпавшие кадры", "Отправлено"};
	for (int row = 1; row < 6; row++)
		grid->addWidget(new QLabel(names[row], page), row, 0);

	int column = 1;
	for (Meter *m : {&youtubeMeter, &twitchMeter}) {
		grid->addWidget(new QLabel(column == 1 ? "<b>Основной (YouTube)</b>" : "<b>Twitch</b>", page), 0, column);
		QLabel **cells[] = {&m->state, &m->time, &m->bitrate, &m->dropped, &m->total};
		for (int row = 0; row < 5; row++) {
			*cells[row] = new QLabel("—", page);
			grid->addWidget(*cells[row], row + 1, column);
		}
		column++;
	}
	systemLabel = new QLabel(page);
	systemLabel->setWordWrap(true);
	grid->addWidget(systemLabel, 6, 0, 1, 3);
	grid->setRowStretch(7, 1);
	return page;
}

void updateStats()
{
	if (!statsPage)
		return;
	obs_output_t *main = obs_frontend_get_streaming_output();
	youtubeMeter.update(main);
	obs_output_release(main);
	twitchMeter.update(stream.output);

	video_t *video = obs_get_video();
	systemLabel->setText(QString("FPS: %1 · CPU: %2% · лаги рендера: %3 · пропуски кодирования: %4")
				     .arg(obs_get_active_fps(), 0, 'f', 2)
				     .arg(cpu ? os_cpu_usage_info_query(cpu) : 0.0, 0, 'f', 1)
				     .arg(obs_get_lagged_frames())
				     .arg(video ? video_output_get_skipped_frames(video) : 0));
}

// ---------- Связь с телефоном (через WebSocket-сервер OBS) ----------

// Запросы приходят не из потока интерфейса, поэтому телефон читает готовый снимок,
// а команды передаются в поток интерфейса.
struct Snapshot {
	bool active = false, reconnecting = false, autoStart = true;
	long long bytes = 0, frames = 0, dropped = 0, seconds = 0;
	double congestion = 0;
	std::string nick, status;
} snapshot;
std::mutex snapshotLock;

void updateSnapshot()
{
	if (!settingsPage)
		return;
	Snapshot next;
	next.autoStart = ui.autoStart->isChecked();
	next.nick = ui.nick->text().trimmed().toLower().toStdString();
	next.status = ui.status->text().toStdString();
	if (stream.active()) {
		next.active = true;
		next.reconnecting = obs_output_reconnecting(stream.output);
		next.bytes = (long long)obs_output_get_total_bytes(stream.output);
		next.frames = obs_output_get_total_frames(stream.output);
		next.dropped = obs_output_get_frames_dropped(stream.output);
		next.congestion = obs_output_get_congestion(stream.output);
		next.seconds = twitchMeter.clock.isValid() ? twitchMeter.clock.elapsed() / 1000 : 0;
	}
	std::lock_guard<std::mutex> lock(snapshotLock);
	snapshot = next;
}

void onGetStatus(obs_data_t *, obs_data_t *response, void *)
{
	std::lock_guard<std::mutex> lock(snapshotLock);
#ifdef TSS_FULL
	obs_data_set_bool(response, "full", true);
#endif
	obs_data_set_bool(response, "active", snapshot.active);
	obs_data_set_bool(response, "reconnecting", snapshot.reconnecting);
	obs_data_set_bool(response, "autoStart", snapshot.autoStart);
	obs_data_set_int(response, "bytes", snapshot.bytes);
	obs_data_set_int(response, "frames", snapshot.frames);
	obs_data_set_int(response, "dropped", snapshot.dropped);
	obs_data_set_int(response, "seconds", snapshot.seconds);
	obs_data_set_double(response, "congestion", snapshot.congestion);
	obs_data_set_string(response, "nick", snapshot.nick.c_str());
	obs_data_set_string(response, "status", snapshot.status.c_str());
}

template<typename F> void onUiThread(F action)
{
	if (settingsPage)
		QMetaObject::invokeMethod(settingsPage.data(), action, Qt::QueuedConnection);
}

void onStartTwitch(obs_data_t *, obs_data_t *, void *)
{
	onUiThread([] { startStream(); });
}

void onStopTwitch(obs_data_t *, obs_data_t *, void *)
{
	onUiThread([] { stopStream(); });
}

#ifdef TSS_FULL
void onMark(obs_data_t *request, obs_data_t *, void *)
{
	const QString label = QString::fromUtf8(obs_data_get_string(request, "label"));
	onUiThread([label] { fullAddMark(label); });
}
#endif

void onSetAuto(obs_data_t *request, obs_data_t *, void *)
{
	const bool enabled = obs_data_get_bool(request, "enabled");
	onUiThread([enabled] {
		ui.autoStart->setChecked(enabled);
		saveSettings();
	});
}

void registerRemote()
{
	obs_websocket_vendor vendor = obs_websocket_register_vendor("twitch-second");
	if (!vendor) {
		blog(LOG_WARNING, "[twitch-second] WebSocket-сервер OBS недоступен, пульт работать не будет");
		return;
	}
	obs_websocket_vendor_register_request(vendor, "GetStatus", onGetStatus, nullptr);
	obs_websocket_vendor_register_request(vendor, "Start", onStartTwitch, nullptr);
	obs_websocket_vendor_register_request(vendor, "Stop", onStopTwitch, nullptr);
	obs_websocket_vendor_register_request(vendor, "SetAuto", onSetAuto, nullptr);
#ifdef TSS_FULL
	obs_websocket_vendor_register_request(vendor, "Mark", onMark, nullptr);
#endif
}

// ---------- Браузерные панели ----------

void closeViews()
{
	for (QCefWidget **view : {&chatView, &managerView}) {
		if (*view) {
			(*view)->closeBrowser();
			delete *view;
			*view = nullptr;
		}
	}
}

void showView(QWidget *host, QCefWidget *&view, const QString &url)
{
	if (!host || !cef)
		return;
	if (view) {
		view->setURL(url.toStdString());
		return;
	}
	view = cef->create_widget(host, url.toStdString(), cookies);
	if (!view)
		return;
	view->allowAllPopups(true);
	for (QLabel *hint : host->findChildren<QLabel *>(QString(), Qt::FindDirectChildrenOnly))
		hint->hide();
	host->layout()->addWidget(view);
}

void openPanels()
{
	if (!settingsPage)
		return;
	const QString nick = ui.nick->text().trimmed().toLower();
	static const QRegularExpression valid("^[a-z0-9_]{2,25}$");
	if (!valid.match(nick).hasMatch())
		return;
	showView(chatHost, chatView, QString("https://www.twitch.tv/popout/%1/chat?darkpopout").arg(nick));
	showView(managerHost, managerView, QString("https://dashboard.twitch.tv/u/%1/stream-manager").arg(nick));
}

void initBrowser()
{
	cef = obs_browser_init_panel();
	if (!cef) {
		setStatus("Браузерные панели недоступны в этой сборке OBS");
		return;
	}
	if (!cef->init_browser())
		cef->wait_for_browser_init();
	cookies = cef->create_cookie_manager("obs_twitch_second", true);
	openPanels();
}

// ---------- Создание док-панелей ----------

QWidget *makeSettingsPage()
{
	auto *page = new QWidget();
	auto *form = new QFormLayout(page);
	form->setRowWrapPolicy(QFormLayout::WrapAllRows);

	ui.nick = new QLineEdit(page);
	ui.key = new QLineEdit(page);
	ui.key->setEchoMode(QLineEdit::Password);
	ui.server = new QLineEdit(page);

	ui.encoder = new QComboBox(page);
	const char *id = nullptr;
	for (size_t i = 0; obs_enum_encoder_types(i, &id); i++) {
		if (obs_get_encoder_type(id) != OBS_ENCODER_VIDEO || qstrcmp(obs_get_encoder_codec(id), "h264") != 0)
			continue;
		if (obs_get_encoder_caps(id) & (OBS_ENCODER_CAP_DEPRECATED | OBS_ENCODER_CAP_INTERNAL))
			continue;
		ui.encoder->addItem(obs_encoder_get_display_name(id), QString(id));
	}

	ui.size = new QComboBox(page);
	ui.size->addItems({"1920x1080", "1280x720", "Как в OBS"});
	ui.preset = new QComboBox(page);
	ui.preset->addItems({"p1", "p2", "p3", "p4", "p5", "p6", "p7"});

	ui.vbitrate = new QSpinBox(page);
	ui.vbitrate->setRange(1000, 6000);
	ui.vbitrate->setSingleStep(500);
	ui.abitrate = new QSpinBox(page);
	ui.abitrate->setRange(96, 160);
	ui.abitrate->setSingleStep(32);

	ui.autoStart = new QCheckBox("Вместе с основной трансляцией", page);
	ui.status = new QLabel("Остановлен", page);
	ui.status->setWordWrap(true);

	auto *save = new QPushButton("Сохранить", page);
	auto *start = new QPushButton("Запустить Twitch", page);
	auto *stop = new QPushButton("Остановить Twitch", page);

	form->addRow("Ник на Twitch", ui.nick);
	form->addRow("Ключ трансляции", ui.key);
	form->addRow("Сервер", ui.server);
	form->addRow("Энкодер (H.264)", ui.encoder);
	form->addRow("Разрешение", ui.size);
	form->addRow("Пресет NVENC", ui.preset);
	form->addRow("Битрейт видео, Кбит/с", ui.vbitrate);
	form->addRow("Битрейт аудио, Кбит/с", ui.abitrate);
	form->addRow(ui.autoStart);
	form->addRow(save);
	form->addRow(start);
	form->addRow(stop);
	form->addRow(ui.status);

	QObject::connect(save, &QPushButton::clicked, page, [] {
		saveSettings();
		setStatus("Настройки сохранены");
		openPanels();
	});
	QObject::connect(start, &QPushButton::clicked, page, [] {
		saveSettings();
		startStream();
	});
	QObject::connect(stop, &QPushButton::clicked, page, [] { stopStream(); });
	return page;
}

QWidget *makeBrowserHost()
{
	auto *host = new QWidget();
	auto *layout = new QVBoxLayout(host);
	layout->setContentsMargins(0, 0, 0, 0);
	auto *hint = new QLabel("Впишите ник в панели «Twitch: настройки» и нажмите «Сохранить»", host);
	hint->setWordWrap(true);
	layout->addWidget(hint);
	host->setMinimumSize(200, 200);
	return host;
}

void onEvent(enum obs_frontend_event event, void *)
{
	switch (event) {
	case OBS_FRONTEND_EVENT_FINISHED_LOADING:
		initBrowser();
		break;
	case OBS_FRONTEND_EVENT_STREAMING_STARTED:
		if (settingsPage && ui.autoStart->isChecked())
			startStream();
		break;
	case OBS_FRONTEND_EVENT_STREAMING_STOPPING:
		if (settingsPage && ui.autoStart->isChecked())
			stopStream();
		break;
	case OBS_FRONTEND_EVENT_EXIT:
		wanted = false;
		if (timer)
			timer->stop();
#ifdef TSS_FULL
		fullExit();
#endif
		if (cpu) {
			os_cpu_usage_info_destroy(cpu);
			cpu = nullptr;
		}
		stream.release();
		closeViews();
		if (cookies) {
			cookies->FlushStore();
			delete cookies;
			cookies = nullptr;
		}
		break;
	default:
		break;
	}
}

} // namespace

bool obs_module_load(void)
{
	obs_frontend_add_event_callback(onEvent, nullptr);
	return true;
}

// Панели создаются после загрузки всех модулей, чтобы список энкодеров был полным.
void obs_module_post_load(void)
{
	auto *scroll = new QScrollArea();
	QWidget *page = makeSettingsPage();
	settingsPage = page;
	scroll->setWidget(page);
	scroll->setWidgetResizable(true);
	scroll->setMinimumWidth(240);
	loadSettings();

	chatHost = makeBrowserHost();
	managerHost = makeBrowserHost();

	obs_frontend_add_dock_by_id("twitch_second_settings", "Twitch: настройки", scroll);
	statsPage = makeStatsPage();
	cpu = os_cpu_usage_info_start();
	obs_frontend_add_dock_by_id("twitch_second_stats", "Twitch: статус", statsPage);
	obs_frontend_add_dock_by_id("twitch_second_chat", "Twitch: чат", chatHost);
	obs_frontend_add_dock_by_id("twitch_second_manager", "Twitch: менеджер трансляции", managerHost);

	timer = new QTimer(page);
	QObject::connect(timer, &QTimer::timeout, page, [] {
		updateStatus();
		updateStats();
		updateSnapshot();
#ifdef TSS_FULL
		fullTick(stream.output);
#endif
	});
	timer->start(1000);
	registerRemote();
#ifdef TSS_FULL
	fullInit({[] { return ui.nick->text().trimmed().toLower(); },
		  [] { return !ui.key->text().trimmed().isEmpty(); }});
#endif
}

void obs_module_unload(void)
{
	obs_frontend_remove_event_callback(onEvent, nullptr);
}
