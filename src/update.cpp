#include "update.h"
#include "i18n.h"
#include "version.h"

#include <curl/curl.h>

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QStringList>
#include <QVBoxLayout>

#include <atomic>
#include <thread>

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#endif

namespace {

UpdateHooks hooks;
QPointer<QWidget> box;
QPointer<QLabel> status;
QPointer<QPushButton> button;
std::thread worker;
std::atomic<bool> busy{false}, cancel{false};

// Всё ниже меняется только в потоке интерфейса.
QString newVersion, assetUrl, assetDigest, installer;

int collect(char *data, size_t size, size_t count, void *target)
{
	static_cast<QByteArray *>(target)->append(data, (qsizetype)(size * count));
	return (int)(size * count);
}

int progress(void *, curl_off_t, curl_off_t, curl_off_t, curl_off_t)
{
	return cancel ? 1 : 0; // OBS закрывается — прерываем загрузку
}

bool download(const QString &url, QByteArray &body)
{
	CURL *curl = curl_easy_init();
	if (!curl)
		return false;
	const QByteArray address = url.toUtf8();
	curl_easy_setopt(curl, CURLOPT_URL, address.constData());
	curl_easy_setopt(curl, CURLOPT_USERAGENT, "twitch-second-obs-plugin");
	curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
	curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "https");
	curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS_STR, "https");
	curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
	curl_easy_setopt(curl, CURLOPT_TIMEOUT, 600L);
	curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
	curl_easy_setopt(curl, CURLOPT_FAILONERROR, 1L);
	curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, collect);
	curl_easy_setopt(curl, CURLOPT_WRITEDATA, &body);
	curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
	curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, progress);
	const bool ok = curl_easy_perform(curl) == CURLE_OK;
	curl_easy_cleanup(curl);
	return ok;
}

// «v1.2.15» новее «1.2.9»: части сравниваются как числа.
bool newer(const QString &a, const QString &b)
{
	const QStringList x = a.split('.'), y = b.split('.');
	for (int i = 0; i < qMax(x.size(), y.size()); i++) {
		const int l = x.value(i).toInt(), r = y.value(i).toInt();
		if (l != r)
			return l > r;
	}
	return false;
}

template<typename F> void onUi(F action)
{
	if (box && !cancel)
		QMetaObject::invokeMethod(box.data(), action, Qt::QueuedConnection);
}

void show(const QString &text)
{
	if (status)
		status->setText(text);
}

template<typename F> void run(F job)
{
	if (worker.joinable())
		worker.join(); // прошлая задача уже закончилась, раз busy == false
	busy = true;
	worker = std::thread([job] {
		job();
		busy = false;
	});
}

void found(const QString &version, const QString &url, const QString &digest, bool manual)
{
	if (version.isEmpty() || url.isEmpty()) {
		if (manual)
			show(T("Update.Failed"));
		return;
	}
	if (!newer(version, TSS_VERSION)) {
		show(T("Update.Latest"));
		return;
	}
	newVersion = version;
	assetUrl = url;
	assetDigest = digest;
	show(T("Update.Available").arg(version));
	button->setText(T("Update.Install").arg(version));
	hooks.available(version);
	if (hooks.isAuto())
		updateStart();
}

} // namespace

void updateCheck(bool manual)
{
	if (busy || !box || !installer.isEmpty())
		return;
	if (QString(TSS_REPO).isEmpty()) {
		show(T("Update.DevBuild"));
		return;
	}
	show(T("Update.Checking"));
	run([manual] {
		QByteArray body;
		QString version, url, digest;
		if (download(QString("https://api.github.com/repos/%1/releases/latest").arg(TSS_REPO), body)) {
			obs_data_t *d = obs_data_create_from_json(body.constData());
			obs_data_array_t *assets = d ? obs_data_get_array(d, "assets") : nullptr;
			const QString wanted = QString("twitch-second-%1-setup.exe").arg(TSS_EDITION);
			for (size_t i = 0; assets && i < obs_data_array_count(assets); i++) {
				obs_data_t *a = obs_data_array_item(assets, i);
				if (wanted == obs_data_get_string(a, "name")) {
					url = obs_data_get_string(a, "browser_download_url");
					digest = obs_data_get_string(a, "digest");
					version = QString(obs_data_get_string(d, "tag_name")).remove('v');
				}
				obs_data_release(a);
			}
			obs_data_array_release(assets);
			obs_data_release(d);
		}
		onUi([=] { found(version, url, digest, manual); });
	});
}

void updateStart()
{
	if (busy || assetUrl.isEmpty() || !installer.isEmpty())
		return;
	show(T("Update.Downloading").arg(newVersion));
	button->setEnabled(false);
	const QString url = assetUrl, digest = assetDigest, version = newVersion;
	run([url, digest, version] {
		QByteArray body;
		bool ok = download(url, body);
		// GitHub отдаёт контрольную сумму файла — без совпадения не запускаем.
		ok = ok && digest ==
				   "sha256:" + QString::fromLatin1(
						       QCryptographicHash::hash(body, QCryptographicHash::Sha256).toHex());
		const QString path = QDir::temp().filePath("twitch-second-update-" + version + ".exe");
		if (ok) {
			QFile file(path);
			ok = file.open(QIODevice::WriteOnly) && file.write(body) == body.size();
		}
		onUi([ok, path, version] {
			if (ok) {
				installer = path;
				show(T("Update.Ready").arg(version));
				hooks.available(QString()); // кнопка на главной панели больше не нужна
			} else {
				show(T("Update.Failed"));
				button->setEnabled(true);
			}
		});
	});
}

void updateOnExit()
{
#ifdef _WIN32
	// Установщик сам дождётся, пока OBS закроется. Windows спросит права администратора.
	if (!installer.isEmpty())
		ShellExecuteW(nullptr, L"open", QDir::toNativeSeparators(installer).toStdWString().c_str(),
			      L"/SILENT /WAITOBS=1", nullptr, SW_SHOWNORMAL);
#endif
}

QWidget *updateInit(const UpdateHooks &h)
{
	hooks = h;
	curl_global_init(CURL_GLOBAL_DEFAULT);
	auto *widget = new QWidget();
	box = widget;
	auto *layout = new QVBoxLayout(widget);
	layout->setContentsMargins(0, 0, 0, 4);
	auto *about = new QLabel(QString("Twitch Second Stream %1 (%2)\nby KoHanGL").arg(TSS_VERSION, TSS_EDITION), widget);
	layout->addWidget(about);
	status = new QLabel(widget);
	status->setObjectName("muted");
	status->setWordWrap(true);
	layout->addWidget(status);
	button = new QPushButton(T("Update.Check"), widget);
	layout->addWidget(button);
	QObject::connect(button.data(), &QPushButton::clicked, widget, [] {
		if (assetUrl.isEmpty())
			updateCheck(true);
		else
			updateStart();
	});
	return widget;
}

void updateStop()
{
	cancel = true;
	if (worker.joinable())
		worker.join();
	curl_global_cleanup();
}
