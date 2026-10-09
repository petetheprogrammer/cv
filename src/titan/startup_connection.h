#pragma once

namespace apollo::titan {
// One startup connection through the existing USB owner. Wait for discovery;
// never retry a failed attempt or override a user's subsequent Disconnect.
class StartupConnection {
public:
    explicit StartupConnection(bool enabled) noexcept : pending_(enabled) {}
    void cancel() noexcept { pending_ = false; }
    bool takeRequest(bool devicePresent, bool busy, bool sessionActive) noexcept {
        if (sessionActive) cancel();
        if (!pending_ || !devicePresent || busy) return false;
        pending_ = false;
        return true;
    }
private:
    bool pending_{};
};
}
