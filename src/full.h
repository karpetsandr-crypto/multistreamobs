// Дополнения полной версии: чек-лист, анонс, метки, отчёт.
#pragma once
#include <obs.h>
#include <QString>
#include <functional>

struct FullHooks {
	std::function<QString()> twitchNick;
	std::function<bool()> hasTwitchKey;
};

void fullInit(const FullHooks &hooks);
void fullTick(obs_output_t *twitch);
bool fullAddMark(const QString &label); // только из потока интерфейса
void fullExit();
