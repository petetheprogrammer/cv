#pragma once
#include <QString>
namespace apollo::app {
inline QString networkTimingStyle(){return QStringLiteral(R"(
    QWidget#networkTimingPanel { background: #19232d; color: #e5eef6; font-family: 'Segoe UI'; font-size: 12px; }
    QWidget#networkTimingPanel QLabel { background: transparent; border: none; padding: 0; color: #dce8f2; }
    QWidget#networkTimingPanel QLabel[role="netxTitle"] { font-size: 24px; font-weight: 700; color: #f1f8fc; }
    QWidget#networkTimingPanel QLabel[role="netxMuted"] { color: #96aabd; font-size: 11px; }
    QWidget#networkTimingPanel QLabel[role="netxSection"] { color: #b7ceDE; font-weight: 600; }
    QWidget#networkTimingPanel QLabel[role="netxValue"] { font-size: 22px; font-weight: 600; color: #ecfaf7; }
    QWidget#networkTimingPanel QLabel#netxBadge { background: #293641; border: 1px solid #3a4c5b; border-radius: 9px; padding: 4px 9px; color: #b2c4d3; font-size: 10px; font-weight: 700; }
    QWidget#networkTimingPanel QLabel#netxBadge[tone="good"] { background: #173d36; border-color: #2a695c; color: #80eed5; }
    QWidget#networkTimingPanel QLabel#netxBadge[tone="waiting"] { background: #3b3525; border-color: #6b5b36; color: #edcf8d; }
    QWidget#networkTimingPanel QFrame[role="netxCard"] { background: #202d39; border: 1px solid #344657; border-radius: 9px; }
    QWidget#networkTimingPanel QPushButton { background: #293a48; color: #dbe9f3; border: 1px solid #40576b; border-radius: 6px; padding: 7px 12px; font-weight: 600; }
    QWidget#networkTimingPanel QPushButton:hover { background: #344b5a; border-color: #67b7af; }
    QWidget#networkTimingPanel QPushButton:focus { border-color: #79efdb; }
    QWidget#networkTimingPanel QPushButton:pressed { background: #1c303c; }
    QWidget#networkTimingPanel QPushButton[role="netxPrimary"] { background: #56ddc6; border-color: #74f1db; color: #102c29; }
    QWidget#networkTimingPanel QPushButton[role="netxPrimary"]:hover { background: #80efdb; }
    QWidget#networkTimingPanel QPushButton:disabled { background: #24313e; border-color: #314354; color: #758a9b; }
    QWidget#networkTimingPanel QTabWidget::pane { border: none; background: transparent; }
    QWidget#networkTimingPanel QTabBar::tab { background: #22313f; color: #a0b5c7; border: 1px solid #354a5d; border-radius: 6px; margin: 0 5px 10px 0; padding: 8px 15px; font-weight: 600; }
    QWidget#networkTimingPanel QTabBar::tab:selected { background: #56ddc6; border-color: #74f1db; color: #102c29; }
    QWidget#networkTimingPanel QTabBar::tab:hover:!selected { background: #304859; color: #ecf6fc; }
    QWidget#networkTimingPanel QLineEdit, QWidget#networkTimingPanel QComboBox { background: #14212d; color: #e4f0f8; border: 1px solid #40566a; border-radius: 6px; padding: 7px; min-width: 0; selection-background-color: #2d7368; }
    QWidget#networkTimingPanel QLineEdit:focus, QWidget#networkTimingPanel QComboBox:focus { border-color: #65e2cc; }
    QWidget#networkTimingPanel QLineEdit:disabled, QWidget#networkTimingPanel QComboBox:disabled { color: #8196a8; border-color: #314251; }
    QWidget#networkTimingPanel QComboBox::drop-down { width: 22px; border: none; }
    QWidget#networkTimingPanel QComboBox::down-arrow { image: url(:/controls/down.xpm); width: 9px; height: 5px; }
    QWidget#networkTimingPanel QComboBox QAbstractItemView { background: #243646; color: #e4f0f8; border: 1px solid #40566a; selection-background-color: #2d7368; }
    QWidget#networkTimingPanel QCheckBox { color: #e0f0f4; spacing: 9px; padding: 5px 0; font-weight: 600; }
    QWidget#networkTimingPanel QCheckBox:disabled { color: #8196a8; }
    QWidget#networkTimingPanel QCheckBox::indicator { width: 17px; height: 17px; background: #14212d; border: 1px solid #527083; border-radius: 4px; }
    QWidget#networkTimingPanel QCheckBox::indicator:checked { background: #56ddc6; border-color: #74f1db; image: url(:/controls/check.xpm); }
    QWidget#networkTimingPanel QCheckBox::indicator:disabled { background: #283744; border-color: #3a4c5d; }
    QWidget#networkTimingPanel QTableWidget { background: #14212d; alternate-background-color: #1b2b38; color: #dceaf4; border: 1px solid #344c60; border-radius: 6px; gridline-color: #283e50; selection-background-color: #294f50; }
    QWidget#networkTimingPanel QHeaderView::section { background: #243747; color: #a8c0d2; border: none; padding: 6px; font-weight: 600; }
    QWidget#networkTimingPanel QScrollArea, QWidget#networkTimingPanel QStackedWidget, QWidget#networkTimingPanel QTabWidget > QWidget { background: transparent; border: none; }
    QWidget#networkTimingPanel QScrollArea > QWidget > QWidget { background: #19232d; }
    QWidget#networkTimingPanel QScrollBar:vertical { background: transparent; width: 7px; margin: 2px 0; }
    QWidget#networkTimingPanel QScrollBar::handle:vertical { background: #456171; min-height: 28px; border-radius: 3px; }
    QWidget#networkTimingPanel QScrollBar::handle:vertical:hover { background: #63b4a8; }
    QWidget#networkTimingPanel QScrollBar::add-line:vertical, QWidget#networkTimingPanel QScrollBar::sub-line:vertical { height: 0; }
    QWidget#networkTimingPanel QScrollBar::add-page:vertical, QWidget#networkTimingPanel QScrollBar::sub-page:vertical { background: transparent; }
)");}
}
