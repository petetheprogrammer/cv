#pragma once
#include "latency.h"
#include <QString>
#include <functional>
#include <mutex>
#include <thread>

namespace apollo::network {
struct ProbeResult {ProbeState state{ProbeState::Error};double rttMs{};QString detail;};
struct LatencySnapshot {QString target,detail;bool running{},stopping{};std::vector<Sample> samples;};
// Isolated from capture, inference and Titan I/O. One bounded ICMP request/sec.
class LatencyMonitor final {
public:
    using Probe=std::function<ProbeResult(const QString&)>;
    explicit LatencyMonitor(Probe probe={});
    ~LatencyMonitor();
    bool start(const QString& address);
    void stop();
    LatencySnapshot snapshot() const;
    static QString validateTarget(const QString& address);
    static std::uint64_t nowMs();
    static ProbeResult probeIpv4(const QString& address);
private:
    Probe probe_;
    mutable std::mutex mutex_;
    LatencySnapshot state_;
    std::jthread thread_;
};
}
