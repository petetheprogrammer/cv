#include "meter_feedback.h"
#include <algorithm>
#include <limits>

namespace apollo::titan {
namespace {
constexpr std::uint64_t nanosecondsPerMs = 1000000;
constexpr std::uint64_t maximumSourceAgeNs = 75 * nanosecondsPerMs;
constexpr std::uint32_t magic = 0x41504d47;
std::uint16_t read16(std::span<const std::uint8_t> bytes, std::size_t offset) {
    return static_cast<std::uint16_t>((static_cast<std::uint16_t>(bytes[offset]) << 8) | bytes[offset + 1]);
}
std::uint32_t read32(std::span<const std::uint8_t> bytes, std::size_t offset) {
    return (static_cast<std::uint32_t>(bytes[offset]) << 24) |
        (static_cast<std::uint32_t>(bytes[offset + 1]) << 16) |
        (static_cast<std::uint32_t>(bytes[offset + 2]) << 8) | bytes[offset + 3];
}
void write16(MeterFeedbackRouter::Payload& bytes, std::size_t offset, std::uint16_t value) {
    bytes[offset] = static_cast<std::uint8_t>(value >> 8);
    bytes[offset + 1] = static_cast<std::uint8_t>(value);
}
void write32(MeterFeedbackRouter::Payload& bytes, std::size_t offset, std::uint32_t value) {
    bytes[offset] = static_cast<std::uint8_t>(value >> 24);
    bytes[offset + 1] = static_cast<std::uint8_t>(value >> 16);
    bytes[offset + 2] = static_cast<std::uint8_t>(value >> 8);
    bytes[offset + 3] = static_cast<std::uint8_t>(value);
}
std::uint16_t checksum(std::span<const std::uint8_t> bytes) {
    std::uint16_t result{};
    for (std::size_t offset = 0; offset < 22; ++offset) result += bytes[offset];
    return result;
}
void stamp(MeterFeedbackRouter::Payload& bytes, std::uint32_t sequence) {
    write32(bytes, 12, sequence);
    write16(bytes, 22, checksum(bytes));
}
}

std::optional<MeterFeedbackRouter::Payload> MeterFeedbackRouter::prepare(
    std::span<const std::uint8_t> payload, std::uint64_t capturedNs, std::uint64_t nowNs) {
    const auto reject = [this](const char* message) -> std::optional<Payload> {
        lastError_ = message;
        return std::nullopt;
    };
    if (payload.size() != 24) return reject("Meter feedback must contain exactly 24 bytes.");
    if (read32(payload, 0) != magic || payload[4] != 1 || read16(payload, 6) != 24)
        return reject("Meter feedback has an unsupported header.");
    if (checksum(payload) != read16(payload, 22)) return reject("Meter feedback checksum is invalid.");
    const auto flags = payload[5];
    const auto session = read32(payload, 8);
    const auto sourceSequence = read32(payload, 12);
    const auto shot = read16(payload, 16);
    const auto delay = read16(payload, 18);
    const auto ttl = read16(payload, 20);
    if ((flags != 0 && flags != 1 && flags != 3) || !session || !sourceSequence ||
        !ttl || ttl > 150 || delay > 1000 ||
        (flags == 0 && (shot || delay)) || (flags != 0 && !shot) ||
        (flags != 3 && delay))
        return reject("Meter feedback fields are invalid.");
    if (!capturedNs || !nowNs) return reject("Meter feedback requires a precise source timestamp.");
    if (capturedNs > nowNs && capturedNs - nowNs > nanosecondsPerMs)
        return reject("Meter capture timestamp is in the future.");
    const auto ageNs = nowNs >= capturedNs ? nowNs - capturedNs : 0;
    const auto allowedAgeNs = std::min(maximumSourceAgeNs, ttl * nanosecondsPerMs);
    if (ageNs >= allowedAgeNs) return reject("Meter feedback expired before transmission.");
    const bool newSession = session != session_;
    if (!newSession && sourceSequence <= sourceSequence_)
        return reject("Meter feedback sequence was repeated or moved backward.");
    if (!newSession && deviceSequence_ == std::numeric_limits<std::uint32_t>::max())
        return reject("Meter device sequence is exhausted; restart vision while Square is released.");

    // Build the entire output before committing any routing state. An invalid
    // or expired new session must not discard the prior session's cancel path.
    Payload result{};
    std::copy(payload.begin(), payload.end(), result.begin());
    const auto ageCeilMs = (ageNs + nanosecondsPerMs - 1) / nanosecondsPerMs;
    const auto adjustedDelay = delay > ageCeilMs ? delay - ageCeilMs : 0;
    // Keep the remaining fractional millisecond as one device tick. The strict
    // age check above guarantees this subtraction leaves at least one tick.
    const auto adjustedTtl = ttl - ageNs / nanosecondsPerMs;
    write16(result, 18, static_cast<std::uint16_t>(adjustedDelay));
    write16(result, 20, static_cast<std::uint16_t>(adjustedTtl));
    const auto nextDeviceSequence = newSession ? 1 : deviceSequence_ + 1;
    stamp(result, nextDeviceSequence);
    session_ = session; sourceSequence_ = sourceSequence; deviceSequence_ = nextDeviceSequence;
    active_ = true; lastError_.clear();
    return result;
}

std::optional<MeterFeedbackRouter::Payload> MeterFeedbackRouter::stop() {
    if (!active_) { lastError_.clear(); return std::nullopt; }
    if (deviceSequence_ == std::numeric_limits<std::uint32_t>::max()) {
        // No sequence wrap or replay: the last packet's bounded lease expires.
        active_ = false;
        lastError_ = "Meter device sequence is exhausted; pending feedback will expire.";
        return std::nullopt;
    }
    Payload result{};
    write32(result, 0, magic); result[4] = 1;
    write16(result, 6, 24); write32(result, 8, session_); write16(result, 20, 1);
    stamp(result, deviceSequence_ + 1);
    ++deviceSequence_; active_ = false; lastError_.clear();
    return result;
}

void MeterFeedbackRouter::reset() noexcept {
    session_ = sourceSequence_ = deviceSequence_ = 0; active_ = false; lastError_.clear();
}
} // namespace apollo::titan
