#pragma once
#include <QDockWidget>
#include <functional>

class QAction;

namespace apollo::app {
class WorkspaceDock final : public QDockWidget {
public:
    WorkspaceDock(const QString& title, const QString& name, QWidget* parent = nullptr);
    std::function<bool()> canClose;
    std::function<void()> onClosed;
    QAction* panelAction() const { return panelAction_; }
protected:
    void closeEvent(QCloseEvent* event) override;
private:
    void syncAction();
    QAction* panelAction_{};
};
}
