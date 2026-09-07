#pragma once
#include "core/runtime.h"
#include "devices/device_discovery.h"
#include <QMainWindow>
#include <QElapsedTimer>
#include <QFile>
#include <QSettings>
#include <QTableWidget>
#include <QLabel>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <future>

namespace apollo::app {
class MainWindow : public QMainWindow {
public:
    explicit MainWindow(QString settingsDirectory = {});
    ~MainWindow() override;
    void startSimulation();
    void stopOutput();
    void disconnectSimulation();
    void saveLayout();
    void restoreLayout();
    core::Metrics metrics() const { return runtime_.metrics(); }
    const core::Snapshot& lastSnapshot() const { return snapshot_; }
    int acceptedPlugins() const { return acceptedPlugins_; }
    int deviceCount() const { return deviceTable_->rowCount(); }
    bool devicesReady() const { return devicesReady_; }
    bool layoutRestored() const { return layoutRestored_; }
    void refreshState();
protected:
    void closeEvent(QCloseEvent* event) override;
private:
    QDockWidget* dock(const QString& name,const QString& id,QWidget* content,Qt::DockWidgetArea area);
    void discoverPlugins();
    void refreshDevices();
    void consumeDevices();
    void log(const QString& event,const QString& message);
    core::Runtime runtime_;
    core::Snapshot snapshot_{};
    std::unique_ptr<QSettings> settings_;
    QTableWidget *pluginTable_{}, *deviceTable_{};
    QPlainTextEdit* logPanel_{};
    QLabel *status_{}, *performance_{}, *buttons_{}, *sequence_{}, *activity_{};
    std::array<QProgressBar*,6> axes_{};
    std::future<std::vector<devices::DeviceInfo>> deviceFuture_;
    QElapsedTimer elapsed_;
    QFile logFile_;
    std::uint64_t previousFrames_{};
    qint64 previousMs_{};
    bool devicesReady_{}, layoutRestored_{};
    int acceptedPlugins_{};
};
}
