#pragma once
#include "core/controller_state.h"

namespace apollo::titan {
struct NativeControllerInput {
    bool connected{}, squareHeld{};
    std::uint64_t sequence{}, receivedNs{}, pressNs{}, pressGeneration{};
    std::array<float,4> sticks{}; // Physical left X/Y, right X/Y from this same report.
};

// Updated for every decoded physical input, before GUI/frame coalescing.
// The owning native bridge serializes access. Timestamps use QPC nanoseconds.
class ControllerInputTracker final {
public:
    static constexpr std::uint64_t maximumAgeNs=75'000'000;
    void clear() noexcept {
        const auto generation=current_.pressGeneration;
        current_={}; current_.pressGeneration=generation;
    }
    void update(const core::ControllerState& input,std::uint64_t receivedNs) noexcept {
        if(!input.connected || !core::validState(input) || !receivedNs ||
           (current_.receivedNs && receivedNs<current_.receivedNs)) { clear(); return; }
        if(!input.sequence || input.sequence<=current_.sequence) return;
        const bool held=input.pressed(core::Button::West);
        const bool fresh=current_.connected && receivedNs-current_.receivedNs<maximumAgeNs;
        if(held && (!fresh || !current_.squareHeld)) {
            // The wire uses exact JSON integers within this bound.
            if(current_.pressGeneration>=9'007'199'254'740'991ULL) { clear(); return; }
            ++current_.pressGeneration; current_.pressNs=receivedNs;
        } else if(!held) current_.pressNs=0;
        current_.connected=true; current_.squareHeld=held;
        current_.sequence=input.sequence; current_.receivedNs=receivedNs;
        current_.sticks=input.sticks;
    }
    NativeControllerInput snapshot(std::uint64_t nowNs) const noexcept {
        if(!current_.connected || nowNs<current_.receivedNs || nowNs-current_.receivedNs>=maximumAgeNs) {
            NativeControllerInput empty; empty.pressGeneration=current_.pressGeneration; return empty;
        }
        return current_;
    }
private:
    NativeControllerInput current_;
};
}
