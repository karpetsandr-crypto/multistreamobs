// Название эфира прямо из окна OBS «Настройка трансляции YouTube»: не нужно ждать начала эфира,
// и подходит любой вид доступа. Зависит от устройства этого окна в OBS 33.0.3.
#pragma once
#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QRegularExpression>
#include <QString>
#include <QTabWidget>
#include <cstring>

inline bool isYoutubeDialog(const QObject *object)
{
	return std::strcmp(object->metaObject()->className(), "OBSYoutubeActions") == 0;
}

// Пусто, если прочитать не получилось.
inline QString youtubeDialogTitle(const QDialog *dialog)
{
	const auto *tabs = dialog->findChild<QTabWidget *>("tabWidget");
	if (!tabs)
		return {};
	if (tabs->currentIndex() == 0) { // «Создать новую трансляцию»
		const auto *edit = dialog->findChild<QLineEdit *>("title");
		return edit ? edit->text().trimmed() : QString();
	}
	// «Выбрать существующую»: выбранная строка помечена, название стоит внутри <big>…</big>.
	static const QRegularExpression big("<big>(.*?)</big>");
	for (const QLabel *label : dialog->findChildren<QLabel *>())
		if (label->property("class").toString() == "row-selected")
			return big.match(label->text()).captured(1).trimmed();
	return {};
}
