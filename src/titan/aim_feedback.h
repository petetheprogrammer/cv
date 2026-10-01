#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>

namespace apollo::titan {
struct AimRecoil {
    bool enabled{};
    int x{}, y{}; // Signed percent of right-stick output.
    bool held{}; // Fresh physical R2 hold, armed by the UI owner.
};
class AimFeedbackRouter final {
public:
    using Payload=std::array<std::uint8_t,32>;
    std::optional<Payload> prepare(std::span<const std::uint8_t> bytes,
        std::uint64_t capturedNs, std::uint64_t nowNs, unsigned button,
        std::uint32_t revision, bool held, AimRecoil recoil = {});
    std::optional<Payload> stop();
    const std::string& error() const { return error_; }
private:
    Payload last_{};
    std::uint32_t session_{}, sourceSequence_{}, deviceSequence_{};
    bool active_{};
    std::string error_;
};
}
