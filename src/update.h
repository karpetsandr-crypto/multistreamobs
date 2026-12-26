// Сведения о плагине и обновление из релизов GitHub.
#pragma once
#include <QWidget>
#include <functional>

struct UpdateHooks {
	std::function<bool()> isAuto;                        // ставить обновления без нажатия
	std::function<void(const QString &)> available;      // найдена новая версия (для главной панели)
};

QWidget *updateInit(const UpdateHooks &hooks); // раздел «О плагине»
void updateCheck(bool manual);
void updateStart();   // скачать найденную версию
void updateOnExit();  // запустить скачанный установщик
void updateStop();
