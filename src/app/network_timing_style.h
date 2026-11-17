#pragma once
#include <QString>
namespace apollo::app {
inline QString networkTimingStyle(){return QStringLiteral(R"(
    QWidget#networkTimingPanel { background: #191e24; color: #edf1f4; font-family: 'Segoe UI'; font-size: 12px; }
    QWidget#networkTimingPanel QLabel { background: transparent; border: none; padding: 0; color: #edf1f4; }
    QWidget#networkTimingPanel QLabel[role="netxTitle"] { font-size: 24px; font-weight: 700; color: #edf1f4; }
    QWidget#networkTimingPanel QLabel[role="netxMuted"] { color: #b2bec9; font-size: 11px; }
    QWidget#networkTimingPanel QLabel[role="netxSection"] { color: #b2bec9; font-weight: 600; }
    QWidget#networkTimingPanel QLabel[role="netxValue"] { font-size: 22px; font-weight: 600; color: #edf1f4; }
    QWidget#networkTimingPanel QLabel#netxBadge { background: #223b4c; border: 1px solid #3a454f; border-radius: 9px; padding: 4px 9px; color: #b2bec9; font-size: 10px; font-weight: 700; }
    QWidget#networkTimingPanel QLabel#netxBadge[tone="good"] { background: #203831; border-color: #467e66; color: #9bd8bb; }
    QWidget#networkTimingPanel QLabel#netxBadge[tone="waiting"] { background: #412b28; border-color: #955b4b; color: #ffb299; }
    QWidget#networkTimingPanel QFrame[role="netxCard"] { background: #20262d; border: 1px solid #3a454f; border-radius: 9px; }
    QWidget#networkTimingPanel QPushButton { background: #20262d; color: #edf1f4; border: 1px solid #3a454f; border-radius: 6px; padding: 7px 12px; font-weight: 600; }
    QWidget#networkTimingPanel QPushButton:hover { background: #223b4c; border-color: #81c9f3; }
    QWidget#networkTimingPanel QPushButton:focus { border-color: #81c9f3; }
    QWidget#networkTimingPanel QPushButton:pressed { background: #223b4c; }
    QWidget#networkTimingPanel QPushButton[role="netxPrimary"] { background: #80c8f2; border-color: #81c9f3; color: #122a37; }
    QWidget#networkTimingPanel QPushButton[role="netxPrimary"]:hover { background: #a1d8f9; }
    QWidget#networkTimingPanel QPushButton#netxStop:enabled { color: #ffb299; background: #412b28; border-color: #955b4b; }
    QWidget#networkTimingPanel QPushButton:disabled { background: #252b32; border-color: #3a454f; color: #8b98a4; }
    QWidget#networkTimingPanel QTabWidget::pane { border: none; background: transparent; }
    QWidget#networkTimingPanel QTabBar::tab { background: #191e24; color: #b2bec9; border: 1px solid #3a454f; border-radius: 6px; margin: 0 5px 10px 0; padding: 8px 15px; font-weight: 600; }
    QWidget#networkTimingPanel QTabBar::tab:selected { background: #80c8f2; border-color: #81c9f3; color: #122a37; }
    QWidget#networkTimingPanel QTabBar::tab:hover:!selected { background: #223b4c; color: #edf1f4; }
    QWidget#networkTimingPanel QLineEdit, QWidget#networkTimingPanel QComboBox { background: #161c22; color: #edf1f4; border: 1px solid #3a454f; border-radius: 6px; padding: 7px; min-width: 0; selection-background-color: #31566e; selection-color: #edf1f4; }
    QWidget#networkTimingPanel QLineEdit:focus, QWidget#networkTimingPanel QComboBox:focus { border-color: #81c9f3; }
    QWidget#networkTimingPanel QLineEdit:disabled, QWidget#networkTimingPanel QComboBox:disabled { color: #8b98a4; border-color: #3a454f; }
    QWidget#networkTimingPanel QComboBox::drop-down { width: 22px; border: none; }
    QWidget#networkTimingPanel QComboBox::down-arrow { image: url(:/controls/down.xpm); width: 9px; height: 5px; }
    QWidget#networkTimingPanel QComboBox QAbstractItemView { background: #161c22; color: #edf1f4; border: 1px solid #3a454f; selection-background-color: #31566e; selection-color: #edf1f4; }
    QWidget#networkTimingPanel QCheckBox { color: #edf1f4; spacing: 9px; padding: 5px 0; font-weight: 600; }
    QWidget#networkTimingPanel QCheckBox:disabled { color: #8b98a4; }
    QWidget#networkTimingPanel QCheckBox::indicator { width: 17px; height: 17px; background: #161c22; border: 1px solid #81c9f3; border-radius: 4px; }
    QWidget#networkTimingPanel QCheckBox::indicator:checked { background: #27658a; border-color: #81c9f3; image: url(:/controls/check.xpm); }
    QWidget#networkTimingPanel QCheckBox::indicator:disabled { background: #252b32; border-color: #3a454f; }
    QWidget#networkTimingPanel QTableWidget { background: #20262d; alternate-background-color: #191e24; color: #edf1f4; border: 1px solid #3a454f; border-radius: 6px; gridline-color: #3a454f; selection-background-color: #31566e; selection-color: #edf1f4; }
    QWidget#networkTimingPanel QHeaderView::section { background: #223b4c; color: #b2bec9; border: none; padding: 6px; font-weight: 600; }
    QWidget#networkTimingPanel QScrollArea, QWidget#networkTimingPanel QStackedWidget, QWidget#networkTimingPanel QTabWidget > QWidget { background: transparent; border: none; }
    QWidget#networkTimingPanel QScrollArea > QWidget > QWidget { background: #191e24; }
    QWidget#networkTimingPanel QScrollBar:vertical { background: transparent; width: 7px; margin: 2px 0; }
    QWidget#networkTimingPanel QScrollBar::handle:vertical { background: #647584; min-height: 28px; border-radius: 3px; }
    QWidget#networkTimingPanel QScrollBar::handle:vertical:hover { background: #647584; }
    QWidget#networkTimingPanel QScrollBar::add-line:vertical, QWidget#networkTimingPanel QScrollBar::sub-line:vertical { height: 0; }
    QWidget#networkTimingPanel QScrollBar::add-page:vertical, QWidget#networkTimingPanel QScrollBar::sub-page:vertical { background: transparent; }
)");}
}
