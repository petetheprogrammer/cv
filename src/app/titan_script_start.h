#pragma once
#include "app/vision_start.h"
#include "titan/native_bridge.h"
#include <functional>
#include <vector>

namespace apollo::app {
struct ScriptReceiver {
    QString python, gpc, title;
    int major{}, minor{};
};

// GUI-thread coordinator. Programming retains its own exclusive USB lease;
// a successful install still needs fresh directory and runtime confirmation.
class TitanScriptStart final {
public:
    struct Snapshot {
        titan::NativeSlotStatus nativeSlots;
        std::optional<titan::ActiveScriptMetadata> active;
        bool connecting{}, programmerBusy{};
        std::optional<bool> programSucceeded;
        QString programDetail;
    };
    struct Actions {
        std::function<Snapshot()> snapshot;
        std::function<void()> connect, readSlots, cancelProgram;
        std::function<bool(int)> activate;
        std::function<bool(const QString&, const QString&)> programReceiver;
    };
    TitanScriptStart(std::vector<ScriptReceiver> receivers, Actions actions);
    VisionPreparation prepare(const QString& python, qint64 nowMs);
    void cancel();
private:
    enum Stage { Idle, Connecting, Reading, Programming, ConfirmingInstall, Activating } stage_{Idle};
    VisionPreparation finish(VisionPreparation::State state, const QString& detail = {});
    void stage(Stage stage, qint64 nowMs);
    bool matches(const titan::SlotMetadata& installed) const;
    std::vector<ScriptReceiver> receivers_;
    Actions actions_;
    ScriptReceiver requested_;
    QString requestPath_;
    qint64 stageStartedMs_{};
    std::uint64_t previousDirectoryNs_{};
};
}
