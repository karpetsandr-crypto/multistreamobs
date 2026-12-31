// Общие элементы оформления.
#pragma once
#include "brand.h"

#include <QDir>
#include <QFrame>
#include <QLabel>
#include <QPixmap>
#include <QSaveFile>
#include <QScrollArea>
#include <QString>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWidget>

// Картинка стены лежит внутри плагина; стилям Qt нужен файл, поэтому пишем его во временную папку.
inline QString uiBrickPath()
{
	static const QString path = [] {
		const QString file = QDir::tempPath() + "/kohan-stream-brick.png";
		QSaveFile out(file);
		if (out.open(QIODevice::WriteOnly)) {
			out.write(reinterpret_cast<const char *>(brandBrick), sizeof(brandBrick));
			out.commit();
		}
		return file;
	}();
	return path;
}

// Цвета взяты из логотипа и баннера: пурпурный, фиолетовый, голубой на тёмной кирпичной стене.
inline QString uiStyle()
{
	const QString accent = "qlineargradient(x1:0, y1:0, x2:1, y2:1,"
			       " stop:0 #c214ee, stop:0.55 #7a1cff, stop:1 #3d33f5)";
	const QString danger = "qlineargradient(x1:0, y1:0, x2:1, y2:1, stop:0 #ff2d6f, stop:1 #b3123f)";
	QString css =
		"#kohanRoot { background-color: #07060f; background-image: url(\"@BRICK@\"); }"
		"QDialog { background-color: #0d0b1c; }"
		"QWidget { color: #f1eeff; }"
		"QScrollArea { border: none; }"
		"QTabWidget::pane { border: none; }"
		"QFrame#card { background: rgba(19,15,40,0.94); border: 1px solid #2e2860; border-radius: 10px; }"
		"QPushButton { background: #1a1534; border: 1px solid #39316f; border-radius: 8px; padding: 6px 10px; }"
		"QPushButton:hover { background: #251d4a; border-color: #2fd4ff; }"
		"QPushButton:pressed { background: #312663; }"
		"QPushButton:disabled { color: #6c6890; border-color: #241f45; }"
		"QPushButton#primary { background: @ACCENT@; color: white; font-weight: bold;"
		" padding: 9px; border: 1px solid #d96bff; }"
		"QPushButton#primary:hover { border-color: #ffffff; }"
		"QPushButton#primary[live=\"true\"] { background: @DANGER@; border-color: #ff6b9a; }"
		"QPushButton#secondary { padding: 7px; border: 1px solid #7a1cff; background: rgba(19,15,40,0.9); }"
		"QPushButton#secondary:hover { background: #2a1a55; border-color: #2fd4ff; }"
		"QPushButton#secondary[live=\"true\"] { background: @DANGER@; border-color: #ff6b9a; }"
		"QToolButton#section { background: transparent; border: none; font-weight: bold; padding: 6px 0; }"
		"QToolButton#section:hover { color: #2fd4ff; }"
		"QLineEdit, QSpinBox, QComboBox, QPlainTextEdit, QTextEdit, QListWidget {"
		" background: #0b0919; border: 1px solid #39316f; border-radius: 6px; padding: 4px;"
		" selection-background-color: #7a1cff; }"
		"QLineEdit:focus, QSpinBox:focus, QComboBox:focus, QPlainTextEdit:focus, QTextEdit:focus {"
		" border-color: #2fd4ff; }"
		"QComboBox QAbstractItemView, QMenu { background: #16122c; border: 1px solid #39316f;"
		" selection-background-color: #7a1cff; }"
		"QMenu::item:selected { background: #7a1cff; }"
		"QCheckBox::indicator { width: 15px; height: 15px; border: 1px solid #5a50a0; border-radius: 4px;"
		" background: #0b0919; }"
		"QCheckBox::indicator:checked { background: @ACCENT@; border: 2px solid #2fd4ff; }"
		"QTabBar { background: transparent; qproperty-drawBase: 0; }"
		"QScrollBar:vertical { background: transparent; width: 8px; margin: 0; }"
		"QScrollBar::handle:vertical { background: #4a3f8c; border-radius: 4px; min-height: 30px; }"
		"QScrollBar::handle:vertical:hover { background: #7a1cff; }"
		"QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }"
		"QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; }"
		"QTabBar::tab { background: transparent; color: #9c96c4; padding: 7px 7px; border: none;"
		" border-bottom: 2px solid transparent; }"
		"QTabBar::tab:selected { color: #ffffff; border-bottom: 2px solid #d21cff; font-weight: bold; }"
		"QLabel#muted { color: #9c96c4; }"
		"QLabel#heading { color: #2fd4ff; font-weight: bold; padding-top: 8px; }"
		"QLabel#warning { background: #d9184f; color: white; font-weight: bold; padding: 7px; border-radius: 8px; }"
		"QLabel#big { font-size: 18px; font-weight: bold; }"
		"QLabel#title { font-size: 16px; font-weight: bold; }"
		"QFrame#line { border: none; min-height: 2px; max-height: 2px; background: qlineargradient(x1:0, y1:0,"
		" x2:1, y2:0, stop:0 #d21cff, stop:0.6 #7a1cff, stop:1 #2fd4ff); }";
	return css.replace("@ACCENT@", accent).replace("@DANGER@", danger).replace("@BRICK@", uiBrickPath());
}

// Красит окно или панель целиком, чтобы вид не зависел от темы OBS.
inline void uiRoot(QWidget *widget)
{
	widget->setObjectName("kohanRoot");
	widget->setAttribute(Qt::WA_StyledBackground);
	widget->setStyleSheet(uiStyle());
}

// Шапка главной панели: значок, название и цветная полоса.
inline QWidget *uiHeader(QWidget *parent)
{
	auto *head = new QWidget(parent);
	auto *layout = new QVBoxLayout(head);
	layout->setContentsMargins(0, 0, 0, 4);
	auto *row = new QHBoxLayout();
	QPixmap logo;
	logo.loadFromData(brandLogo, sizeof(brandLogo), "PNG");
	logo.setDevicePixelRatio(2);
	auto *icon = new QLabel(head);
	icon->setPixmap(logo);
	row->addWidget(icon);
	auto *title = new QLabel("KoHan Stream", head);
	title->setObjectName("title");
	row->addWidget(title);
	row->addStretch();
	layout->addLayout(row);
	auto *line = new QFrame(head);
	line->setObjectName("line");
	layout->addWidget(line);
	return head;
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
	// setWidget включает заливку фона — отключаем, чтобы была видна стена.
	scroll->viewport()->setAutoFillBackground(false);
	content->setAutoFillBackground(false);
	return scroll;
}
