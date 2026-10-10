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
        QWidget { color: #e8edf7; font-family: 'Segoe UI'; font-size: 12px; }
        QDialog { background: #141822; }
        QLabel { background: transparent; border: none; padding: 0; }
        QLabel[role="eyebrow"] { color: #a99fff; font-size: 10px; font-weight: 700; letter-spacing: 2px; }
        QLabel[role="heading"] { color: #f4f6fc; font-size: 23px; font-weight: 600; }
        QLabel[role="section"] { color: #f0f3fb; font-size: 15px; font-weight: 600; padding-bottom: 4px; }
        QLabel[role="hint"], QLabel#cvRuntime { color: #a8b3c7; font-size: 12px; }
        QLabel[role="status"] { color: #bfcae0; background: #20283a; border: 1px solid #344159; border-left: 3px solid #9187ff; border-radius: 6px; padding: 11px; }
        QGroupBox { background: #1c2230; border: 1px solid #303a4d; border-radius: 9px; margin-top: 12px; padding: 18px 12px 12px; font-weight: 600; }
        QGroupBox::title { subcontrol-origin: margin; left: 14px; padding: 0 5px; color: #c7c1ff; }
        QFrame[role="controlCard"] { background: #1c2230; border: 1px solid #303a4d; border-radius: 9px; }
        QLineEdit, QComboBox, QSpinBox, QDoubleSpinBox, QPlainTextEdit { background: #111722; color: #eef2fa; border: 1px solid #3b455b; border-radius: 6px; padding: 7px 9px; selection-background-color: #7067ce; selection-color: #ffffff; }
        QLineEdit:focus, QComboBox:focus, QSpinBox:focus, QDoubleSpinBox:focus, QPlainTextEdit:focus { border-color: #a69cff; }
        QLineEdit:read-only { color: #bac6da; background: #181e2b; }
        QLineEdit:disabled, QComboBox:disabled, QSpinBox:disabled, QDoubleSpinBox:disabled { color: #788397; border-color: #2c3445; background: #191e29; }
        QComboBox { padding-right: 25px; min-height: 18px; }
        QComboBox::drop-down { width: 23px; border: none; }
        QComboBox::down-arrow { image: url(:/controls/down.xpm); width: 9px; height: 5px; }
        QComboBox QAbstractItemView { color: #e8edf7; background: #202738; border: 1px solid #505873; padding: 4px; selection-background-color: #423b70; selection-color: #ffffff; outline: none; }
        QSpinBox, QDoubleSpinBox { padding-right: 23px; min-height: 18px; }
        QSpinBox::up-button, QDoubleSpinBox::up-button { subcontrol-origin: border; subcontrol-position: top right; width: 20px; border-left: 1px solid #303a4d; }
        QSpinBox::down-button, QDoubleSpinBox::down-button { subcontrol-origin: border; subcontrol-position: bottom right; width: 20px; border-left: 1px solid #303a4d; }
        QSpinBox::up-arrow, QDoubleSpinBox::up-arrow { image: url(:/controls/up.xpm); width: 9px; height: 5px; }
        QSpinBox::down-arrow, QDoubleSpinBox::down-arrow { image: url(:/controls/down.xpm); width: 9px; height: 5px; }
        QPushButton { color: #dbe3f3; background: #252d3e; border: 1px solid #404c64; border-radius: 6px; padding: 8px 12px; font-weight: 600; }
        QPushButton:hover { background: #303a50; border-color: #8b84ce; }
        QPushButton:pressed { background: #1c2230; }
        QPushButton:focus { border-color: #b6adff; }
        QPushButton:checked { background: #39325a; color: #e5dfff; border-color: #a094ff; }
        QPushButton[role="primary"], QPushButton#cvSettingsStart, QPushButton#swingStartVision { background: #8778ee; color: #ffffff; border-color: #aa9eff; }
        QPushButton[role="primary"]:hover, QPushButton#cvSettingsStart:hover, QPushButton#swingStartVision:hover { background: #9a8aff; }
        QPushButton#cvSettingsStop { background: #35252e; border-color: #664451; color: #f0bac7; }
        QPushButton:disabled, QPushButton[role="primary"]:disabled, QPushButton#cvSettingsStart:disabled, QPushButton#swingStartVision:disabled, QPushButton#cvSettingsStop:disabled { background: #202634; border-color: #30394b; color: #798499; }
        QCheckBox { spacing: 9px; padding: 5px 0; }
        QCheckBox:disabled { color: #7d899f; }
        QCheckBox::indicator { width: 16px; height: 16px; border: 1px solid #596580; border-radius: 4px; background: #141b29; }
        QCheckBox::indicator:hover { border-color: #ab9eff; }
        QCheckBox::indicator:checked { background: #8272e5; border-color: #ad9fff; image: url(:/controls/check.xpm); }
        QCheckBox::indicator:disabled { background: #202737; border-color: #3b4559; }
        QCheckBox[role="output"] { background: #222a3b; border: 1px solid #43516b; border-radius: 7px; padding: 12px; font-weight: 600; }
        QCheckBox[role="output"]:checked { background: #203931; border-color: #538d76; color: #d2f4e5; }
        QCheckBox[role="output"]:disabled { background: #1d2330; border-color: #30394b; color: #8793a9; }
        QSlider::groove:horizontal { height: 5px; background: #354056; border-radius: 2px; }
        QSlider::sub-page:horizontal { background: #9484f3; border-radius: 2px; }
        QSlider::handle:horizontal { width: 16px; margin: -6px 0; background: #d7cdff; border: 1px solid #ada0ff; border-radius: 8px; }
        QSlider::handle:horizontal:hover, QSlider::handle:horizontal:focus { background: #ffffff; border-color: #c2b5ff; }
        QSlider::sub-page:horizontal:disabled { background: #485166; }
        QSlider::handle:horizontal:disabled { background: #697389; border-color: #697389; }
        QToolButton { color: #c0b5ff; background: #232b3c; border: 1px solid #3b4660; border-radius: 6px; padding: 8px 10px; font-weight: 600; }
        QToolButton:hover, QToolButton:checked { background: #343052; border-color: #8d80d3; }
        QTabWidget::pane { border: 1px solid #303a4d; border-radius: 9px; background: #171d29; top: -1px; }
        QTabBar::tab { background: transparent; color: #99a7bf; padding: 10px 18px; border-bottom: 2px solid transparent; margin-right: 4px; font-weight: 600; }
        QTabBar::tab:selected { color: #d9d0ff; border-bottom-color: #9c8bff; }
        QTabBar::tab:hover { color: #f1edff; background: #24263a; }
        QListWidget { background: #181e2b; color: #aebbd2; border: 1px solid #30394c; border-radius: 9px; padding: 6px; outline: none; }
        QListWidget::item { padding: 13px 10px; margin: 2px 0; border-radius: 6px; border-left: 3px solid transparent; font-weight: 600; }
        QListWidget::item:hover { background: #272d41; color: #e6e8f8; }
        QListWidget::item:selected { background: #373051; color: #ece6ff; border-left-color: #b1a2ff; }
        QScrollArea, QStackedWidget { background: transparent; border: none; }
        QScrollArea > QWidget > QWidget { background: #171d29; }
        QWidget#swingPage { background: #1a2130; border: 1px solid #30394c; border-radius: 9px; }
        QScrollBar:vertical { background: #171d29; width: 8px; margin: 2px 0; }
        QScrollBar::handle:vertical { background: #4c5872; min-height: 30px; border-radius: 4px; }
        QScrollBar::handle:vertical:hover { background: #7f77ac; }
        QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }
        QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; }
        QPlainTextEdit { font-family: 'Consolas'; font-size: 12px; }
        QToolTip { background: #293247; color: #eef1fb; border: 1px solid #667193; padding: 7px; }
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
