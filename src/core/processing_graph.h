#pragma once
#include "controller_state.h"

namespace apollo::core {
// A bounded linear DAG for the first simulated pipeline. Editing is pre-start only.
enum class Operation { Passthrough, Deadzone, Scale, Invert, Curve, Remap };
struct Node { Operation operation{}; float value{}; unsigned source{}; unsigned destination{}; };
class ProcessingGraph {
public:
    bool add(Node node) noexcept {
        if (size_ == nodes_.size() || !std::isfinite(node.value)) return false;
        switch (node.operation) {
        case Operation::Deadzone: if (node.value < 0 || node.value >= 1) return false; break;
        case Operation::Scale: if (node.value < 0 || node.value > 4) return false; break;
        case Operation::Curve: if (node.value < 0.1f || node.value > 5) return false; break;
        case Operation::Invert: if (node.source >= 4) return false; break;
        case Operation::Remap: if (node.source >= 16 || node.destination >= 16) return false; break;
        case Operation::Passthrough: break;
        default: return false;
        }
        nodes_[size_++] = node;
        return true;
    }
    ControllerState process(const ControllerState& input, bool& fault) const noexcept {
        fault = !validState(input);
        if (fault || !input.connected) return neutralState(input);
        auto output = input;
        for (std::size_t i = 0; i < size_; ++i) {
            const auto& n = nodes_[i];
            switch (n.operation) {
            case Operation::Passthrough: break;
            case Operation::Deadzone:
                for (auto& x : output.sticks) x = std::abs(x) <= n.value ? 0.f : std::copysign((std::abs(x)-n.value)/(1-n.value),x);
                break;
            case Operation::Scale: for (auto& x : output.sticks) x = std::clamp(x * n.value, -1.f, 1.f); break;
            case Operation::Invert: output.sticks[n.source] *= -1; break;
            case Operation::Curve: for (auto& x : output.sticks) x = std::copysign(std::pow(std::abs(x), n.value),x); break;
            case Operation::Remap: {
                const bool pressed = (output.buttons & (1u << n.source)) != 0;
                output.buttons &= ~(1u << n.source);
                if (pressed) output.buttons |= 1u << n.destination;
                break;
            }
            }
        }
        fault = !validState(output);
        return fault ? neutralState(input) : output;
    }
private:
    std::array<Node, 16> nodes_{};
    std::size_t size_{};
};
}
