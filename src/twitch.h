// Вход в Twitch (код устройства, без секрета приложения) и запросы к Twitch API.
#pragma once
#include <QByteArray>
#include <QString>
#include <QStringList>
#include <functional>
#include <initializer_list>
#include <utility>

class QObject;

namespace twitch {

struct Reply {
	long code = 0;
	QByteArray body;
	bool ok() const { return code >= 200 && code < 300; }
};

struct Hooks {
	std::function<QString()> clientIdField;          // нужен, только если ID не встроен в сборку
	std::function<void(const QString &)> status;     // текст состояния входа
	std::function<void(const QString &, const QString &)> account; // ник и ключ трансляции (ключ может быть пустым)
};

void init(QObject *context, const Hooks &hooks);
void listen(std::function<void()> loggedIn); // вызывается после успешного входа
bool builtInClientId();
QString clientId();
bool signedIn();
void login();          // из потока интерфейса
void refreshAccount(); // перечитать ник и ключ
void async(std::function<void()> job);
void post(std::function<void()> action); // выполнить в потоке интерфейса
void shutdown();                         // дождаться сетевых запросов

Reply http(const QString &url, const QByteArray *post, const char *type, const QStringList &headers = {},
	   const char *method = nullptr);
QByteArray form(std::initializer_list<std::pair<const char *, QString>> pairs);
// Подставляет id канала вместо %ID%. code == 0 — нет входа или связи.
Reply helix(const QString &clientId, QString path, const QByteArray *json = nullptr, const char *method = nullptr);

} // namespace twitch
