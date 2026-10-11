#pragma once
#include "core/controller_state.h"
#include <memory>
#include <span>

namespace apollo::remote {
enum class Profile { None, Swing, Aim, Green };
// A local interpreter of the original Apollo receivers. No model or licensed
// decision logic lives here. Call only with authorized, freshness-routed packets.
class Receiver final {
public:
    Receiver();
    ~Receiver();
    void reset(Profile profile);
    void cancel();
    // Discard waiting swing/PCI work after a lost measurement, but finish the
    // already-started bounded press. Other profiles are canceled completely.
    void suspendSwing();
    bool submit(std::span<const std::uint8_t> packet);
    core::ControllerState tick(const core::ControllerState& physical,
                               std::uint64_t nowNs, std::uint64_t receivedNs);
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
// Only the wired 64-byte DualSense report is supported. Bluetooth must never
// be mistaken for the USB layout, nor a modified virtual output for real input.
bool decodeDualSenseUsb(std::span<const std::uint8_t> report,
                       core::ControllerState& result);
// Deduct local queue time from already validated packets. Never extend a TTL.
bool agePacket(std::span<std::uint8_t> packet,std::uint64_t elapsedNs);
}
