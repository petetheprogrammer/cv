#include "workspace_dock.h"
#include <QAction>
#include <QCloseEvent>
#include <QSignalBlocker>

namespace apollo::app {
WorkspaceDock::WorkspaceDock(const QString& title, const QString& name, QWidget* parent)
    : QDockWidget(title, parent) {
    setObjectName(name);
    setAllowedAreas(Qt::AllDockWidgetAreas);
    setFeatures(DockWidgetMovable | DockWidgetClosable);
    panelAction_ = new QAction(title, this);
    panelAction_->setObjectName(name + "Action");
    panelAction_->setCheckable(true);
    connect(panelAction_, &QAction::triggered, this, [this](bool checked) {
        if (checked) { show(); raise(); }
        else close(); // A menu dismissal must use the same guard as the title X.
        syncAction();
    });
    connect(this, &QDockWidget::visibilityChanged, this, [this] { syncAction(); });
    syncAction();
}
void WorkspaceDock::syncAction() {
    const QSignalBlocker blocker(panelAction_);
    // A tab behind another tab is still open; visibilityChanged(false) also
    // occurs on tab changes and must not mean Stop or a closed menu checkbox.
    panelAction_->setChecked(!isHidden());
}
void WorkspaceDock::closeEvent(QCloseEvent* event) {
    if (canClose && !canClose()) { event->ignore(); syncAction(); return; }
    const bool wasOpen = !isHidden();
    QDockWidget::closeEvent(event);
    if (event->isAccepted() && wasOpen && onClosed) onClosed();
    syncAction();
}
}
