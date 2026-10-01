#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>

namespace apollo::titan {
// Validates the typed APMG profile and accounts for source-to-host age. This
// produces candidate feedback bytes only; it never performs or confirms I/O.
// Call from one thread, and only while the user has enabled meter feedback.
class MeterFeedbackRouter final {
public:
    using Payload = std::array<std::uint8_t, 24>;
    std::optional<Payload> prepare(std::span<const std::uint8_t> payload,
                                   std::uint64_t capturedNs, std::uint64_t nowNs);
    // One fresh neutral packet after an accepted prepare. Its TTL is 1 ms;
    // the caller still needs a short transport deadline and a verified carrier.
    std::optional<Payload> stop();
    void reset() noexcept;
    [[nodiscard]] const std::string& lastError() const noexcept { return lastError_; }

private:
    // The boundary fixture seeds the private counter near exhaustion rather
    // than pretending that billions of packets were sent to real hardware.
    friend struct MeterFeedbackRouterTestAccess;
    std::uint32_t session_{};
    std::uint32_t sourceSequence_{};
    std::uint32_t deviceSequence_{};
    bool active_{};
    std::string lastError_;
};
} // namespace apollo::titan
