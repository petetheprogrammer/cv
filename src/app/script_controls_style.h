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
        QWidget { color: #edf1f4; font-family: 'Segoe UI'; font-size: 12px; }
        QDialog { background: #191e24; }
        QLabel { background: transparent; border: none; padding: 0; }
        QLabel[role="eyebrow"] { color: #f2a88e; font-size: 10px; font-weight: 700; letter-spacing: 2px; }
        QLabel[role="heading"] { color: #edf1f4; font-size: 26px; font-weight: 600; }
        QLabel[role="section"] { color: #edf1f4; font-size: 15px; font-weight: 600; padding-bottom: 4px; }
        QLabel[role="hint"], QLabel#cvRuntime { color: #b2bec9; font-size: 12px; }
        QLabel[role="status"] { color: #edf1f4; background: #223b4c; border: 1px solid #3a454f; border-left: 3px solid #81c9f3; border-radius: 6px; padding: 11px; }
        QGroupBox { background: #20262d; border: 1px solid #3a454f; border-radius: 9px; margin-top: 12px; padding: 18px 12px 12px; font-weight: 600; }
        QGroupBox::title { subcontrol-origin: margin; left: 14px; padding: 0 5px; color: #edf1f4; }
        QFrame[role="controlCard"] { background: #20262d; border: 1px solid #3a454f; border-radius: 9px; }
        QLineEdit, QComboBox, QSpinBox, QDoubleSpinBox, QPlainTextEdit { background: #161c22; color: #edf1f4; border: 1px solid #3a454f; border-radius: 6px; padding: 7px 9px; selection-background-color: #223b4c; selection-color: #edf1f4; }
        QLineEdit:focus, QComboBox:focus, QSpinBox:focus, QDoubleSpinBox:focus, QPlainTextEdit:focus { border-color: #81c9f3; }
        QLineEdit:read-only { color: #b2bec9; background: #191e24; }
        QLineEdit:disabled, QComboBox:disabled, QSpinBox:disabled, QDoubleSpinBox:disabled { color: #8b98a4; border-color: #3a454f; background: #252b32; }
        QComboBox { padding-right: 25px; min-height: 18px; }
        QComboBox::drop-down { width: 23px; border: none; }
        QComboBox::down-arrow { image: url(:/controls/down.xpm); width: 9px; height: 5px; }
        QComboBox QAbstractItemView { color: #edf1f4; background: #161c22; border: 1px solid #647584; padding: 4px; selection-background-color: #223b4c; selection-color: #edf1f4; outline: none; }
        QSpinBox, QDoubleSpinBox { padding-right: 23px; min-height: 18px; }
        QSpinBox::up-button, QDoubleSpinBox::up-button { subcontrol-origin: border; subcontrol-position: top right; width: 20px; border-left: 1px solid #3a454f; }
        QSpinBox::down-button, QDoubleSpinBox::down-button { subcontrol-origin: border; subcontrol-position: bottom right; width: 20px; border-left: 1px solid #3a454f; }
        QSpinBox::up-arrow, QDoubleSpinBox::up-arrow { image: url(:/controls/up.xpm); width: 9px; height: 5px; }
        QSpinBox::down-arrow, QDoubleSpinBox::down-arrow { image: url(:/controls/down.xpm); width: 9px; height: 5px; }
        QPushButton { color: #edf1f4; background: #303943; border: 1px solid transparent; border-radius: 6px; padding: 8px 12px; font-weight: 600; }
        QPushButton:hover { background: #223b4c; border-color: #81c9f3; }
        QPushButton:pressed { background: #20262d; }
        QPushButton:focus { border-color: #81c9f3; }
        QPushButton:checked { background: #223b4c; color: #edf1f4; border-color: #81c9f3; }
        QPushButton[role="primary"], QPushButton#cvSettingsStart, QPushButton#swingStartVision { background: #80c8f2; color: #122a37; border-color: transparent; }
        QPushButton[role="primary"]:hover, QPushButton#cvSettingsStart:hover, QPushButton#swingStartVision:hover { background: #a1d8f9; }
        QPushButton#cvSettingsStop:enabled, QPushButton#pinpointStop:enabled { background: #412b28; border-color: #955b4b; color: #ffb299; }
        QPushButton:disabled, QPushButton[role="primary"]:disabled, QPushButton#cvSettingsStart:disabled, QPushButton#swingStartVision:disabled, QPushButton#cvSettingsStop:disabled { background: #252b32; border-color: #3a454f; color: #8b98a4; }
        QCheckBox { spacing: 9px; padding: 5px 0; }
        QCheckBox:disabled { color: #8b98a4; }
        QCheckBox::indicator { width: 16px; height: 16px; border: 1px solid #647584; border-radius: 4px; background: #161c22; }
        QCheckBox::indicator:hover { border-color: #81c9f3; }
        QCheckBox::indicator:checked { background: #27658a; border-color: #647584; image: url(:/controls/check.xpm); }
        QCheckBox::indicator:disabled { background: #252b32; border-color: #3a454f; }
        QCheckBox[role="output"] { background: #223b4c; border: 1px solid #3a454f; border-radius: 7px; padding: 12px; font-weight: 600; }
        QCheckBox[role="output"]:checked { background: #203831; border-color: #467e66; color: #9bd8bb; }
        QCheckBox[role="output"]:disabled { background: #252b32; border-color: #3a454f; color: #8b98a4; }
        QSlider::groove:horizontal { height: 5px; background: #252b32; border-radius: 2px; }
        QSlider::sub-page:horizontal { background: #81c9f3; border-radius: 2px; }
        QSlider::handle:horizontal { width: 16px; margin: -6px 0; background: #80c8f2; border: 1px solid #647584; border-radius: 8px; }
        QSlider::handle:horizontal:hover, QSlider::handle:horizontal:focus { background: #b1e0fa; border-color: #647584; }
        QSlider::sub-page:horizontal:disabled { background: #495561; }
        QSlider::handle:horizontal:disabled { background: #495561; border-color: #495561; }
        QToolButton { color: #81c9f3; background: #161c22; border: 1px solid #3a454f; border-radius: 6px; padding: 8px 10px; font-weight: 600; }
        QToolButton:hover, QToolButton:checked { background: #223b4c; border-color: #647584; }
        QTabWidget::pane { border: none; border-radius: 9px; background: #191e24; top: -1px; }
        QTabBar::tab { background: transparent; color: #b2bec9; padding: 10px 18px; border-bottom: 2px solid transparent; margin-right: 4px; font-weight: 600; }
        QTabBar::tab:selected { color: #81c9f3; border-bottom-color: #81c9f3; }
        QTabBar::tab:hover { color: #81c9f3; background: #223b4c; }
        QListWidget { background: #141a20; color: #ecedef; border: none; border-radius: 9px; padding: 6px; outline: none; }
        QListWidget::item { padding: 13px 10px; margin: 2px 0; border-radius: 6px; border-left: 3px solid transparent; font-weight: 600; }
        QListWidget::item:hover { background: #35414c; color: #ffffff; }
        QListWidget::item:selected { background: #374957; color: #ffffff; border-left-color: #80c8f2; }
        QScrollArea, QStackedWidget { background: transparent; border: none; }
        QScrollArea > QWidget > QWidget { background: #191e24; }
        QWidget#swingPage { background: #191e24; border: none; border-radius: 9px; }
        QScrollBar:vertical { background: #191e24; width: 8px; margin: 2px 0; }
        QScrollBar::handle:vertical { background: #647584; min-height: 30px; border-radius: 4px; }
        QScrollBar::handle:vertical:hover { background: #647584; }
        QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }
        QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; }
        QPlainTextEdit { font-family: 'Consolas'; font-size: 12px; }
        QToolTip { background: #161c22; color: #edf1f4; border: 1px solid #3a454f; padding: 7px; }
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
