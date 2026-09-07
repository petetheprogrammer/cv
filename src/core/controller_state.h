#pragma once
#include <array>
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace apollo::core {
enum class Button : unsigned { South, East, West, North, LeftBumper, RightBumper, Back, Start, LeftStick, RightStick, Up, Down, Left, Right, Home, Touch };
struct ControllerState {
    std::uint64_t sequence{};
    std::uint64_t timestampNs{};
    std::uint32_t buttons{};
    std::array<float, 4> sticks{}; // left X/Y, right X/Y, [-1,1], up is negative Y
    std::array<float, 2> triggers{}; // left/right, [0,1]
    bool connected{};
    bool pressed(Button b) const noexcept {
        const auto index = static_cast<unsigned>(b);
        return index < 16 && (buttons & (1u << index)) != 0;
    }
    bool neutral() const noexcept {
        return buttons == 0 && std::all_of(sticks.begin(), sticks.end(), [](float x){return x == 0;})
            && triggers[0] == 0 && triggers[1] == 0;
    }
};
inline ControllerState neutralState(const ControllerState& input) noexcept {
    ControllerState output{};
    output.sequence = input.sequence;
    output.timestampNs = input.timestampNs;
    output.connected = input.connected;
    return output;
}
inline bool validState(const ControllerState& state) noexcept {
    if (state.buttons & 0xffff0000u) return false;
    for (auto v : state.sticks) if (!std::isfinite(v) || v < -1 || v > 1) return false;
    for (auto v : state.triggers) if (!std::isfinite(v) || v < 0 || v > 1) return false;
    return true;
}
}
