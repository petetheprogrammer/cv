#pragma once
#include <QString>
namespace apollo::app {
inline QString networkTimingStyle(){return QStringLiteral(R"(
    QWidget#networkTimingPanel { background: #f4f8fb; color: #19384d; font-family: 'Segoe UI'; font-size: 12px; }
    QWidget#networkTimingPanel QLabel { background: transparent; border: none; padding: 0; color: #19384d; }
    QWidget#networkTimingPanel QLabel[role="netxTitle"] { font-size: 24px; font-weight: 700; color: #19384d; }
    QWidget#networkTimingPanel QLabel[role="netxMuted"] { color: #486476; font-size: 11px; }
    QWidget#networkTimingPanel QLabel[role="netxSection"] { color: #486476; font-weight: 600; }
    QWidget#networkTimingPanel QLabel[role="netxValue"] { font-size: 22px; font-weight: 600; color: #19384d; }
    QWidget#networkTimingPanel QLabel#netxBadge { background: #e0f2fb; border: 1px solid #bdd1de; border-radius: 9px; padding: 4px 9px; color: #486476; font-size: 10px; font-weight: 700; }
    QWidget#networkTimingPanel QLabel#netxBadge[tone="good"] { background: #dcf3eb; border-color: #337764; color: #175c50; }
    QWidget#networkTimingPanel QLabel#netxBadge[tone="waiting"] { background: #ffede5; border-color: #d78265; color: #a33e24; }
    QWidget#networkTimingPanel QFrame[role="netxCard"] { background: #ffffff; border: 1px solid #bdd1de; border-radius: 9px; }
    QWidget#networkTimingPanel QPushButton { background: #ffffff; color: #19384d; border: 1px solid #bdd1de; border-radius: 6px; padding: 7px 12px; font-weight: 600; }
    QWidget#networkTimingPanel QPushButton:hover { background: #e0f2fb; border-color: #16658a; }
    QWidget#networkTimingPanel QPushButton:focus { border-color: #16658a; }
    QWidget#networkTimingPanel QPushButton:pressed { background: #e0f2fb; }
    QWidget#networkTimingPanel QPushButton[role="netxPrimary"] { background: #80cef4; border-color: #16658a; color: #19384d; }
    QWidget#networkTimingPanel QPushButton[role="netxPrimary"]:hover { background: #9edcfa; }
    QWidget#networkTimingPanel QPushButton#netxStop:enabled { color: #a33e24; background: #ffede5; border-color: #d78265; }
    QWidget#networkTimingPanel QPushButton:disabled { background: #e5edf2; border-color: #bdd1de; color: #486476; }
    QWidget#networkTimingPanel QTabWidget::pane { border: none; background: transparent; }
    QWidget#networkTimingPanel QTabBar::tab { background: #f4f8fb; color: #486476; border: 1px solid #bdd1de; border-radius: 6px; margin: 0 5px 10px 0; padding: 8px 15px; font-weight: 600; }
    QWidget#networkTimingPanel QTabBar::tab:selected { background: #80cef4; border-color: #16658a; color: #19384d; }
    QWidget#networkTimingPanel QTabBar::tab:hover:!selected { background: #e0f2fb; color: #19384d; }
    QWidget#networkTimingPanel QLineEdit, QWidget#networkTimingPanel QComboBox { background: #ffffff; color: #19384d; border: 1px solid #bdd1de; border-radius: 6px; padding: 7px; min-width: 0; selection-background-color: #c9e9fa; selection-color: #19384d; }
    QWidget#networkTimingPanel QLineEdit:focus, QWidget#networkTimingPanel QComboBox:focus { border-color: #16658a; }
    QWidget#networkTimingPanel QLineEdit:disabled, QWidget#networkTimingPanel QComboBox:disabled { color: #486476; border-color: #bdd1de; }
    QWidget#networkTimingPanel QComboBox::drop-down { width: 22px; border: none; }
    QWidget#networkTimingPanel QComboBox::down-arrow { image: url(:/controls/down.xpm); width: 9px; height: 5px; }
    QWidget#networkTimingPanel QComboBox QAbstractItemView { background: #ffffff; color: #19384d; border: 1px solid #bdd1de; selection-background-color: #c9e9fa; selection-color: #19384d; }
    QWidget#networkTimingPanel QCheckBox { color: #19384d; spacing: 9px; padding: 5px 0; font-weight: 600; }
    QWidget#networkTimingPanel QCheckBox:disabled { color: #486476; }
    QWidget#networkTimingPanel QCheckBox::indicator { width: 17px; height: 17px; background: #ffffff; border: 1px solid #16658a; border-radius: 4px; }
    QWidget#networkTimingPanel QCheckBox::indicator:checked { background: #16658a; border-color: #16658a; image: url(:/controls/check.xpm); }
    QWidget#networkTimingPanel QCheckBox::indicator:disabled { background: #e5edf2; border-color: #bdd1de; }
    QWidget#networkTimingPanel QTableWidget { background: #ffffff; alternate-background-color: #f4f8fb; color: #19384d; border: 1px solid #bdd1de; border-radius: 6px; gridline-color: #bdd1de; selection-background-color: #c9e9fa; selection-color: #19384d; }
    QWidget#networkTimingPanel QHeaderView::section { background: #e0f2fb; color: #486476; border: none; padding: 6px; font-weight: 600; }
    QWidget#networkTimingPanel QScrollArea, QWidget#networkTimingPanel QStackedWidget, QWidget#networkTimingPanel QTabWidget > QWidget { background: transparent; border: none; }
    QWidget#networkTimingPanel QScrollArea > QWidget > QWidget { background: #f4f8fb; }
    QWidget#networkTimingPanel QScrollBar:vertical { background: transparent; width: 7px; margin: 2px 0; }
    QWidget#networkTimingPanel QScrollBar::handle:vertical { background: #16658a; min-height: 28px; border-radius: 3px; }
    QWidget#networkTimingPanel QScrollBar::handle:vertical:hover { background: #16658a; }
    QWidget#networkTimingPanel QScrollBar::add-line:vertical, QWidget#networkTimingPanel QScrollBar::sub-line:vertical { height: 0; }
    QWidget#networkTimingPanel QScrollBar::add-page:vertical, QWidget#networkTimingPanel QScrollBar::sub-page:vertical { background: transparent; }
)");}
}
