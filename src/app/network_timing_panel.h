#pragma once
#include "network/latency_monitor.h"
#include <QWidget>
#include <QSettings>
#include <QTimer>
#include <QJsonArray>
#include <optional>
class QLabel;class QLineEdit;class QPushButton;class QTableWidget;
namespace apollo::app {
struct MeterTimingContext {QString profile;int timingMs{};};
class NetworkTimingPanel final:public QWidget {
public:
    explicit NetworkTimingPanel(const QString& directory,QWidget* parent=nullptr);
    void stop(){monitor_.stop();}
    std::function<std::optional<MeterTimingContext>()> meterContext;
private:
    void refresh();
    void recordTiming();
    void savePoints();
    void exportSamples();
    QString profileKey(const MeterTimingContext& context)const;
    QSettings settings_;
    network::LatencyMonitor monitor_;
    QTimer refreshTimer_;
    QLineEdit *target_{},*profile_{};
    QPushButton *start_{},*stop_{},*record_{},*clear_{},*export_{};
    QLabel *status_{},*rtt_{},*variation_{},*unanswered_{},*quality_{},*timing_{},*suggestion_{};
    QTableWidget* pointsTable_{};
    QJsonArray points_;
    QString tableKey_;
};
}
