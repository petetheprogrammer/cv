#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>

namespace apollo::titan {
// APFI is a separate, bounded L2 pulse profile. No USB I/O here.
class FishingFeedbackRouter final {
public:
    using Payload=std::array<std::uint8_t,28>;
    enum class Rejection { None, Invalid, Expired, AwaitingNeutral };
    std::optional<Payload> prepare(std::span<const std::uint8_t> bytes,
        std::uint64_t capturedNs, std::uint64_t nowNs, std::uint32_t revision);
    std::optional<Payload> stop();
    const std::string& error() const { return error_; }
    bool retryable() const { return rejection_==Rejection::Expired || rejection_==Rejection::AwaitingNeutral; }
    Rejection rejection() const { return rejection_; }
private:
    std::uint32_t session_{},sourceSequence_{},deviceSequence_{},revision_{};
    bool active_{};
    Rejection rejection_{Rejection::None};
    std::string error_;
};
}
