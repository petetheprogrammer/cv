#pragma once
#include "core/controller_state.h"
#include <array>
#include <optional>
#include <span>

namespace apollo::titan {
enum class MonitorStream : std::uint8_t { Input=0x13, Output=0x14 };
// Observed Titan Two 1.12.3.1 monitor framing; see docs/titan-native-protocol.md.
// Consumes USB payloads (64 bytes), excluding Windows' leading HID report ID.
class NativeInputDecoder {
public:
    explicit NativeInputDecoder(MonitorStream stream=MonitorStream::Input):stream_(stream) {}
    std::optional<core::ControllerState> accept(std::span<const std::uint8_t> report, std::uint64_t nowNs);
    void reset() noexcept;
private:
    MonitorStream stream_;
    std::array<std::uint8_t,172> payload_{};
    unsigned nextFragment_{};
    std::uint64_t startedNs_{}, sequence_{};
};
} // namespace apollo::titan
