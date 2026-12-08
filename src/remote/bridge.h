#pragma once
#include "receiver.h"
#include "titan/native_bridge.h"
#include <QUuid>

namespace apollo::remote {
struct Configuration {QUuid pairingId;bool autoConnect{};};
class Bridge final {
public:
    Bridge(); ~Bridge();
    void connect(Configuration configuration);
    void disconnect();
    void setProfile(Profile profile);
    void cancel();
    bool tapCross();
    void cancelCross();
    void suspendSwing();
    [[nodiscard]] titan::Status status()const;
    [[nodiscard]] titan::NativeControllerInput controllerInput()const;
    [[nodiscard]] titan::AimHold aimHold(unsigned button)const;
    [[nodiscard]] titan::NativeFeedbackStatus feedbackStatus()const;
    bool submit(std::span<const std::uint8_t> payload,std::uint64_t expiry,
        std::optional<std::uint64_t> expectedPress,std::optional<titan::AimHold> aim,std::optional<titan::AimHold> recoil);
private:
    struct Impl;std::unique_ptr<Impl> impl_;
};
}
