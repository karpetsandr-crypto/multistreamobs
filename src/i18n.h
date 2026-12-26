// Строки интерфейса берутся из data/locale/<язык OBS>.ini, запасной язык — английский.
#pragma once
#include <obs-module.h>
#include <QString>

inline QString T(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}
