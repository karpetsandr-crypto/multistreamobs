// Дополнения полной версии: чек-лист, анонс, метки, отчёт.
#pragma once
#include <obs.h>
#include <QString>
#include <QWidget>
#include <functional>

struct FullHooks {
	std::function<QString()> twitchNick;
	std::function<bool()> hasTwitchKey;
	std::function<void(QWidget *, bool connection)> addSettings; // разделы для вкладки «Настройки»
};

QWidget *fullInit(const FullHooks &hooks); // возвращает вкладку «Помощник»
void fullStart();  // чек-лист и старт эфира
int fullViewers(); // зрители YouTube, -1 — неизвестно
void fullTick(obs_output_t *twitch);
bool fullAddMark(const QString &label); // только из потока интерфейса
void fullExit();
QString fullYoutube();
QString fullLiveLink(); // ссылка на идущий эфир YouTube или пусто
void fullSetYoutube(const QString &value);

// Реклама YouTube для пульта
struct FullAdState {
	bool ready = false; // вход выполнен
	int left = 0;       // секунд до конца рекламы
	QString status;
};
void fullAd(int seconds); // только из потока интерфейса
FullAdState fullAdState();
