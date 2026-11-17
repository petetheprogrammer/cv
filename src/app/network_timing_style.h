#pragma once
#include <QString>
namespace apollo::app {
inline QString networkTimingStyle(){return QStringLiteral(R"(
    QWidget#networkTimingPanel { background: #d3d6d4; color: #20262f; font-family: 'Segoe UI'; font-size: 12px; }
    QWidget#networkTimingPanel QLabel { background: transparent; border: none; padding: 0; color: #20262f; }
    QWidget#networkTimingPanel QLabel[role="netxTitle"] { font-size: 24px; font-weight: 700; color: #20262f; }
    QWidget#networkTimingPanel QLabel[role="netxMuted"] { color: #495663; font-size: 11px; }
    QWidget#networkTimingPanel QLabel[role="netxSection"] { color: #495663; font-weight: 600; }
    QWidget#networkTimingPanel QLabel[role="netxValue"] { font-size: 22px; font-weight: 600; color: #20262f; }
    QWidget#networkTimingPanel QLabel#netxBadge { background: #d5e6ee; border: 1px solid #bbc3c2; border-radius: 9px; padding: 4px 9px; color: #495663; font-size: 10px; font-weight: 700; }
    QWidget#networkTimingPanel QLabel#netxBadge[tone="good"] { background: #e4f1e9; border-color: #337764; color: #245b40; }
    QWidget#networkTimingPanel QLabel#netxBadge[tone="waiting"] { background: #fff1e9; border-color: #d79980; color: #963e29; }
    QWidget#networkTimingPanel QFrame[role="netxCard"] { background: #dfe1dd; border: 1px solid #bbc3c2; border-radius: 9px; }
    QWidget#networkTimingPanel QPushButton { background: #dfe1dd; color: #20262f; border: 1px solid #bbc3c2; border-radius: 6px; padding: 7px 12px; font-weight: 600; }
    QWidget#networkTimingPanel QPushButton:hover { background: #d5e6ee; border-color: #18638c; }
    QWidget#networkTimingPanel QPushButton:focus { border-color: #18638c; }
    QWidget#networkTimingPanel QPushButton:pressed { background: #d5e6ee; }
    QWidget#networkTimingPanel QPushButton[role="netxPrimary"] { background: #80c8f2; border-color: #18638c; color: #20262f; }
    QWidget#networkTimingPanel QPushButton[role="netxPrimary"]:hover { background: #a1d8f9; }
    QWidget#networkTimingPanel QPushButton#netxStop:enabled { color: #963e29; background: #fff1e9; border-color: #d79980; }
    QWidget#networkTimingPanel QPushButton:disabled { background: #d5d8d6; border-color: #bbc3c2; color: #495663; }
    QWidget#networkTimingPanel QTabWidget::pane { border: none; background: transparent; }
    QWidget#networkTimingPanel QTabBar::tab { background: #d3d6d4; color: #495663; border: 1px solid #bbc3c2; border-radius: 6px; margin: 0 5px 10px 0; padding: 8px 15px; font-weight: 600; }
    QWidget#networkTimingPanel QTabBar::tab:selected { background: #80c8f2; border-color: #18638c; color: #20262f; }
    QWidget#networkTimingPanel QTabBar::tab:hover:!selected { background: #d5e6ee; color: #20262f; }
    QWidget#networkTimingPanel QLineEdit, QWidget#networkTimingPanel QComboBox { background: #e9ebe7; color: #20262f; border: 1px solid #bbc3c2; border-radius: 6px; padding: 7px; min-width: 0; selection-background-color: #c7e1f1; selection-color: #20262f; }
    QWidget#networkTimingPanel QLineEdit:focus, QWidget#networkTimingPanel QComboBox:focus { border-color: #18638c; }
    QWidget#networkTimingPanel QLineEdit:disabled, QWidget#networkTimingPanel QComboBox:disabled { color: #495663; border-color: #bbc3c2; }
    QWidget#networkTimingPanel QComboBox::drop-down { width: 22px; border: none; }
    QWidget#networkTimingPanel QComboBox::down-arrow { image: url(:/controls/down.xpm); width: 9px; height: 5px; }
    QWidget#networkTimingPanel QComboBox QAbstractItemView { background: #e9ebe7; color: #20262f; border: 1px solid #bbc3c2; selection-background-color: #c7e1f1; selection-color: #20262f; }
    QWidget#networkTimingPanel QCheckBox { color: #20262f; spacing: 9px; padding: 5px 0; font-weight: 600; }
    QWidget#networkTimingPanel QCheckBox:disabled { color: #495663; }
    QWidget#networkTimingPanel QCheckBox::indicator { width: 17px; height: 17px; background: #e9ebe7; border: 1px solid #18638c; border-radius: 4px; }
    QWidget#networkTimingPanel QCheckBox::indicator:checked { background: #18638c; border-color: #18638c; image: url(:/controls/check.xpm); }
    QWidget#networkTimingPanel QCheckBox::indicator:disabled { background: #d5d8d6; border-color: #bbc3c2; }
    QWidget#networkTimingPanel QTableWidget { background: #dfe1dd; alternate-background-color: #d3d6d4; color: #20262f; border: 1px solid #bbc3c2; border-radius: 6px; gridline-color: #bbc3c2; selection-background-color: #c7e1f1; selection-color: #20262f; }
    QWidget#networkTimingPanel QHeaderView::section { background: #d5e6ee; color: #495663; border: none; padding: 6px; font-weight: 600; }
    QWidget#networkTimingPanel QScrollArea, QWidget#networkTimingPanel QStackedWidget, QWidget#networkTimingPanel QTabWidget > QWidget { background: transparent; border: none; }
    QWidget#networkTimingPanel QScrollArea > QWidget > QWidget { background: #d3d6d4; }
    QWidget#networkTimingPanel QScrollBar:vertical { background: transparent; width: 7px; margin: 2px 0; }
    QWidget#networkTimingPanel QScrollBar::handle:vertical { background: #18638c; min-height: 28px; border-radius: 3px; }
    QWidget#networkTimingPanel QScrollBar::handle:vertical:hover { background: #18638c; }
    QWidget#networkTimingPanel QScrollBar::add-line:vertical, QWidget#networkTimingPanel QScrollBar::sub-line:vertical { height: 0; }
    QWidget#networkTimingPanel QScrollBar::add-page:vertical, QWidget#networkTimingPanel QScrollBar::sub-page:vertical { background: transparent; }
)");}
}
