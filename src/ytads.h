// Вход в YouTube (название и ссылка эфира, зрители, реклама) через собственный проект Google Cloud пользователя
// (инструкция в docs/) и метод liveBroadcasts.cuepoint. Всё вызывается из потока интерфейса.
#pragma once
#include <QString>
#include <functional>

class QObject;

namespace ytads {

// changed вызывается, когда меняется состояние входа или текст для пользователя.
void init(QObject *context, std::function<void()> changed);
bool loadClientFile(const QString &path); // JSON, скачанный из Google Cloud
bool hasClient();
bool signedIn();
void login(); // открывает браузер
void logout();
void insert(int seconds);
int secondsLeft();    // сколько ещё идёт вставленная реклама
QString statusText(); // последнее сообщение, может быть пустым

// Ниже — блокирующие запросы, только из сетевого потока.
struct Live {
	QString id, title;
	bool isPrivate = false;
};
bool findLive(Live &live, bool upcoming); // false — без входа или эфира нет
int viewers(const QString &videoId);      // -1 — неизвестно

} // namespace ytads
