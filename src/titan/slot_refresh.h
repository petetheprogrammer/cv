#pragma once
#include "native_bridge.h"

namespace apollo::titan {
// Refresh display metadata before its 60-second activation lease expires.
// This schedules only the existing read command; it owns no USB handle.
class SlotRefreshSchedule {
public:
    static constexpr std::uint64_t refreshAfterNs = 45'000'000'000ULL;
    static constexpr std::uint64_t retryAfterNs = 5'000'000'000ULL;

    void reset() noexcept { lastAttemptNs_ = 0; explicitRequest_ = false; }
    void requestNow() noexcept { explicitRequest_ = true; }
    bool takeRequest(const NativeSlotStatus& state, std::uint64_t now) noexcept {
        if (!now || !state.connected || state.pending || state.activationPending) return false;
        const bool retryReady = !lastAttemptNs_ || now < lastAttemptNs_ || now-lastAttemptNs_ >= retryAfterNs;
        const bool refreshDue = !state.directory || !state.receivedNs || now < state.receivedNs ||
            now-state.receivedNs >= refreshAfterNs;
        if (!explicitRequest_ && !(retryReady && refreshDue)) return false;
        explicitRequest_ = false;
        lastAttemptNs_ = now;
        return true;
    }
private:
    std::uint64_t lastAttemptNs_{};
    bool explicitRequest_{};
};
}
