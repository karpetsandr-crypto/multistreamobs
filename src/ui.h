// Общие элементы оформления. Цвета фона и текста берутся из темы OBS.
#pragma once
#include <QFrame>
#include <QLabel>
#include <QScrollArea>
#include <QString>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWidget>

inline QString uiStyle()
{
	return "QFrame#card { border: 1px solid rgba(128,128,128,0.35); border-radius: 8px; }"
	       "QPushButton#primary { background: #7b4ddb; color: white; font-weight: bold;"
	       " padding: 9px; border: none; border-radius: 6px; }"
	       "QPushButton#primary:hover { background: #8d63e6; }"
	       "QPushButton#primary[live=\"true\"] { background: #c0392b; }"
	       "QPushButton#secondary { padding: 7px; border: 1px solid #7b4ddb; border-radius: 6px; background: transparent; }"
	       "QPushButton#secondary:hover { background: rgba(123,77,219,0.2); }"
	       "QPushButton#secondary[live=\"true\"] { background: #c0392b; border-color: #c0392b; color: white; }"
	       "QToolButton#section { border: none; font-weight: bold; padding: 6px 0; }"
	       "QTabBar::tab { padding: 7px 7px; border: none; border-bottom: 2px solid transparent; }"
	       "QTabBar::tab:selected { border-bottom: 2px solid #9b72ff; font-weight: bold; }"
	       "QLabel#muted { color: gray; }"
	       "QLabel#heading { color: #9b72ff; font-weight: bold; padding-top: 8px; }"
	       "QLabel#warning { background: #c0392b; color: white; font-weight: bold; padding: 7px; border-radius: 6px; }"
	       "QLabel#big { font-size: 18px; font-weight: bold; }";
}

// Сворачиваемый раздел с заголовком-стрелкой.
inline QWidget *uiSection(const QString &title, QWidget *content, bool open)
{
	auto *card = new QFrame();
	card->setObjectName("card");
	auto *layout = new QVBoxLayout(card);
	layout->setContentsMargins(10, 4, 10, 6);
	auto *head = new QToolButton(card);
	head->setObjectName("section");
	head->setText(title);
	head->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
	head->setCheckable(true);
	head->setChecked(open);
	head->setArrowType(open ? Qt::DownArrow : Qt::RightArrow);
	layout->addWidget(head);
	layout->addWidget(content);
	content->setVisible(open);
	QObject::connect(head, &QToolButton::toggled, content, [head, content](bool on) {
		head->setArrowType(on ? Qt::DownArrow : Qt::RightArrow);
		content->setVisible(on);
	});
	return card;
}

inline QScrollArea *uiScroll(QWidget *content)
{
	auto *scroll = new QScrollArea();
	scroll->setFrameShape(QFrame::NoFrame);
	scroll->setWidgetResizable(true);
	scroll->setWidget(content);
	return scroll;
}
