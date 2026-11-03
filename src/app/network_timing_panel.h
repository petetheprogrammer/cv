#pragma once
#include "network/latency_monitor.h"
#include <QWidget>
#include <QSettings>
#include <QTimer>
#include <QJsonArray>
#include <optional>
class QLabel;class QLineEdit;class QPushButton;class QTableWidget;class QCheckBox;class QComboBox;
namespace apollo::app {
class NetworkLatencyChart;
struct MeterTimingContext {
    QString profile;int timingMs{};bool liveReady{};
    std::optional<double> processingMs,frameAgeMs;
};
class NetworkTimingPanel final:public QWidget {
public:
    explicit NetworkTimingPanel(const QString& directory,QWidget* parent=nullptr,
        network::LatencyMonitor::Probe probe={},network::LatencyMonitor::TrafficProbe traffic={});
    void stop();
    bool monitoring() const{return monitor_.snapshot().running;}
    bool timingFollowing() const{return follower_.enabled();}
    std::function<std::optional<MeterTimingContext>()> meterContext;
    // Updates the existing timing setting, never output access.
    std::function<bool(int)> applyMeterTiming;
private:
    void refresh();
    void recordTiming();
    void savePoints();
    void exportSamples();
    void applySuggestion();
    void disableFollowing();
    void refreshAdapters();
    QString profileKey(const MeterTimingContext& context)const;
    QSettings settings_;
    network::LatencyMonitor monitor_;
    QTimer refreshTimer_;
    QLineEdit *target_{},*profile_{};
    QPushButton *start_{},*stop_{},*record_{},*clear_{},*export_{};
    QLabel *status_{},*rtt_{},*variation_{},*unanswered_{},*quality_{},*timing_{},*suggestion_{};
    QTableWidget* pointsTable_{};
    QPushButton* apply_{};QCheckBox* follow_{};
    QLabel *adapter_{},*inbound_{},*outbound_{},*packets_{},*interfaceErrors_{},*trafficScope_{},*pipeline_{},*following_{};
    QLabel* badge_{};
    NetworkLatencyChart* chart_{};
    network::TimingFollower follower_;
    QComboBox* trafficAdapter_{};QPushButton* refreshAdapters_{};
    QJsonArray points_;
    QString tableKey_;
};
}
