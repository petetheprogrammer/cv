#pragma once
#include "core/controller_state.h"
#include <QFile>
#include <QMainWindow>
#include <QSettings>
#include <array>
#include <functional>
#include <memory>
#include <optional>

class QMenu;
class QLabel;
class QPlainTextEdit;
class QPushButton;
class QTableWidget;
class QTabWidget;

namespace apollo::app {
class ControllerPreview;
class WorkspaceDock;

class MainWindow : public QMainWindow {
public:
    explicit MainWindow(QString settingsDirectory = {});
    ~MainWindow() override;

    // Hardware service owns connection and polling. The desktop never starts
    // a simulated runtime and displays only reports supplied by that service.
    std::function<void()> onConnectRequested;
    std::function<void()> onConnectionSetupRequested;
    std::function<void(bool xbox, bool remote)> onConnectionSelectionRequested;
    std::function<void()> onDisconnectRequested;
    std::function<void()> onRefreshRequested;
    std::function<void()> onUpdatesRequested;
    std::function<void()> onComputerVisionRequested;
    std::function<void()> onTitanSlotsRequested;
    std::function<void(const QString&)> onPythonScriptSelected;
    std::function<bool()> canClose;
    void setSessionActive(bool active);
    void setRemotePlay(bool remote);
    void setConnectionSelection(bool xbox, bool remote);
    void setBridgeStatus(const QString& title, const QString& detail, bool connected, bool canConnect);
    void setDeviceIdentity(const QString& identity);
    void setControllerState(const core::ControllerState& state, const QString& source = {});
    void setControllerOutput(const core::ControllerState& state, const QString& source = {});
    void clearControllerState(const QString& reason = {});
    bool diagnosticsVisible() const;
    void setDiagnostics(const QString& detail);
    void appendEvent(const QString& event, const QString& message);

    void saveLayout();
    void restoreLayout();
    bool layoutRestored() const { return layoutRestored_; }
    void installPanels(QWidget* computerVision, QWidget* titanSlots,
                       QWidget* video = nullptr, QWidget* capture = nullptr, QWidget* datasetStudio = nullptr,
                       QWidget* networkTiming = nullptr, QWidget* resourceLibrary = nullptr);
    WorkspaceDock* panel(const QString& id) const;
    int acceptedPlugins() const { return acceptedPlugins_; }
    bool controllerDataAvailable() const { return controllerDataAvailable_; }
    bool bridgeConnected() const { return bridgeConnected_; }
    const core::ControllerState& displayedControllerState() const { return controllerState_; }

protected:
    void closeEvent(QCloseEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    QMenu* createPopupMenu() override;

private:
    void discoverPlugins();
    void showDetails(int tab = 0);
    void refreshInputDisplay();
    void resetLayout();
    void showPanel(const QString& id);
    void defaultDockLayout();
    void sizeDefaultPanels();
    void applyTransportVisibility();
    std::unique_ptr<QSettings> settings_;
    QFile logFile_;
    WorkspaceDock *monitorDock_{}, *cvDock_{}, *slotsDock_{}, *detailsDock_{};
    WorkspaceDock *filesDock_{}, *bridgeDock_{}, *videoDock_{}, *captureDock_{};
    WorkspaceDock* datasetDock_{};
    WorkspaceDock* networkDock_{};
    WorkspaceDock* resourcesDock_{};
    QMenu* panelsMenu_{};
    QByteArray defaultDockState_;
    bool defaultPanelSizingPending_{true};
    QTabWidget* detailsTabs_{};
    QTableWidget* pluginTable_{};
    QPlainTextEdit *diagnostics_{}, *logPanel_{};
    QLabel *connectionStatus_{}, *connectionDetail_{}, *deviceIdentity_{}, *inputStatus_{}, *buttons_{}, *footer_{};
    QLabel* outputButtons_{};
    QPushButton* connectButton_{};
    QPushButton *ps5Button_{}, *xboxButton_{}, *titanButton_{}, *remoteButton_{}, *setupConnection_{};
    QLabel *connectionHeading_{}, *connectionHelp_{};
    ControllerPreview* controllerPreview_{};
    std::array<QLabel*, 6> axes_{};
    core::ControllerState controllerState_{};
    QString inputSource_;
    std::optional<std::uint32_t> outputMask_;
    QString outputSource_;
    QString lastDiagnostics_;
    bool sessionActive_{}, canConnect_{}, bridgeConnected_{}, controllerDataAvailable_{}, layoutRestored_{};
    int acceptedPlugins_{};
    bool remotePlay_{};
    bool xboxConsole_{};
    bool titanSlotsVisible_{true};
};
}
