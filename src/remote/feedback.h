#pragma once
#include "core/controller_state.h"
#include <QByteArray>
#include <QList>
#include <optional>

namespace apollo::remote {
struct FeedbackPayload {quint8 type{};quint16 sequence{};QByteArray bytes;};
// Buttons/sticks/triggers only. Neutral motion constants; no touch gestures,
// motion tracking, haptics or microphone support is implied by this encoder.
std::optional<QByteArray> feedbackState(const core::ControllerState& state);
QByteArray feedbackButton(core::Button button,bool pressed);
class FeedbackEncoder final {
public:
    QList<FeedbackPayload> update(const core::ControllerState& state,qint64 nowMs,bool force=false);
private:
    quint16 stateSequence_{},historySequence_{};
    bool initialized_{};qint64 stateAt_{-1000},historyAt_{-1000},lastNow_{-1};int repeats_{};
    QByteArray previousState_;std::array<quint8,18> values_{};QList<QByteArray> history_;
};
}
