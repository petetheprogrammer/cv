#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>

namespace apollo::titan {
// APSW v3: bounded full swings plus independently leased Zone PCI axes.
// PCI flags: 0 absent, 1 Follow, 3 Snap (requires a scheduled action).
class SwingFeedbackRouter final {
public:
    using Payload=std::array<std::uint8_t,36>;
    enum class Rejection { None, Invalid, Expired, AwaitingNeutral };
    std::optional<Payload> prepare(std::span<const std::uint8_t> bytes,
        std::uint64_t capturedNs, std::uint64_t nowNs, std::uint32_t revision);
    std::optional<Payload> stop();
    std::optional<Payload> suspend();
    const std::string& error() const { return error_; }
    Rejection rejection() const { return rejection_; }
    bool retryable() const { return rejection_==Rejection::Expired || rejection_==Rejection::AwaitingNeutral; }
private:
    std::optional<Payload> cancel(bool hard);
    std::uint32_t session_{},sourceSequence_{},deviceSequence_{},revision_{};
    std::uint8_t button_{};
    bool active_{}, suspended_{};
    Rejection rejection_{Rejection::None};
    std::string error_;
};
}
