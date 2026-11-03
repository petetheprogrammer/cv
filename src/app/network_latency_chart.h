#pragma once
#include "network/latency.h"
#include <QWidget>

namespace apollo::app {
struct LatencyTracePoint {double secondsAgo{},rttMs{};};
using LatencyTrace=std::vector<std::vector<LatencyTracePoint>>;
// Missing replies, invalid values and scheduling gaps remain gaps on the plot.
inline LatencyTrace latencyTrace(const std::vector<network::Sample>& samples,std::uint64_t now) {
    LatencyTrace lines;bool connected=false;std::uint64_t previous{};
    for(const auto& s:samples) {
        if(s.atMs>now||now-s.atMs>60'000||s.state!=network::ProbeState::Reply||
           !std::isfinite(s.rttMs)||s.rttMs<0||s.rttMs>750){connected=false;continue;}
        if(!connected||s.atMs<=previous||s.atMs-previous>2500)lines.emplace_back();
        lines.back().push_back({double(now-s.atMs)/1000.,s.rttMs});
        connected=true;previous=s.atMs;
    }
    return lines;
}
class NetworkLatencyChart final:public QWidget {
public:
    explicit NetworkLatencyChart(QWidget* parent=nullptr);
    void setSamples(const std::vector<network::Sample>& samples,std::uint64_t now,bool active);
protected:
    void paintEvent(QPaintEvent*)override;
private:
    LatencyTrace lines_;
    bool active_{};
};
}
