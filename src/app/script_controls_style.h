#pragma once
#include <QLabel>
#include <QString>
#include <QVBoxLayout>
#include <QWidget>

namespace apollo::app {
// Shared by the four script-control panels; scoped to their dialogs so capture,
// account and workspace styling can evolve independently.
inline QString scriptControlsStyle() {
    return QStringLiteral(R"(
        QWidget { color: #19384d; font-family: 'Segoe UI'; font-size: 12px; }
        QDialog { background: #f4f8fb; }
        QLabel { background: transparent; border: none; padding: 0; }
        QLabel[role="eyebrow"] { color: #16658a; font-size: 10px; font-weight: 700; letter-spacing: 2px; }
        QLabel[role="heading"] { color: #19384d; font-size: 23px; font-weight: 600; }
        QLabel[role="section"] { color: #19384d; font-size: 15px; font-weight: 600; padding-bottom: 4px; }
        QLabel[role="hint"], QLabel#cvRuntime { color: #486476; font-size: 12px; }
        QLabel[role="status"] { color: #19384d; background: #e0f2fb; border: 1px solid #bdd1de; border-left: 3px solid #16658a; border-radius: 6px; padding: 11px; }
        QGroupBox { background: #ffffff; border: 1px solid #bdd1de; border-radius: 9px; margin-top: 12px; padding: 18px 12px 12px; font-weight: 600; }
        QGroupBox::title { subcontrol-origin: margin; left: 14px; padding: 0 5px; color: #16658a; }
        QFrame[role="controlCard"] { background: #ffffff; border: 1px solid #bdd1de; border-radius: 9px; }
        QLineEdit, QComboBox, QSpinBox, QDoubleSpinBox, QPlainTextEdit { background: #ffffff; color: #19384d; border: 1px solid #bdd1de; border-radius: 6px; padding: 7px 9px; selection-background-color: #e0f2fb; selection-color: #19384d; }
        QLineEdit:focus, QComboBox:focus, QSpinBox:focus, QDoubleSpinBox:focus, QPlainTextEdit:focus { border-color: #16658a; }
        QLineEdit:read-only { color: #486476; background: #f4f8fb; }
        QLineEdit:disabled, QComboBox:disabled, QSpinBox:disabled, QDoubleSpinBox:disabled { color: #486476; border-color: #bdd1de; background: #e5edf2; }
        QComboBox { padding-right: 25px; min-height: 18px; }
        QComboBox::drop-down { width: 23px; border: none; }
        QComboBox::down-arrow { image: url(:/controls/down.xpm); width: 9px; height: 5px; }
        QComboBox QAbstractItemView { color: #19384d; background: #ffffff; border: 1px solid #56819a; padding: 4px; selection-background-color: #e0f2fb; selection-color: #19384d; outline: none; }
        QSpinBox, QDoubleSpinBox { padding-right: 23px; min-height: 18px; }
        QSpinBox::up-button, QDoubleSpinBox::up-button { subcontrol-origin: border; subcontrol-position: top right; width: 20px; border-left: 1px solid #bdd1de; }
        QSpinBox::down-button, QDoubleSpinBox::down-button { subcontrol-origin: border; subcontrol-position: bottom right; width: 20px; border-left: 1px solid #bdd1de; }
        QSpinBox::up-arrow, QDoubleSpinBox::up-arrow { image: url(:/controls/up.xpm); width: 9px; height: 5px; }
        QSpinBox::down-arrow, QDoubleSpinBox::down-arrow { image: url(:/controls/down.xpm); width: 9px; height: 5px; }
        QPushButton { color: #19384d; background: #ffffff; border: 1px solid #bdd1de; border-radius: 6px; padding: 8px 12px; font-weight: 600; }
        QPushButton:hover { background: #e0f2fb; border-color: #16658a; }
        QPushButton:pressed { background: #ffffff; }
        QPushButton:focus { border-color: #16658a; }
        QPushButton:checked { background: #e0f2fb; color: #19384d; border-color: #16658a; }
        QPushButton[role="primary"], QPushButton#cvSettingsStart, QPushButton#swingStartVision { background: #80cef4; color: #19384d; border-color: #56819a; }
        QPushButton[role="primary"]:hover, QPushButton#cvSettingsStart:hover, QPushButton#swingStartVision:hover { background: #9edcfa; }
        QPushButton#cvSettingsStop:enabled, QPushButton#pinpointStop:enabled { background: #ffede5; border-color: #d78265; color: #a33e24; }
        QPushButton:disabled, QPushButton[role="primary"]:disabled, QPushButton#cvSettingsStart:disabled, QPushButton#swingStartVision:disabled, QPushButton#cvSettingsStop:disabled { background: #e5edf2; border-color: #bdd1de; color: #486476; }
        QCheckBox { spacing: 9px; padding: 5px 0; }
        QCheckBox:disabled { color: #486476; }
        QCheckBox::indicator { width: 16px; height: 16px; border: 1px solid #56819a; border-radius: 4px; background: #ffffff; }
        QCheckBox::indicator:hover { border-color: #16658a; }
        QCheckBox::indicator:checked { background: #16658a; border-color: #56819a; image: url(:/controls/check.xpm); }
        QCheckBox::indicator:disabled { background: #e5edf2; border-color: #bdd1de; }
        QCheckBox[role="output"] { background: #e0f2fb; border: 1px solid #bdd1de; border-radius: 7px; padding: 12px; font-weight: 600; }
        QCheckBox[role="output"]:checked { background: #dcf3eb; border-color: #337764; color: #175c50; }
        QCheckBox[role="output"]:disabled { background: #e5edf2; border-color: #bdd1de; color: #486476; }
        QSlider::groove:horizontal { height: 5px; background: #e5edf2; border-radius: 2px; }
        QSlider::sub-page:horizontal { background: #16658a; border-radius: 2px; }
        QSlider::handle:horizontal { width: 16px; margin: -6px 0; background: #80cef4; border: 1px solid #56819a; border-radius: 8px; }
        QSlider::handle:horizontal:hover, QSlider::handle:horizontal:focus { background: #ffffff; border-color: #56819a; }
        QSlider::sub-page:horizontal:disabled { background: #96aaba; }
        QSlider::handle:horizontal:disabled { background: #96aaba; border-color: #96aaba; }
        QToolButton { color: #16658a; background: #ffffff; border: 1px solid #bdd1de; border-radius: 6px; padding: 8px 10px; font-weight: 600; }
        QToolButton:hover, QToolButton:checked { background: #e0f2fb; border-color: #56819a; }
        QTabWidget::pane { border: 1px solid #bdd1de; border-radius: 9px; background: #f4f8fb; top: -1px; }
        QTabBar::tab { background: transparent; color: #486476; padding: 10px 18px; border-bottom: 2px solid transparent; margin-right: 4px; font-weight: 600; }
        QTabBar::tab:selected { color: #16658a; border-bottom-color: #16658a; }
        QTabBar::tab:hover { color: #16658a; background: #e0f2fb; }
        QListWidget { background: #f4f8fb; color: #486476; border: 1px solid #bdd1de; border-radius: 9px; padding: 6px; outline: none; }
        QListWidget::item { padding: 13px 10px; margin: 2px 0; border-radius: 6px; border-left: 3px solid transparent; font-weight: 600; }
        QListWidget::item:hover { background: #e0f2fb; color: #19384d; }
        QListWidget::item:selected { background: #e0f2fb; color: #19384d; border-left-color: #16658a; }
        QScrollArea, QStackedWidget { background: transparent; border: none; }
        QScrollArea > QWidget > QWidget { background: #f4f8fb; }
        QWidget#swingPage { background: #f4f8fb; border: 1px solid #bdd1de; border-radius: 9px; }
        QScrollBar:vertical { background: #f4f8fb; width: 8px; margin: 2px 0; }
        QScrollBar::handle:vertical { background: #56819a; min-height: 30px; border-radius: 4px; }
        QScrollBar::handle:vertical:hover { background: #56819a; }
        QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }
        QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; }
        QPlainTextEdit { font-family: 'Consolas'; font-size: 12px; }
        QToolTip { background: #ffffff; color: #19384d; border: 1px solid #bdd1de; padding: 7px; }
    )");
}

inline QWidget* scriptHeading(const QString& category,const QString& title,const QString& description) {
    auto* header=new QWidget;
    auto* rows=new QVBoxLayout(header);rows->setContentsMargins(0,0,0,6);rows->setSpacing(5);
    for(const auto& item:{qMakePair(category,QString("eyebrow")),qMakePair(title,QString("heading")),qMakePair(description,QString("hint"))}) {
        auto* label=new QLabel(item.first);label->setTextFormat(Qt::PlainText);label->setWordWrap(true);label->setProperty("role",item.second);rows->addWidget(label);
    }
    return header;
}
}
