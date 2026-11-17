#pragma once
#include <QString>
namespace apollo::app {
inline QString networkTimingStyle(){return QStringLiteral(R"(
    QWidget#networkTimingPanel { background: #f5f4f1; color: #20262f; font-family: 'Segoe UI'; font-size: 12px; }
    QWidget#networkTimingPanel QLabel { background: transparent; border: none; padding: 0; color: #20262f; }
    QWidget#networkTimingPanel QLabel[role="netxTitle"] { font-size: 24px; font-weight: 700; color: #20262f; }
    QWidget#networkTimingPanel QLabel[role="netxMuted"] { color: #535f6b; font-size: 11px; }
    QWidget#networkTimingPanel QLabel[role="netxSection"] { color: #535f6b; font-weight: 600; }
    QWidget#networkTimingPanel QLabel[role="netxValue"] { font-size: 22px; font-weight: 600; color: #20262f; }
    QWidget#networkTimingPanel QLabel#netxBadge { background: #e4f2fa; border: 1px solid #d9dde0; border-radius: 9px; padding: 4px 9px; color: #535f6b; font-size: 10px; font-weight: 700; }
    QWidget#networkTimingPanel QLabel#netxBadge[tone="good"] { background: #e4f1e9; border-color: #337764; color: #245b40; }
    QWidget#networkTimingPanel QLabel#netxBadge[tone="waiting"] { background: #fff1e9; border-color: #d79980; color: #963e29; }
    QWidget#networkTimingPanel QFrame[role="netxCard"] { background: #ffffff; border: 1px solid #d9dde0; border-radius: 9px; }
    QWidget#networkTimingPanel QPushButton { background: #ffffff; color: #20262f; border: 1px solid #d9dde0; border-radius: 6px; padding: 7px 12px; font-weight: 600; }
    QWidget#networkTimingPanel QPushButton:hover { background: #e4f2fa; border-color: #18638c; }
    QWidget#networkTimingPanel QPushButton:focus { border-color: #18638c; }
    QWidget#networkTimingPanel QPushButton:pressed { background: #e4f2fa; }
    QWidget#networkTimingPanel QPushButton[role="netxPrimary"] { background: #80c8f2; border-color: #18638c; color: #20262f; }
    QWidget#networkTimingPanel QPushButton[role="netxPrimary"]:hover { background: #a1d8f9; }
    QWidget#networkTimingPanel QPushButton#netxStop:enabled { color: #963e29; background: #fff1e9; border-color: #d79980; }
    QWidget#networkTimingPanel QPushButton:disabled { background: #e8e9e8; border-color: #d9dde0; color: #535f6b; }
    QWidget#networkTimingPanel QTabWidget::pane { border: none; background: transparent; }
    QWidget#networkTimingPanel QTabBar::tab { background: #f5f4f1; color: #535f6b; border: 1px solid #d9dde0; border-radius: 6px; margin: 0 5px 10px 0; padding: 8px 15px; font-weight: 600; }
    QWidget#networkTimingPanel QTabBar::tab:selected { background: #80c8f2; border-color: #18638c; color: #20262f; }
    QWidget#networkTimingPanel QTabBar::tab:hover:!selected { background: #e4f2fa; color: #20262f; }
    QWidget#networkTimingPanel QLineEdit, QWidget#networkTimingPanel QComboBox { background: #ffffff; color: #20262f; border: 1px solid #d9dde0; border-radius: 6px; padding: 7px; min-width: 0; selection-background-color: #d7ecf9; selection-color: #20262f; }
    QWidget#networkTimingPanel QLineEdit:focus, QWidget#networkTimingPanel QComboBox:focus { border-color: #18638c; }
    QWidget#networkTimingPanel QLineEdit:disabled, QWidget#networkTimingPanel QComboBox:disabled { color: #535f6b; border-color: #d9dde0; }
    QWidget#networkTimingPanel QComboBox::drop-down { width: 22px; border: none; }
    QWidget#networkTimingPanel QComboBox::down-arrow { image: url(:/controls/down.xpm); width: 9px; height: 5px; }
    QWidget#networkTimingPanel QComboBox QAbstractItemView { background: #ffffff; color: #20262f; border: 1px solid #d9dde0; selection-background-color: #d7ecf9; selection-color: #20262f; }
    QWidget#networkTimingPanel QCheckBox { color: #20262f; spacing: 9px; padding: 5px 0; font-weight: 600; }
    QWidget#networkTimingPanel QCheckBox:disabled { color: #535f6b; }
    QWidget#networkTimingPanel QCheckBox::indicator { width: 17px; height: 17px; background: #ffffff; border: 1px solid #18638c; border-radius: 4px; }
    QWidget#networkTimingPanel QCheckBox::indicator:checked { background: #18638c; border-color: #18638c; image: url(:/controls/check.xpm); }
    QWidget#networkTimingPanel QCheckBox::indicator:disabled { background: #e8e9e8; border-color: #d9dde0; }
    QWidget#networkTimingPanel QTableWidget { background: #ffffff; alternate-background-color: #f5f4f1; color: #20262f; border: 1px solid #d9dde0; border-radius: 6px; gridline-color: #d9dde0; selection-background-color: #d7ecf9; selection-color: #20262f; }
    QWidget#networkTimingPanel QHeaderView::section { background: #e4f2fa; color: #535f6b; border: none; padding: 6px; font-weight: 600; }
    QWidget#networkTimingPanel QScrollArea, QWidget#networkTimingPanel QStackedWidget, QWidget#networkTimingPanel QTabWidget > QWidget { background: transparent; border: none; }
    QWidget#networkTimingPanel QScrollArea > QWidget > QWidget { background: #f5f4f1; }
    QWidget#networkTimingPanel QScrollBar:vertical { background: transparent; width: 7px; margin: 2px 0; }
    QWidget#networkTimingPanel QScrollBar::handle:vertical { background: #18638c; min-height: 28px; border-radius: 3px; }
    QWidget#networkTimingPanel QScrollBar::handle:vertical:hover { background: #18638c; }
    QWidget#networkTimingPanel QScrollBar::add-line:vertical, QWidget#networkTimingPanel QScrollBar::sub-line:vertical { height: 0; }
    QWidget#networkTimingPanel QScrollBar::add-page:vertical, QWidget#networkTimingPanel QScrollBar::sub-page:vertical { background: transparent; }
)");}
}
