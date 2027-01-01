// KoHan Stream: второй поток на Twitch + чат и менеджер трансляции в док-панелях.
// Основные настройки OBS (YouTube) не меняются.
#include <obs-module.h>
#include <obs-frontend-api.h>
#include <util/platform.h>
#include <browser-panel.hpp>
#include "obs-websocket-api.h"
#include "ui.h"
#include "i18n.h"
#include "mic.h"
#include "picture.h"
#include "update.h"
#include "twitch.h"
#include "lanip.h"
#include "secret.h"
#ifdef TSS_FULL
#include "full.h"
#endif

#include <atomic>
#include <mutex>
#include <string>

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDockWidget>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMainWindow>
#include <QMessageBox>
#include <QFile>
#include <QElapsedTimer>
#include <QFormLayout>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QDesktopServices>
#include <QFileInfo>
#include <QPointer>
#include <QProcess>
#include <QUrl>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QSpinBox>
#include <QTabWidget>
#include <QTimer>
#include <QVBoxLayout>

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE("twitch-second", "en-US")

namespace {

// ---------- Поток ----------

struct Stream {
	obs_output_t *output = nullptr;
	obs_encoder_t *video = nullptr;
	obs_encoder_t *audio = nullptr;
	obs_service_t *service = nullptr;

	// Конец эфира или неудачное подключение. Приходит сигналом из потока вывода.
	std::atomic<bool> ended{true};

	bool active() const { return output && obs_output_active(output); }
	// Пока идёт подключение, OBS ещё не считает вывод активным.
	bool busy() const { return output && (obs_output_active(output) || !ended); }

	void release()
	{
		if (output) {
			if (busy())
				obs_output_force_stop(output);
			obs_output_release(output);
		}
		ended = true;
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
	QLineEdit *nick, *key, *server, *clientId;
	QComboBox *encoder, *size, *preset;
	QSpinBox *vbitrate, *abitrate;
	QCheckBox *autoStart, *remote, *micGuard, *micSilence, *pictureGuard, *autoUpdate;
	QLabel *status, *remoteStatus, *micWarning, *pictureWarning, *twitchState;
	QPushButton *remoteLogin, *toggle, *update, *go;
	QLabel *youtubeChip, *twitchChip;
} ui;

QPointer<QWidget> settingsPage, chatHost, managerHost;
QPointer<QTimer> timer;
QCef *cef = nullptr;
QCefCookieManager *cookies = nullptr;
QCefWidget *chatView = nullptr;
QCefWidget *managerView = nullptr;
os_cpu_usage_info_t *cpu = nullptr;
bool wanted = false;
int twitchViewers = -1;
qint64 viewersNext = 0;
bool wizardDone = false;
QPointer<QLabel> wizardState; // строка состояния входа в окне первого запуска

void setStatus(const QString &text)
{
	if (settingsPage)
		ui.status->setText(text);
	blog(LOG_INFO, "[twitch-second] %s", text.toUtf8().constData());
}

// ---------- Доступ из другой сети: встроенный Tailscale (twitch-link.exe) ----------

QPointer<QProcess> linkProcess;
QString loginUrl;

void stopLink()
{
	if (!linkProcess)
		return;
	linkProcess->disconnect();
	linkProcess->closeWriteChannel(); // помощник завершается сам
	if (!linkProcess->waitForFinished(3000)) {
		linkProcess->kill();
		linkProcess->waitForFinished(1000);
	}
	delete linkProcess.data();
}

void showLink(const QString &state, const QString &url, const QString &name = {})
{
	loginUrl = url;
	ui.remoteLogin->setVisible(!url.isEmpty());
	ui.remoteStatus->setText(state == "Running"            ? T("Link.Ready")
				 : state == "NeedsLogin"       ? T("Link.NeedsLogin")
				 : state == "NeedsMachineAuth" ? T("Link.NeedsAuth")
							       : T("Link.Connecting"));
	// Это имя выбирают в приложении, если компьютеров несколько.
	if (state == "Running" && !name.isEmpty())
		ui.remoteStatus->setText(ui.remoteStatus->text() + "\n" + T("Link.Name").arg(name));
}

void applyLink()
{
	if (!ui.remote->isChecked()) {
		stopLink();
		ui.remoteLogin->hide();
		ui.remoteStatus->setText(T("Link.Off"));
		return;
	}
	if (linkProcess)
		return;
	const QString program = QFileInfo(QString::fromUtf8(obs_get_module_binary_path(obs_current_module())))
					.absolutePath() +
				"/twitch-link.exe";
	char *dir = obs_module_config_path("tailscale");
	os_mkdirs(dir);
	const QString state = QString::fromUtf8(dir);
	bfree(dir);

	linkProcess = new QProcess(settingsPage);
	QObject::connect(linkProcess.data(), &QProcess::readyReadStandardOutput, settingsPage, [] {
		while (linkProcess && linkProcess->canReadLine()) {
			const QString line = QString::fromUtf8(linkProcess->readLine()).trimmed();
			showLink(line.section('|', 0, 0), line.section('|', 1, 1), line.section('|', 2, 2));
		}
	});
	QObject::connect(linkProcess.data(), &QProcess::errorOccurred, settingsPage,
			 [] { ui.remoteStatus->setText(T("Link.Failed")); });
	QObject::connect(linkProcess.data(), &QProcess::finished, settingsPage,
			 [] { ui.remoteStatus->setText(T("Link.Stopped")); });
	showLink("Starting", {});
	linkProcess->start(program, {"-dir", state});
}

void saveSettings()
{
	char *dir = obs_module_config_path("");
	char *file = obs_module_config_path("settings.json");
	os_mkdirs(dir);

	obs_data_t *d = obs_data_create();
	obs_data_set_bool(d, "wizardDone", wizardDone);
	obs_data_set_string(d, "clientId", ui.clientId->text().trimmed().toUtf8().constData());
	obs_data_set_string(d, "nick", ui.nick->text().trimmed().toUtf8().constData());
	obs_data_set_string(d, "key", sealSecret(ui.key->text().trimmed()).toUtf8().constData());
	obs_data_set_string(d, "server", ui.server->text().trimmed().toUtf8().constData());
	obs_data_set_string(d, "encoder", ui.encoder->currentData().toString().toUtf8().constData());
	obs_data_set_int(d, "size", ui.size->currentIndex());
	obs_data_set_string(d, "preset", ui.preset->currentText().toUtf8().constData());
	obs_data_set_int(d, "vbitrate", ui.vbitrate->value());
	obs_data_set_int(d, "abitrate", ui.abitrate->value());
	obs_data_set_bool(d, "auto", ui.autoStart->isChecked());
	obs_data_set_bool(d, "remote", ui.remote->isChecked());
	obs_data_set_bool(d, "micGuard", ui.micGuard->isChecked());
	obs_data_set_bool(d, "micSilence", ui.micSilence->isChecked());
	obs_data_set_bool(d, "pictureGuard", ui.pictureGuard->isChecked());
	obs_data_set_bool(d, "autoUpdate", ui.autoUpdate->isChecked());
	if (!obs_data_save_json_safe(d, file, "tmp", "bak"))
		setStatus(T("Error.Save"));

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
	obs_data_set_default_string(d, "preset", "p5");
	obs_data_set_default_int(d, "vbitrate", 6000);
	obs_data_set_default_int(d, "abitrate", 160);
	obs_data_set_default_bool(d, "auto", true);
	obs_data_set_default_bool(d, "micGuard", true);
	obs_data_set_default_bool(d, "pictureGuard", true);
	obs_data_set_default_bool(d, "autoUpdate", true);

	// Кто уже пользовался плагином, тому окно первого запуска не нужно.
	wizardDone = obs_data_get_bool(d, "wizardDone") || !QString(obs_data_get_string(d, "key")).isEmpty();
	QString clientId = obs_data_get_string(d, "clientId");
	if (clientId.isEmpty()) { // раньше ID хранился в настройках полной версии
		char *old = obs_module_config_path("full.json");
		obs_data_t *f = obs_data_create_from_json_file_safe(old, "bak");
		if (f)
			clientId = obs_data_get_string(f, "clientId");
		obs_data_release(f);
		bfree(old);
	}
	ui.clientId->setText(clientId);
	ui.nick->setText(obs_data_get_string(d, "nick"));
	const QString key = QString::fromUtf8(obs_data_get_string(d, "key"));
	ui.key->setText(openSecret(key));
	ui.server->setText(obs_data_get_string(d, "server"));
	// Без выбора пользователя берётся аппаратный энкодер той видеокарты, что стоит в компьютере.
	int i = ui.encoder->findData(QString(obs_data_get_string(d, "encoder")));
	for (const char *id : {"obs_nvenc_h264_tex", "jim_nvenc", "h264_texture_amf", "obs_qsv11_v2", "obs_qsv11",
			       "obs_x264"}) {
		if (i < 0)
			i = ui.encoder->findData(QString(id));
	}
	ui.encoder->setCurrentIndex(i < 0 ? 0 : i);
	ui.size->setCurrentIndex((int)obs_data_get_int(d, "size"));
	ui.preset->setCurrentText(obs_data_get_string(d, "preset"));
	ui.vbitrate->setValue((int)obs_data_get_int(d, "vbitrate"));
	ui.abitrate->setValue((int)obs_data_get_int(d, "abitrate"));
	ui.autoStart->setChecked(obs_data_get_bool(d, "auto"));
	ui.remote->setChecked(obs_data_get_bool(d, "remote"));
	ui.micGuard->setChecked(obs_data_get_bool(d, "micGuard"));
	ui.micSilence->setChecked(obs_data_get_bool(d, "micSilence"));
	ui.pictureGuard->setChecked(obs_data_get_bool(d, "pictureGuard"));
	ui.autoUpdate->setChecked(obs_data_get_bool(d, "autoUpdate"));
	obs_data_release(d);
	// Ключ из прошлой версии перезаписывается зашифрованным (дважды — и копия .bak).
	if (!key.isEmpty() && !isSealed(key)) {
		saveSettings();
		saveSettings();
	}
}

void startStream()
{
	if (!settingsPage)
		return;
	if (stream.busy()) {
		setStatus(T("Status.AlreadyRunning"));
		return;
	}
	const QByteArray key = ui.key->text().trimmed().toUtf8();
	const QByteArray server = ui.server->text().trimmed().toUtf8();
	const QByteArray encoder = ui.encoder->currentData().toString().toUtf8();
	if (key.isEmpty()) {
		setStatus(T("Status.NoKey"));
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
		setStatus(T("Status.CreateFailed"));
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

	signal_handler_connect(
		obs_output_get_signal_handler(stream.output), "stop",
		[](void *, calldata_t *) { stream.ended = true; }, nullptr);
	stream.ended = false;
	if (obs_output_start(stream.output)) {
		wanted = true;
		setStatus(T("Status.Connecting"));
	} else {
		stream.ended = true;
		const char *error = obs_output_get_last_error(stream.output);
		setStatus(T("Status.StartFailed").arg(error ? QString::fromUtf8(error) : T("Status.SeeLog")));
	}
}

void stopStream()
{
	wanted = false;
	if (!stream.busy())
		return;
	// Обычная остановка во время подключения ничего не делает — там нужна принудительная.
	if (stream.active())
		obs_output_stop(stream.output);
	else
		obs_output_force_stop(stream.output);
	setStatus(T("Status.TwitchStopped"));
}

void updateStatus()
{
	if (!settingsPage || !stream.output || !wanted)
		return;
	if (obs_output_reconnecting(stream.output)) {
		ui.status->setText(T("Status.Reconnecting"));
		return;
	}
	if (stream.active()) {
		ui.status->setText(T("Status.Live"));
		return;
	}
	if (!stream.ended)
		return; // ещё подключаемся, надпись уже стоит
	const char *error = obs_output_get_last_error(stream.output);
	wanted = false;
	setStatus(T("Status.Dropped")
			  .arg(error && *error ? QString::fromUtf8(error) : T("Status.CheckLog")));
}

// ---------- Аккаунт Twitch ----------

void openPanels();

void twitchStatus(const QString &text)
{
	if (settingsPage)
		ui.twitchState->setText(text);
	if (wizardState)
		wizardState->setText(text);
}

// Ник и ключ приходят из входа в Twitch — копировать их с сайта не нужно.
void twitchAccount(const QString &login, const QString &key)
{
	if (!settingsPage)
		return;
	if (!login.isEmpty())
		ui.nick->setText(login);
	// Свой вариант ключа с параметрами (например, ?bandwidthtest=true) не трогаем.
	if (!key.isEmpty() && !ui.key->text().contains('?'))
		ui.key->setText(key);
	saveSettings();
	openPanels();
}

// ---------- Панель статуса ----------

struct Meter {
	QLabel *state, *time, *bitrate, *dropped, *total, *viewers;
	QElapsedTimer clock, sample;
	uint64_t bytes = 0;

	void update(obs_output_t *output)
	{
		if (!output || !obs_output_active(output)) {
			clock.invalidate();
			sample.invalidate();
			state->setText(T("Meter.Offline"));
			state->setStyleSheet("color: #9c96c4");
			time->setText("00:00:00");
			bitrate->setText(T("Fmt.Kbps").arg(0));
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
			bitrate->setText(T("Fmt.Kbps").arg(delta * 8 / (uint64_t)ms));
			bytes = now;
			sample.restart();
		}

		// Цвет по загруженности сети, как квадратик в строке состояния OBS.
		const float congestion = obs_output_get_congestion(output);
		if (obs_output_reconnecting(output)) {
			state->setText(T("Meter.Reconnecting"));
			state->setStyleSheet("color: #e0a000");
		} else {
			state->setText(T("Meter.Live"));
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
		total->setText(T("Fmt.MB").arg(now / 1048576.0, 0, 'f', 1));
	}
};

Meter twitchMeter, youtubeMeter;
QLabel *systemLabel = nullptr;
QPointer<QWidget> statsPage;

QWidget *makeStatsPage()
{
	auto *page = new QWidget();
	auto *layout = new QVBoxLayout(page);
	const char *captions[] = {"Stats.Time", "Stats.Bitrate", "Stats.Dropped", "Stats.Sent", "Stats.Viewers"};

	for (Meter *m : {&youtubeMeter, &twitchMeter}) {
		auto *card = new QFrame(page);
		card->setObjectName("card");
		auto *grid = new QGridLayout(card);
		auto *name = new QLabel(m == &youtubeMeter ? "YouTube" : "Twitch", card);
		name->setObjectName("big");
		grid->addWidget(name, 0, 0);
		m->state = new QLabel(T("Meter.Offline"), card);
		grid->addWidget(m->state, 0, 1, Qt::AlignRight);
		QLabel **cells[] = {&m->time, &m->bitrate, &m->dropped, &m->total, &m->viewers};
		for (int row = 0; row < 5; row++) {
			auto *caption = new QLabel(T(captions[row]), card);
			caption->setObjectName("muted");
			grid->addWidget(caption, row + 1, 0);
			*cells[row] = new QLabel("—", card);
			grid->addWidget(*cells[row], row + 1, 1, Qt::AlignRight);
		}
		layout->addWidget(card);
	}
	systemLabel = new QLabel(page);
	systemLabel->setObjectName("muted");
	systemLabel->setWordWrap(true);
	layout->addWidget(systemLabel);
	layout->addStretch();
	return page;
}

int youtubeViewers()
{
#ifdef TSS_FULL
	return fullViewers();
#else
	return -1;
#endif
}

void pollViewers()
{
	if (!stream.active() || !twitch::signedIn()) {
		twitchViewers = -1;
		viewersNext = 0;
		return;
	}
	const qint64 now = QDateTime::currentSecsSinceEpoch();
	if (now < viewersNext)
		return;
	viewersNext = now + 30;
	const QString id = twitch::clientId();
	twitch::async([id] {
		const twitch::Reply r = twitch::helix(id, "streams?user_id=%ID%");
		const QJsonValue live = QJsonDocument::fromJson(r.body)["data"][0];
		// Пока Twitch не объявил эфир, список пуст.
		const int count = r.ok() && live.isObject() ? live["viewer_count"].toInt() : -1;
		twitch::post([count] {
			if (stream.active())
				twitchViewers = count;
		});
	});
}

// Строка под главной кнопкой: кто в эфире и сколько смотрит.
void updateChip(QLabel *chip, const char *name, bool live, bool reconnecting, int viewers)
{
	QString text = QString("● ") + name;
	if (live && viewers >= 0)
		text += QString("  👁 %1").arg(viewers);
	chip->setText(text);
	const char *color = !live ? "#9c96c4" : reconnecting ? "#ffb020" : "#2ee88f";
	chip->setStyleSheet(QString("color: %1; background: #110e24; border: 1px solid %2;"
				    " border-radius: 11px; padding: 3px 12px;")
				    .arg(color, live ? color : "#2e2860"));
}

void setButton(QPushButton *button, const QString &text, bool live)
{
	button->setText(text);
	if (button->property("live").toBool() != live) {
		button->setProperty("live", live);
		button->setStyle(button->style()); // перечитать оформление
	}
}

void updateStats()
{
	if (!statsPage)
		return;
	pollViewers();
	obs_output_t *main = obs_frontend_get_streaming_output();
	youtubeMeter.update(main);
	const bool mainLive = main && obs_output_active(main);
	const bool live = stream.active();
	const int watching = youtubeViewers();
	updateChip(ui.youtubeChip, "YouTube", mainLive, mainLive && obs_output_reconnecting(main), watching);
	updateChip(ui.twitchChip, "Twitch", live, live && obs_output_reconnecting(stream.output), twitchViewers);
	youtubeMeter.viewers->setText(mainLive && watching >= 0 ? QString::number(watching) : "—");
	twitchMeter.viewers->setText(live && twitchViewers >= 0 ? QString::number(twitchViewers) : "—");
	obs_output_release(main);
	twitchMeter.update(stream.output);

	const bool running = stream.busy();
	const bool onAir = running || obs_frontend_streaming_active();
	setButton(ui.go, T(onAir ? "Button.StopAll" : "Button.Go"), onAir);
	setButton(ui.toggle,
		  T(running                           ? "Button.Stop"
		    : obs_frontend_streaming_active() ? "Button.Add"
						      : "Button.Start"),
		  running);

	video_t *video = obs_get_video();
	systemLabel->setText(T("Stats.System")
				     .arg(obs_get_active_fps(), 0, 'f', 2)
				     .arg(cpu ? os_cpu_usage_info_query(cpu) : 0.0, 0, 'f', 1)
				     .arg(obs_get_lagged_frames())
				     .arg(video ? video_output_get_skipped_frames(video) : 0));
}

// ---------- Сторож микрофона ----------

MicGuard mic;
std::string micState; // "", "muted" или "silent" — для телефона

void updateMic()
{
	if (!settingsPage)
		return;
	const bool live = stream.active() || obs_frontend_streaming_active();
	const MicGuard::State state = mic.check(live && ui.micGuard->isChecked(), ui.micSilence->isChecked());
	const char *next = state == MicGuard::Muted ? "muted" : state == MicGuard::Silent ? "silent" : "";
	if (micState == next)
		return;
	micState = next;
	if (state != MicGuard::Ok) {
		ui.micWarning->setText(T(state == MicGuard::Muted ? "Mic.Muted" : "Mic.Silent"));
		blog(LOG_INFO, "[twitch-second] microphone warning: %s", next);
	}
	ui.micWarning->setVisible(state != MicGuard::Ok);
}

// ---------- Сторож картинки ----------

PictureGuard picture;
std::string pictureState; // "", "black" или "frozen" — для телефона

void updatePicture()
{
	if (!settingsPage)
		return;
	const bool live = stream.active() || obs_frontend_streaming_active();
	const PictureGuard::State state = picture.check(live && ui.pictureGuard->isChecked());
	const char *next = state == PictureGuard::Black ? "black" : state == PictureGuard::Frozen ? "frozen" : "";
	if (pictureState == next)
		return;
	pictureState = next;
	if (state != PictureGuard::Ok) {
		ui.pictureWarning->setText(T(state == PictureGuard::Black ? "Picture.Black" : "Picture.Frozen"));
		blog(LOG_INFO, "[twitch-second] picture warning: %s", next);
	}
	ui.pictureWarning->setVisible(state != PictureGuard::Ok);
}

// ---------- Связь с телефоном (через WebSocket-сервер OBS) ----------

// Запросы приходят не из потока интерфейса, поэтому телефон читает готовый снимок,
// а команды передаются в поток интерфейса.
struct Snapshot {
	bool active = false, reconnecting = false, autoStart = true;
	long long bytes = 0, frames = 0, dropped = 0, seconds = 0;
	double congestion = 0;
	std::string nick, status, mic, picture, youtube, adStatus;
	bool adReady = false;
	int youtubeViewers = -1, twitchViewers = -1;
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
	next.mic = micState;
	next.picture = pictureState;
	next.youtubeViewers = youtubeViewers();
	next.twitchViewers = twitchViewers;
#ifdef TSS_FULL
	next.youtube = fullLiveLink().toStdString();
	const FullAdState ad = fullAdState();
	next.adReady = ad.ready;
	next.adStatus = ad.status.toStdString();
#endif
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
	obs_data_set_string(response, "mic", snapshot.mic.c_str());
	obs_data_set_string(response, "picture", snapshot.picture.c_str());
	obs_data_set_string(response, "youtube", snapshot.youtube.c_str());
	obs_data_set_bool(response, "adReady", snapshot.adReady);
	obs_data_set_string(response, "adStatus", snapshot.adStatus.c_str());
	obs_data_set_int(response, "youtubeViewers", snapshot.youtubeViewers);
	obs_data_set_int(response, "twitchViewers", snapshot.twitchViewers);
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

void onAd(obs_data_t *, obs_data_t *, void *)
{
	onUiThread([] { fullAd(); });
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
		blog(LOG_WARNING, "[twitch-second] OBS WebSocket server is unavailable, the remote will not work");
		return;
	}
	obs_websocket_vendor_register_request(vendor, "GetStatus", onGetStatus, nullptr);
	obs_websocket_vendor_register_request(vendor, "Start", onStartTwitch, nullptr);
	obs_websocket_vendor_register_request(vendor, "Stop", onStopTwitch, nullptr);
	obs_websocket_vendor_register_request(vendor, "SetAuto", onSetAuto, nullptr);
#ifdef TSS_FULL
	obs_websocket_vendor_register_request(vendor, "Mark", onMark, nullptr);
	obs_websocket_vendor_register_request(vendor, "Ad", onAd, nullptr);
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
		setStatus(T("Error.NoBrowser"));
		return;
	}
	if (!cef->init_browser())
		cef->wait_for_browser_init();
	cookies = cef->create_cookie_manager("obs_twitch_second", true);
	openPanels();
}

// ---------- Создание док-панелей ----------

void showWizard();

QWidget *makeSettingsPage()
{
	auto *page = new QWidget();
	auto *layout = new QVBoxLayout(page);

	auto group = [page](QFormLayout *&form) {
		auto *box = new QWidget(page);
		form = new QFormLayout(box);
		form->setContentsMargins(0, 0, 0, 4);
		form->setRowWrapPolicy(QFormLayout::WrapAllRows);
		return box;
	};
	QFormLayout *account, *manual, *quality, *extra, *remote;
	QWidget *accountBox = group(account), *qualityBox = group(quality), *extraBox = group(extra),
		*remoteBox = group(remote), *manualBox = group(manual);

	ui.nick = new QLineEdit(page);
	ui.key = new QLineEdit(page);
	ui.key->setEchoMode(QLineEdit::Password);
	ui.server = new QLineEdit(page);
	ui.clientId = new QLineEdit(page);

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
	ui.size->addItems({"1920x1080", "1280x720", T("Size.AsObs")});
	ui.preset = new QComboBox(page);
	ui.preset->addItems({"p1", "p2", "p3", "p4", "p5", "p6", "p7"});

	ui.vbitrate = new QSpinBox(page);
	ui.vbitrate->setRange(1000, 6000);
	ui.vbitrate->setSingleStep(500);
	ui.vbitrate->setSuffix(T("Suffix.Kbps"));
	ui.abitrate = new QSpinBox(page);
	ui.abitrate->setRange(96, 160);
	ui.abitrate->setSingleStep(32);
	ui.abitrate->setSuffix(T("Suffix.Kbps"));

	ui.autoStart = new QCheckBox(T("Settings.AutoStart"), page);
	ui.micGuard = new QCheckBox(T("Settings.MicGuard"), page);
	ui.micSilence = new QCheckBox(T("Settings.MicSilence"), page);
	ui.pictureGuard = new QCheckBox(T("Settings.PictureGuard"), page);
	ui.status = new QLabel(T("Status.Stopped"), page);
	ui.status->setWordWrap(true);

	auto *signIn = new QPushButton(T("Twitch.Login"), page);
	signIn->setObjectName("primary");
	QObject::connect(signIn, &QPushButton::clicked, page, [] {
		saveSettings();
		twitch::login();
	});
	ui.twitchState = new QLabel(page);
	ui.twitchState->setObjectName("muted");
	ui.twitchState->setWordWrap(true);
	ui.twitchState->setTextInteractionFlags(Qt::TextSelectableByMouse);
	account->addRow(signIn);
	account->addRow(ui.twitchState);
	if (twitch::builtInClientId())
		ui.clientId->hide();
	else
		account->addRow("Client ID", ui.clientId);
	manual->addRow(T("Settings.Nick"), ui.nick);
	manual->addRow(T("Settings.Key"), ui.key);
	account->addRow(uiSection(T("Section.Manual"), manualBox, false));
	quality->addRow(T("Settings.Size"), ui.size);
	quality->addRow(T("Settings.VideoBitrate"), ui.vbitrate);
	quality->addRow(ui.autoStart);
	quality->addRow(ui.micGuard);
	quality->addRow(ui.micSilence);
	quality->addRow(ui.pictureGuard);
	extra->addRow(T("Settings.Encoder"), ui.encoder);
	extra->addRow(T("Settings.Preset"), ui.preset);
	extra->addRow(T("Settings.AudioBitrate"), ui.abitrate);
	extra->addRow(T("Settings.Server"), ui.server);
	auto presets = [extra] {
		extra->setRowVisible(ui.preset, ui.encoder->currentData().toString().contains("nvenc"));
	};
	QObject::connect(ui.encoder, &QComboBox::currentIndexChanged, page, presets);
	presets();

	ui.remote = new QCheckBox(T("Settings.Remote"), page);
	ui.remoteStatus = new QLabel(T("Link.Off"), page);
	ui.remoteStatus->setObjectName("muted");
	ui.remoteStatus->setWordWrap(true);
	ui.remoteLogin = new QPushButton(T("Link.Login"), page);
	ui.remoteLogin->hide();
	const std::string home = homeAddresses();
	if (!home.empty()) {
		auto *homeIp = new QLabel(T("Link.HomeIp").arg(QString::fromStdString(home)), page);
		homeIp->setTextInteractionFlags(Qt::TextSelectableByMouse);
		homeIp->setWordWrap(true);
		remote->addRow(homeIp);
	}
	remote->addRow(ui.remote);
	remote->addRow(ui.remoteStatus);
	remote->addRow(ui.remoteLogin);

	QWidget *aboutBox = updateInit({[] { return ui.autoUpdate->isChecked(); },
					[](const QString &version) {
						if (!ui.update)
							return;
						ui.update->setText(T("Update.Install").arg(version));
						ui.update->setVisible(!version.isEmpty());
					}});
	ui.autoUpdate = new QCheckBox(T("Update.Auto"), aboutBox);
	aboutBox->layout()->addWidget(ui.autoUpdate);

	auto *help = new QPushButton(T("Help.Open"), page);
	QObject::connect(help, &QPushButton::clicked, page, [] { showWizard(); });
	layout->addWidget(help);
	auto heading = [page, layout](const char *key) {
		auto *label = new QLabel(T(key), page);
		label->setObjectName("heading");
		layout->addWidget(label);
	};
	auto slot = [page, layout](const char *name) {
		auto *box = new QWidget(page);
		box->setObjectName(name);
		auto *inner = new QVBoxLayout(box);
		inner->setContentsMargins(0, 0, 0, 0);
		layout->addWidget(box);
		return inner;
	};
	heading("Group.Accounts");
	layout->addWidget(uiSection("Twitch", accountBox, true));
	slot("connections"); // сюда полная версия добавляет YouTube, Telegram, Discord
	heading("Group.Stream");
	slot("streaming");
	layout->addWidget(uiSection(T("Section.Quality"), qualityBox, false));
	layout->addWidget(uiSection(T("Section.Advanced"), extraBox, false));
	heading("Group.Remote");
	layout->addWidget(uiSection(T("Section.Remote"), remoteBox, false));
	heading("Group.About");
	layout->addWidget(uiSection(T("Section.About"), aboutBox, false));
	auto *note = new QLabel(T("Settings.Note"), page);
	note->setObjectName("muted");
	note->setWordWrap(true);
	layout->addWidget(note);
	layout->addStretch();

	QObject::connect(ui.remote, &QCheckBox::clicked, page, [] {
		saveSettings();
		applyLink();
	});
	QObject::connect(ui.remoteLogin, &QPushButton::clicked, page,
			 [] { QDesktopServices::openUrl(QUrl(loginUrl)); });
	return page;
}

// Подключается после загрузки настроек, чтобы загрузка сама ничего не перезаписывала.
void connectAutosave(QWidget *page)
{
	for (QLineEdit *edit : {ui.nick, ui.key, ui.server, ui.clientId})
		QObject::connect(edit, &QLineEdit::editingFinished, page, [] {
			saveSettings();
			openPanels();
		});
	for (QComboBox *box : {ui.encoder, ui.size, ui.preset})
		QObject::connect(box, &QComboBox::activated, page, [] { saveSettings(); });
	for (QSpinBox *box : {ui.vbitrate, ui.abitrate})
		QObject::connect(box, &QSpinBox::editingFinished, page, [] { saveSettings(); });
	QObject::connect(ui.autoStart, &QCheckBox::clicked, page, [] { saveSettings(); });
	for (QCheckBox *box : {ui.micGuard, ui.micSilence, ui.pictureGuard})
		QObject::connect(box, &QCheckBox::clicked, page, [] { saveSettings(); });
	QObject::connect(ui.autoUpdate, &QCheckBox::clicked, page, [] { saveSettings(); });
}

QWidget *makeBrowserHost()
{
	auto *host = new QWidget();
	auto *layout = new QVBoxLayout(host);
	layout->setContentsMargins(0, 0, 0, 0);
	auto *hint = new QLabel(T("Hint.Nick"), host);
	hint->setWordWrap(true);
	layout->addWidget(hint);
	host->setMinimumSize(200, 200);
	return host;
}

// ---------- Первый запуск и краткая инструкция ----------

QPointer<QWidget> mainPanel, statsDock;
QPointer<QDialog> wizard;

// Один раз расставляет панели, чтобы их не пришлось искать в меню.
void placeDocks()
{
	auto *window = qobject_cast<QMainWindow *>(static_cast<QWidget *>(obs_frontend_get_main_window()));
	const std::pair<QWidget *, Qt::DockWidgetArea> docks[] = {{mainPanel.data(), Qt::RightDockWidgetArea},
								  {statsDock.data(), Qt::RightDockWidgetArea},
								  {chatHost.data(), Qt::LeftDockWidgetArea}};
	for (const auto &[widget, area] : docks) {
		for (QWidget *w = widget; w; w = w->parentWidget()) {
			auto *dock = qobject_cast<QDockWidget *>(w);
			if (!dock)
				continue;
			if (window) {
				window->addDockWidget(area, dock);
				dock->setFloating(false);
			}
			dock->show();
			break;
		}
	}
}

void showWizard()
{
	if (wizard) {
		wizard->raise();
		wizard->activateWindow();
		return;
	}
	auto *dialog = new QDialog(static_cast<QWidget *>(obs_frontend_get_main_window()));
	wizard = dialog;
	dialog->setAttribute(Qt::WA_DeleteOnClose);
	dialog->setWindowTitle(T("Wizard.Title"));
	uiRoot(dialog);
	dialog->setMinimumWidth(420);
	auto *layout = new QVBoxLayout(dialog);

	auto label = [dialog, layout](const QString &text, const char *name = nullptr) {
		auto *l = new QLabel(text, dialog);
		l->setWordWrap(true);
		if (name)
			l->setObjectName(name);
		layout->addWidget(l);
		return l;
	};

	label(T("Wizard.Panels"), "muted");
	int step = 1;
#ifdef TSS_FULL
	label(T("Wizard.Youtube").arg(step++), "big");
	label(T("Hint.YouTube"));
	auto *youtube = new QLineEdit(fullYoutube(), dialog);
	youtube->setPlaceholderText("@name");
	QObject::connect(youtube, &QLineEdit::editingFinished, dialog,
			 [youtube] { fullSetYoutube(youtube->text().trimmed()); });
	layout->addWidget(youtube);
	QObject::connect(dialog, &QDialog::finished, dialog,
			 [youtube] { fullSetYoutube(youtube->text().trimmed()); });
#endif
	label(T("Wizard.Twitch").arg(step++), "big");
	label(T("Wizard.Step1Text"));
	auto *signIn = new QPushButton(T("Twitch.Login"), dialog);
	signIn->setObjectName("primary");
	QObject::connect(signIn, &QPushButton::clicked, dialog, [] { twitch::login(); });
	layout->addWidget(signIn);
	signIn->setVisible(!twitch::clientId().isEmpty());
	wizardState = label(twitch::clientId().isEmpty() ? T("Wizard.Manual") : ui.twitchState->text(), "muted");

	label(T("Wizard.StepStream").arg(step), "big");
#ifdef TSS_FULL
	label(T("Wizard.StreamFull"));
#else
	label(T("Wizard.StreamLite"));
#endif
	auto *done = new QPushButton(T("Wizard.Done"), dialog);
	QObject::connect(done, &QPushButton::clicked, dialog, &QDialog::accept);
	layout->addWidget(done);
	dialog->show();
}

void onEvent(enum obs_frontend_event event, void *)
{
	switch (event) {
	case OBS_FRONTEND_EVENT_FINISHED_LOADING:
		initBrowser();
		if (settingsPage) {
			applyLink();
			updateCheck(false);
			if (twitch::signedIn())
				twitch::refreshAccount();
			if (!wizardDone) {
				wizardDone = true;
				saveSettings();
				placeDocks();
				showWizard();
			}
		}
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
		stopLink();
		updateStop();
		twitch::shutdown();
		mic.release();
		picture.release();
		stream.release();
		closeViews();
		if (cookies) {
			cookies->FlushStore();
			delete cookies;
			cookies = nullptr;
		}
		updateOnExit(); // последним: настройки сохранены, поток и помощник остановлены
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
	// Владелец отложенных вызовов входа: живёт до выгрузки плагина.
	static QObject context;
	twitch::init(&context, {[] { return ui.clientId->text().trimmed(); }, twitchStatus, twitchAccount});
	QWidget *page = makeSettingsPage();
	settingsPage = page;
	loadSettings();
	connectAutosave(page);
	ui.twitchState->setText(T(twitch::signedIn() ? "Twitch.Saved" : "Twitch.None"));

	chatHost = makeBrowserHost();
	managerHost = makeBrowserHost();

	// Три док-панели: управление, статус эфиров и чат. Кнопка Twitch видна на любой вкладке управления.
	statsPage = makeStatsPage();
	cpu = os_cpu_usage_info_start();
	auto *panel = new QWidget();
	mainPanel = panel;
	uiRoot(panel);
	panel->setMinimumWidth(280);
	auto *layout = new QVBoxLayout(panel);
	layout->setContentsMargins(8, 8, 8, 8);

	layout->addWidget(uiHeader(panel));

	ui.go = new QPushButton(T("Button.Go"), panel);
	ui.go->setObjectName("primary");
	ui.go->setMinimumHeight(46);
	QObject::connect(ui.go, &QPushButton::clicked, panel, [] {
		if (obs_frontend_streaming_active() || stream.busy()) {
			if (QMessageBox::question(ui.go, T("Button.StopAll"), T("Confirm.StopAll")) != QMessageBox::Yes)
				return;
			obs_frontend_streaming_stop();
			stopStream();
			return;
		}
		saveSettings();
#ifdef TSS_FULL
		fullStart();
#else
		obs_frontend_streaming_start();
#endif
	});
	layout->addWidget(ui.go);
	auto *chips = new QHBoxLayout();
	chips->addWidget(ui.youtubeChip = new QLabel("● YouTube", panel), 0, Qt::AlignHCenter);
	chips->addWidget(ui.twitchChip = new QLabel("● Twitch", panel), 0, Qt::AlignHCenter);
	layout->addLayout(chips);
	updateChip(ui.youtubeChip, "YouTube", false, false, -1);
	updateChip(ui.twitchChip, "Twitch", false, false, -1);

	ui.toggle = new QPushButton(T("Button.Start"), panel);
	ui.toggle->setObjectName("secondary");
	QObject::connect(ui.toggle, &QPushButton::clicked, panel, [] {
		if (stream.busy()) {
			stopStream();
		} else {
			saveSettings();
			// Без YouTube эфир пойдёт только на Twitch — переспрашиваем.
			if (!obs_frontend_streaming_active() &&
			    QMessageBox::question(ui.toggle, T("Button.Start"), T("Confirm.TwitchOnly")) !=
				    QMessageBox::Yes)
				return;
			startStream();
		}
	});
	layout->addWidget(ui.toggle);
	layout->addWidget(ui.status);
	ui.update = new QPushButton(panel);
	ui.update->hide();
	QObject::connect(ui.update, &QPushButton::clicked, panel, [] { updateStart(); });
	layout->addWidget(ui.update);
	ui.micWarning = new QLabel(panel);
	ui.micWarning->setObjectName("warning");
	ui.micWarning->setWordWrap(true);
	ui.micWarning->hide();
	layout->addWidget(ui.micWarning);
	ui.pictureWarning = new QLabel(panel);
	ui.pictureWarning->setObjectName("warning");
	ui.pictureWarning->setWordWrap(true);
	ui.pictureWarning->hide();
	layout->addWidget(ui.pictureWarning);

	auto *tabs = new QTabWidget(panel);
	tabs->setDocumentMode(true);
	tabs->setUsesScrollButtons(false);
	layout->addWidget(tabs);
	tabs->addTab(managerHost, T("Tab.Manager"));
	tabs->addTab(uiScroll(page), T("Tab.Settings"));

	obs_frontend_add_dock_by_id("twitch_second_main", obs_module_text("Dock.Main"), panel);
	statsDock = uiScroll(statsPage);
	uiRoot(statsDock);
	statsDock->setMinimumSize(220, 200);
	obs_frontend_add_dock_by_id("twitch_second_stats", obs_module_text("Dock.Stats"), statsDock);
	obs_frontend_add_dock_by_id("twitch_second_chat", obs_module_text("Dock.Chat"), chatHost);

	timer = new QTimer(page);
	QObject::connect(timer, &QTimer::timeout, page, [] {
		updateStatus();
		updateStats();
		updateMic();
		updatePicture();
		updateSnapshot();
#ifdef TSS_FULL
		fullTick(stream.output);
#endif
	});
	timer->start(1000);
	registerRemote();
#ifdef TSS_FULL
	// Разделы полной версии встают в настройки сразу после аккаунта.
	auto *connections = static_cast<QVBoxLayout *>(page->findChild<QWidget *>("connections")->layout());
	auto *streaming = static_cast<QVBoxLayout *>(page->findChild<QWidget *>("streaming")->layout());
	tabs->insertTab(0,
			fullInit({[] { return ui.nick->text().trimmed().toLower(); },
				  [] { return !ui.key->text().trimmed().isEmpty(); },
				  [connections, streaming](QWidget *section, bool connection) {
					  (connection ? connections : streaming)->addWidget(section);
				  }}),
			T("Tab.Assistant"));
	tabs->setCurrentIndex(0);
#endif
}

void obs_module_unload(void)
{
	obs_frontend_remove_event_callback(onEvent, nullptr);
}
