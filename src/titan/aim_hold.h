#pragma once
#include "core/controller_state.h"

namespace apollo::titan {
struct AimHold {
    unsigned button{};
    std::uint64_t generation{}, pressedNs{};
    bool held{};
};
// Preserve every observed button edge before UI coalescing. 16/17 are L2/R2.
class AimHoldTracker final {
public:
    void clear() { mask_=0; receivedNs_=0; pressed_.fill(0); }
    void update(const core::ControllerState& input, std::uint64_t now) {
        if (!input.connected || !core::validState(input) || !now) { clear(); return; }
        if (receivedNs_ && (now<receivedNs_ || now-receivedNs_>=75'000'000)) clear();
        const auto mask=input.buttons | (input.triggers[0]>=0.1f?1u<<16:0) | (input.triggers[1]>=0.1f?1u<<17:0);
        for (unsigned i=0;i<18;++i) {
            if ((mask&(1u<<i)) && !(mask_&(1u<<i))) { ++generations_[i]; pressed_[i]=now; }
            if (!(mask&(1u<<i))) pressed_[i]=0;
        }
        mask_=mask; receivedNs_=now;
    }
    AimHold snapshot(unsigned button, std::uint64_t now) const {
        if (button>=18 || !receivedNs_ || now<receivedNs_ || now-receivedNs_>=75'000'000) return {};
        return {button,generations_[button],pressed_[button],(mask_&(1u<<button))!=0};
    }
    bool matches(const AimHold& expected, std::uint64_t now) const {
        const auto input=snapshot(expected.button,now);
        return input.held && expected.held && input.generation==expected.generation && input.pressedNs==expected.pressedNs;
    }
private:
    std::array<std::uint64_t,18> generations_{}, pressed_{};
    std::uint32_t mask_{};
    std::uint64_t receivedNs_{};
};
}
