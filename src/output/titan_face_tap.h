#pragma once

#include "core/controller_state.h"
#include "output/bridge.h"
#include "titan/receiver_identity.h"
#include "titan/swing_feedback.h"
#include <QRandomGenerator>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>

namespace apollo::output {

// Drive the Universal receiver's existing bounded face-button output. The
// caller owns the output while this is active and handles manual input.
class TitanFaceTap final {
public:
    bool advance(Bridge& bridge, const titan::ActiveScriptMetadata& receiver,
                 core::Button button, int intervalMs, std::uint64_t nowNs) {
        // APSW calls the south button Cross and the west button Square.
        const std::uint8_t receiverButton = button == core::Button::South ? 1 :
            button == core::Button::West ? 2 : 0;
        if (!nowNs || !receiverButton || intervalMs < minimumIntervalMs || bridge.remoteSelected() ||
            !titan::isApolloUniversal(receiver) || !bridge.controllerInput().connected ||
            bridge.activeScript() != receiver ||
            (receiver_ && (*receiver_ != receiver || button_ != receiverButton))) {
            return fail(bridge);
        }
        if (!receiver_) {
            if (nowNs < resumeAfterNs_) return true;
            receiver_ = receiver;
            button_ = receiverButton;
            startSession();
        }

        if (phase_ != Phase::Waiting) {
            const auto feedback = bridge.feedbackStatus();
            if (feedback.sent == sentBeforeQueue_ && nowNs < queueDeadlineNs_) return true;
            if (feedback.sent != sentBeforeQueue_ + 1 || feedback.lastSentNs < queuedNs_ ||
                feedback.lastSentNs >= queueDeadlineNs_) return fail(bridge);

            if (phase_ == Phase::NeutralQueued) {
                // A delayed UI tick must not use a neutral whose device lease
                // is about to expire. The pending press also needs USB time.
                if (nowNs >= feedback.lastSentNs + neutralWindowNs) return fail(bridge);
                if (nowNs < nextPressNs_) return true;
                ++action_;
                if (!queue(bridge, 3, Phase::PressQueued, nowNs)) return fail(bridge);
                return true;
            }

            nextPressNs_ = feedback.lastSentNs + static_cast<std::uint64_t>(intervalMs) * nsPerMs;
            phase_ = Phase::Waiting;
        }

        if (nextPressNs_ > nowNs + neutralLeadNs) return true;
        if (action_ == std::numeric_limits<std::uint16_t>::max()) startSession();
        if (!queue(bridge, 0, Phase::NeutralQueued, nowNs)) return fail(bridge);
        return true;
    }

    void stop(Bridge& bridge) {
        if (!receiver_) return;
        if (!bridge.remoteSelected() && bridge.activeScript() == receiver_) {
            bridge.clearFeedback();
            if (const auto cancellation = router_.stop()) {
                const auto now = Bridge::monotonicNs();
                if (now && bridge.submitFeedback(*cancellation, now + usbWindowNs, receiver_)) {
                    // Let an asynchronous cancellation drain before starting a
                    // new neutral, including after a quick manual-input pause.
                    resumeAfterNs_ = now + queueWaitNs;
                }
            }
        }
        receiver_.reset();
        router_ = {};
        phase_ = Phase::Waiting;
        nextPressNs_ = 0;
    }

private:
    using Payload = titan::SwingFeedbackRouter::Payload;
    enum class Phase { Waiting, NeutralQueued, PressQueued };

    static constexpr std::uint64_t nsPerMs = 1'000'000;
    static constexpr int minimumIntervalMs = 100;
    static constexpr std::uint32_t pulseMs = 50;
    static constexpr std::uint32_t deviceLeaseMs = 150;
    static constexpr std::uint64_t usbWindowNs = 35 * nsPerMs;
    static constexpr std::uint64_t queueWaitNs = 65 * nsPerMs;
    static constexpr std::uint64_t neutralWindowNs = 100 * nsPerMs;
    static constexpr std::uint64_t neutralLeadNs = 30 * nsPerMs;
    static constexpr std::uint32_t revision = 1;

    void startSession() {
        std::uint32_t next;
        do { next = QRandomGenerator::system()->generate(); } while (!next || next == session_);
        session_ = next;
        sequence_ = 0;
        action_ = 0;
    }

    bool fail(Bridge& bridge) {
        stop(bridge);
        return false;
    }

    bool queue(Bridge& bridge, std::uint8_t flags, Phase phase, std::uint64_t nowNs) {
        // APSW v3 uses big-endian fields and an unsigned byte sum.
        Payload bytes{};
        const auto write = [&bytes](std::size_t offset, std::size_t size, std::uint32_t value) {
            while (size) {
                bytes[offset + --size] = static_cast<std::uint8_t>(value);
                value >>= 8;
            }
        };
        write(0, 4, 0x41505357);
        bytes[4] = 3;
        bytes[5] = flags;
        write(6, 2, static_cast<std::uint32_t>(bytes.size()));
        write(8, 4, session_);
        write(12, 4, ++sequence_);
        if (flags == 3) {
            write(16, 2, action_);
            write(18, 2, pulseMs);
        }
        write(20, 2, deviceLeaseMs);
        write(22, 4, revision);
        bytes[26] = button_;
        std::uint32_t checksum = 0;
        for (const auto value : bytes) checksum += value;
        write(34, 2, checksum);

        const auto packet = router_.prepare(bytes, nowNs, nowNs, revision);
        if (!packet) return false;
        sentBeforeQueue_ = bridge.feedbackStatus().sent;
        if (!bridge.submitFeedback(*packet, nowNs + usbWindowNs, receiver_)) return false;
        phase_ = phase;
        queuedNs_ = nowNs;
        queueDeadlineNs_ = nowNs + queueWaitNs;
        return true;
    }

    titan::SwingFeedbackRouter router_;
    std::optional<titan::ActiveScriptMetadata> receiver_;
    Phase phase_{Phase::Waiting};
    std::uint64_t nextPressNs_{}, queuedNs_{}, queueDeadlineNs_{}, sentBeforeQueue_{}, resumeAfterNs_{};
    std::uint32_t session_{}, sequence_{};
    std::uint16_t action_{};
    std::uint8_t button_{};
};

} // namespace apollo::output
