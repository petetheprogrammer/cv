#pragma once
#include "bridge.h"
#include "gcv_protocol.h"
#include "controller_input.h"
#include "slot_protocol.h"
#include "aim_hold.h"

namespace apollo::titan {
struct NativeFeedbackStatus {
    // Cumulative payload counts, not HID-fragment counts. A newer queued
    // payload replaces the old one; cleared/expired/rejected work is dropped.
    std::uint64_t queued{}, sent{}, dropped{};
    std::uint64_t deadlineDrops{}, completedAfterWait{};
    std::uint64_t lastSentNs{};
    std::optional<GcvProbeAck> lastAck;
};

struct NativeSlotStatus {
    std::uint64_t revision{}, receivedNs{};
    bool connected{}, pending{};
    std::optional<SlotDirectory> directory;
    QString detail;
    bool activationPending{};
    int requestedSlot{};
    QString activationDetail;
};

// Direct Windows HID monitor plus the capture-validated 0x60 GCV carrier.
// Includes directory reads and bounded activation of an installed memory slot.
// No generic command or flash writer is exposed.
class NativeBridge final {
public:
    NativeBridge();
    ~NativeBridge();
    NativeBridge(const NativeBridge&)=delete;
    NativeBridge& operator=(const NativeBridge&)=delete;
    void connect();
    void disconnect();
    [[nodiscard]] Status status() const;
    // Fresh physical kind-0x13 Square state; never the script-modified output.
    [[nodiscard]] NativeControllerInput controllerInput() const;
    [[nodiscard]] AimHold aimHold(unsigned button) const;
    [[nodiscard]] double receivedHz() const;
    // One latest pending payload. Requires an open native session and a future
    // deadline in monotonicNs()'s clock domain. Never retained for reconnect.
    // An expected runtime identity is checked atomically at queue acceptance
    // and again before its first write. Diagnostic APCV uses no identity gate.
    // Aim and recoil may require different physical holds; both edge identities
    // must still match before a queued combined correction can be written.
    [[nodiscard]] bool submitFeedback(std::span<const std::uint8_t> payload, std::uint64_t expiresAtNs,
                                      std::optional<ActiveScriptMetadata> expectedScript = std::nullopt,
                                      std::optional<std::uint64_t> expectedPressGeneration = std::nullopt,
                                      std::optional<AimHold> expectedAimHold = std::nullopt,
                                      std::optional<AimHold> expectedRecoilHold = std::nullopt);
    // Cancels pending work; already-issued USB writes cannot be recalled.
    void clearFeedback();
    [[nodiscard]] NativeFeedbackStatus feedbackStatus() const;
    // Runtime identity from passive kind 0x11, withheld without fresh input.
    // Unknown, malformed, stale or disconnected sessions return no identity.
    [[nodiscard]] std::optional<ActiveScriptMetadata> activeScript() const;
    // One coalesced read request through the existing HID owner. Does not stop
    // monitoring, change the active slot, or call a vendor application.
    [[nodiscard]] bool requestSlots();
    // Activates an installed slot from a fresh directory. Confirmation comes
    // only from the runtime 0x11 report, never from write completion.
    [[nodiscard]] bool activateSlot(int slot);
    [[nodiscard]] NativeSlotStatus slotStatus() const;
    // Same Windows QPC epoch/precision as Python 3.11+ perf_counter_ns.
    [[nodiscard]] static std::uint64_t monotonicNs() noexcept;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace apollo::titan
