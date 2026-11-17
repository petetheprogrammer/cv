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
        QWidget { color: #20262f; font-family: 'Segoe UI'; font-size: 12px; }
        QDialog { background: #d3d6d4; }
        QLabel { background: transparent; border: none; padding: 0; }
        QLabel[role="eyebrow"] { color: #9b412d; font-size: 10px; font-weight: 700; letter-spacing: 2px; }
        QLabel[role="heading"] { color: #20262f; font-size: 26px; font-weight: 600; }
        QLabel[role="section"] { color: #20262f; font-size: 15px; font-weight: 600; padding-bottom: 4px; }
        QLabel[role="hint"], QLabel#cvRuntime { color: #495663; font-size: 12px; }
        QLabel[role="status"] { color: #20262f; background: #d5e6ee; border: 1px solid #bbc3c2; border-left: 3px solid #18638c; border-radius: 6px; padding: 11px; }
        QGroupBox { background: #dfe1dd; border: 1px solid #bbc3c2; border-radius: 9px; margin-top: 12px; padding: 18px 12px 12px; font-weight: 600; }
        QGroupBox::title { subcontrol-origin: margin; left: 14px; padding: 0 5px; color: #20262f; }
        QFrame[role="controlCard"] { background: #dfe1dd; border: 1px solid #bbc3c2; border-radius: 9px; }
        QLineEdit, QComboBox, QSpinBox, QDoubleSpinBox, QPlainTextEdit { background: #e9ebe7; color: #20262f; border: 1px solid #bbc3c2; border-radius: 6px; padding: 7px 9px; selection-background-color: #d5e6ee; selection-color: #20262f; }
        QLineEdit:focus, QComboBox:focus, QSpinBox:focus, QDoubleSpinBox:focus, QPlainTextEdit:focus { border-color: #18638c; }
        QLineEdit:read-only { color: #495663; background: #d3d6d4; }
        QLineEdit:disabled, QComboBox:disabled, QSpinBox:disabled, QDoubleSpinBox:disabled { color: #495663; border-color: #bbc3c2; background: #d5d8d6; }
        QComboBox { padding-right: 25px; min-height: 18px; }
        QComboBox::drop-down { width: 23px; border: none; }
        QComboBox::down-arrow { image: url(:/controls/down.xpm); width: 9px; height: 5px; }
        QComboBox QAbstractItemView { color: #20262f; background: #e9ebe7; border: 1px solid #798793; padding: 4px; selection-background-color: #d5e6ee; selection-color: #20262f; outline: none; }
        QSpinBox, QDoubleSpinBox { padding-right: 23px; min-height: 18px; }
        QSpinBox::up-button, QDoubleSpinBox::up-button { subcontrol-origin: border; subcontrol-position: top right; width: 20px; border-left: 1px solid #bbc3c2; }
        QSpinBox::down-button, QDoubleSpinBox::down-button { subcontrol-origin: border; subcontrol-position: bottom right; width: 20px; border-left: 1px solid #bbc3c2; }
        QSpinBox::up-arrow, QDoubleSpinBox::up-arrow { image: url(:/controls/up.xpm); width: 9px; height: 5px; }
        QSpinBox::down-arrow, QDoubleSpinBox::down-arrow { image: url(:/controls/down.xpm); width: 9px; height: 5px; }
        QPushButton { color: #20262f; background: #cbd1d0; border: 1px solid transparent; border-radius: 6px; padding: 8px 12px; font-weight: 600; }
        QPushButton:hover { background: #d5e6ee; border-color: #18638c; }
        QPushButton:pressed { background: #dfe1dd; }
        QPushButton:focus { border-color: #18638c; }
        QPushButton:checked { background: #d5e6ee; color: #20262f; border-color: #18638c; }
        QPushButton[role="primary"], QPushButton#cvSettingsStart, QPushButton#swingStartVision { background: #80c8f2; color: #122a37; border-color: transparent; }
        QPushButton[role="primary"]:hover, QPushButton#cvSettingsStart:hover, QPushButton#swingStartVision:hover { background: #a1d8f9; }
        QPushButton#cvSettingsStop:enabled, QPushButton#pinpointStop:enabled { background: #fff1e9; border-color: #d79980; color: #963e29; }
        QPushButton:disabled, QPushButton[role="primary"]:disabled, QPushButton#cvSettingsStart:disabled, QPushButton#swingStartVision:disabled, QPushButton#cvSettingsStop:disabled { background: #d5d8d6; border-color: #bbc3c2; color: #495663; }
        QCheckBox { spacing: 9px; padding: 5px 0; }
        QCheckBox:disabled { color: #495663; }
        QCheckBox::indicator { width: 16px; height: 16px; border: 1px solid #798793; border-radius: 4px; background: #e9ebe7; }
        QCheckBox::indicator:hover { border-color: #18638c; }
        QCheckBox::indicator:checked { background: #18638c; border-color: #798793; image: url(:/controls/check.xpm); }
        QCheckBox::indicator:disabled { background: #d5d8d6; border-color: #bbc3c2; }
        QCheckBox[role="output"] { background: #d5e6ee; border: 1px solid #bbc3c2; border-radius: 7px; padding: 12px; font-weight: 600; }
        QCheckBox[role="output"]:checked { background: #e4f1e9; border-color: #337764; color: #245b40; }
        QCheckBox[role="output"]:disabled { background: #d5d8d6; border-color: #bbc3c2; color: #495663; }
        QSlider::groove:horizontal { height: 5px; background: #d5d8d6; border-radius: 2px; }
        QSlider::sub-page:horizontal { background: #18638c; border-radius: 2px; }
        QSlider::handle:horizontal { width: 16px; margin: -6px 0; background: #80c8f2; border: 1px solid #798793; border-radius: 8px; }
        QSlider::handle:horizontal:hover, QSlider::handle:horizontal:focus { background: #e9ebe7; border-color: #798793; }
        QSlider::sub-page:horizontal:disabled { background: #96aaba; }
        QSlider::handle:horizontal:disabled { background: #96aaba; border-color: #96aaba; }
        QToolButton { color: #18638c; background: #e9ebe7; border: 1px solid #bbc3c2; border-radius: 6px; padding: 8px 10px; font-weight: 600; }
        QToolButton:hover, QToolButton:checked { background: #d5e6ee; border-color: #798793; }
        QTabWidget::pane { border: none; border-radius: 9px; background: #d3d6d4; top: -1px; }
        QTabBar::tab { background: transparent; color: #495663; padding: 10px 18px; border-bottom: 2px solid transparent; margin-right: 4px; font-weight: 600; }
        QTabBar::tab:selected { color: #18638c; border-bottom-color: #18638c; }
        QTabBar::tab:hover { color: #18638c; background: #d5e6ee; }
        QListWidget { background: #252d36; color: #ecedef; border: none; border-radius: 9px; padding: 6px; outline: none; }
        QListWidget::item { padding: 13px 10px; margin: 2px 0; border-radius: 6px; border-left: 3px solid transparent; font-weight: 600; }
        QListWidget::item:hover { background: #35414c; color: #ffffff; }
        QListWidget::item:selected { background: #374957; color: #ffffff; border-left-color: #80c8f2; }
        QScrollArea, QStackedWidget { background: transparent; border: none; }
        QScrollArea > QWidget > QWidget { background: #d3d6d4; }
        QWidget#swingPage { background: #d3d6d4; border: none; border-radius: 9px; }
        QScrollBar:vertical { background: #d3d6d4; width: 8px; margin: 2px 0; }
        QScrollBar::handle:vertical { background: #798793; min-height: 30px; border-radius: 4px; }
        QScrollBar::handle:vertical:hover { background: #798793; }
        QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }
        QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; }
        QPlainTextEdit { font-family: 'Consolas'; font-size: 12px; }
        QToolTip { background: #e9ebe7; color: #20262f; border: 1px solid #bbc3c2; padding: 7px; }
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
