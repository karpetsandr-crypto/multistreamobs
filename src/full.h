// Дополнения полной версии: чек-лист, анонс, метки, отчёт.
#pragma once
#include <obs.h>
#include <QString>
#include <QWidget>
#include <functional>

struct FullHooks {
	std::function<QString()> twitchNick;
	std::function<bool()> hasTwitchKey;
	std::function<void(QWidget *)> addSettings; // разделы для вкладки «Настройки»
};

QWidget *fullInit(const FullHooks &hooks); // возвращает вкладку «Помощник»
void fullTick(obs_output_t *twitch);
bool fullAddMark(const QString &label); // только из потока интерфейса
void fullExit();
QString fullYoutube();
QString fullLiveLink(); // ссылка на идущий эфир YouTube или пусто
void fullSetYoutube(const QString &value);
