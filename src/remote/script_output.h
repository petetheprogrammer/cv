#pragma once
#include "receiver.h"
#include "titan/native_bridge.h"
#include <optional>
#include <vector>

namespace apollo::remote {
// Pure output lifecycle; its owner serializes every call through one mutex,
// including the UDP write, so cancellation cannot be overtaken by queued work.
class ScriptOutput final {
public:
    void setProfile(Profile profile);
    void cancel();
    bool tapCross(std::uint64_t nowNs);
    void cancelCross();
    void suspendSwing();
    void disconnected();
    void physical(core::ControllerState input,std::uint64_t receivedNs,std::uint64_t nowNs);
    core::ControllerState tick(std::uint64_t nowNs);
    bool submit(std::span<const std::uint8_t> packet,std::uint64_t expiry,std::uint64_t now,
        std::optional<std::uint64_t> press={},std::optional<titan::AimHold> aim={},std::optional<titan::AimHold> recoil={});
    titan::NativeControllerInput input(std::uint64_t now) const {return input_.snapshot(now);}
    titan::AimHold hold(unsigned button,std::uint64_t now) const {return holds_.snapshot(button,now);}
    titan::NativeFeedbackStatus feedback() const {return feedback_;}
private:
    struct Pending {std::vector<std::uint8_t> bytes;std::uint64_t expiry{},queued{};
        std::optional<std::uint64_t> press;std::optional<titan::AimHold> aim,recoil;};
    Receiver receiver_;
    Profile profile_{Profile::None};
    core::ControllerState physical_;
    std::uint64_t received_{},lastNow_{};
    std::uint64_t crossUntilNs_{};
    titan::ControllerInputTracker input_;titan::AimHoldTracker holds_;
    titan::NativeFeedbackStatus feedback_;std::optional<Pending> pending_;
    bool matches(const Pending& p,std::uint64_t now) const;
};
}
