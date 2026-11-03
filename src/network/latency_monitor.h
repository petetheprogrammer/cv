#pragma once
#include "latency.h"
#include "traffic.h"
#include <QString>
#include <functional>
#include <mutex>
#include <thread>

namespace apollo::network {
struct ProbeResult {ProbeState state{ProbeState::Error};double rttMs{};QString detail;};
struct TrafficReading {std::optional<TrafficCounters> counters;QString adapter,detail;};
struct TrafficSample {std::uint64_t atMs{},interfaceId{};std::optional<TrafficRates> rates;};
struct LatencySnapshot {
    QString target,detail;bool running{},stopping{};std::vector<Sample> samples;
    QString adapter,trafficDetail;std::vector<TrafficSample> traffic;
};
// Isolated from capture, inference and Titan I/O. One bounded ICMP request/sec.
class LatencyMonitor final {
public:
    using Probe=std::function<ProbeResult(const QString&)>;
    using TrafficProbe=std::function<TrafficReading(const QString&,std::uint32_t)>;
    explicit LatencyMonitor(Probe probe={},TrafficProbe traffic={});
    ~LatencyMonitor();
    bool start(const QString& address,std::uint32_t trafficInterface=0);
    void stop();
    LatencySnapshot snapshot() const;
    static QString validateTarget(const QString& address);
    static std::uint64_t nowMs();
    static ProbeResult probeIpv4(const QString& address);
    static TrafficReading readTrafficIpv4(const QString& address,std::uint32_t interfaceIndex=0);
private:
    Probe probe_;
    TrafficProbe traffic_;
    mutable std::mutex mutex_;
    LatencySnapshot state_;
    std::jthread thread_;
};
}
