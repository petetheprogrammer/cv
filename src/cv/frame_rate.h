#pragma once
#include <QtGlobal>
#include <deque>

namespace apollo::cv {
// Recent delivered results, never the requested capture rate. Bounded history
// also limits work for a malformed or unexpectedly fast producer.
class FrameRate {
public:
    void reset() { times_.clear(); }
    void observe(quint64 ns) {
        if (!times_.empty() && (ns <= times_.back() || ns - times_.back() >= windowNs)) reset();
        times_.push_back(ns);
        while (times_.size() > 256 || (times_.size() > 1 && ns - times_.front() > windowNs)) times_.pop_front();
    }
    double value() const {
        if (times_.size() < 2 || times_.back() - times_.front() < 250'000'000ULL) return 0;
        return (times_.size()-1)*1e9 / (times_.back()-times_.front());
    }
private:
    static constexpr quint64 windowNs = 1'000'000'000ULL;
    std::deque<quint64> times_;
};
}
