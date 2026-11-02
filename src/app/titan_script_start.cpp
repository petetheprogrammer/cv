#include "app/titan_script_start.h"
#include "app/titan_startup_slot.h"
#include "titan/builtin_controller.h"
#include "cv/python_module.h"
#include <QFileInfo>
#include <utility>

namespace apollo::app {
namespace {
QString canonical(const QString& path) {
    // Customer modules have a logical path, not a separate .py/.pyd file.
    // Bind that identity to the resolved runtime and manifest entry so a
    // same-named custom script or a different installation cannot match.
    if(const auto module=cv::embeddedPythonModule(path);!module.path.isEmpty()) {
        const auto runtime=QFileInfo(module.executable).canonicalFilePath();
        if(runtime.isEmpty())return {};
        return runtime.toCaseFolded()+"\n"+module.entry.toCaseFolded();
    }
    return QFileInfo(path).canonicalFilePath().toCaseFolded();
}
QString installedTitle(const titan::SlotMetadata& entry) {
    return entry.hasScript ? QString("%1 v%2.%3").arg(QString::fromStdString(entry.title))
        .arg(entry.majorVersion).arg(entry.minorVersion, 2, 10, QChar('0')) : QString{};
}
}
TitanScriptStart::TitanScriptStart(std::vector<ScriptReceiver> receivers, Actions actions)
    : receivers_(std::move(receivers)), actions_(std::move(actions)) {}
void TitanScriptStart::stage(Stage next, qint64 nowMs) { stage_=next; stageStartedMs_=nowMs; }
void TitanScriptStart::cancel() {
    if(stage_==Programming && actions_.cancelProgram) actions_.cancelProgram();
    stage_=Idle; requestPath_.clear();
}
VisionPreparation TitanScriptStart::finish(VisionPreparation::State state, const QString& detail) {
    cancel(); return {state, detail};
}
bool TitanScriptStart::matches(const titan::SlotMetadata& entry) const {
    return entry.number==titanStartupSlot && entry.hasScript && entry.author=="Apollo" && QString::fromStdString(entry.title)==requested_.title &&
        entry.majorVersion==requested_.major && entry.minorVersion==requested_.minor;
}
VisionPreparation TitanScriptStart::prepare(const QString& python, qint64 nowMs) {
    const auto path=canonical(python);
    if(stage_!=Idle && requestPath_!=path) cancel();
    auto state=actions_.snapshot();
    if(stage_==Idle) {
        const ScriptReceiver* match=nullptr;
        for(const auto& receiver:receivers_)
            if(!path.isEmpty() && canonical(receiver.python)==path) {match=&receiver;break;}
        // Custom Python has no implied receiver. Never infer a flash write from
        // a filename belonging to an unrelated script.
        if(!match)return {};
        if(state.programmerBusy)return {VisionPreparation::Failed,"Wait for the current Titan programming task, then start vision again."};
        const auto controller=titan::controllerFromReference(match->gpc);
        if(!controller || controller->title!=match->title ||
           controller->version!=QString("%1.%2").arg(match->major).arg(match->minor,2,10,QChar('0')))
            return {VisionPreparation::Failed,"The matching embedded Titan receiver is missing or inconsistent. Repair Apollo."};
        requested_=*match; requestPath_=path;
        stage(Connecting,nowMs);
        if(!state.nativeSlots.connected && !state.connecting)actions_.connect();
    }
    const qint64 limit=stage_==Programming?120000:10000;
    if(nowMs-stageStartedMs_>limit)
        return finish(VisionPreparation::Failed,"Titan slot 1 setup timed out. Check the Titan connection and slot diagnostics, then retry Start vision.");
    if(stage_==Connecting) {
        if(!state.nativeSlots.connected)return {VisionPreparation::Pending,"Connecting Titan for slot 1..."};
        previousDirectoryNs_=state.nativeSlots.receivedNs;
        actions_.readSlots(); stage(Reading,nowMs);
        return {VisionPreparation::Pending,"Checking Titan slot 1..."};
    }
    if(stage_==Programming) {
        if(state.programmerBusy)return {VisionPreparation::Pending,"Installing "+requested_.title+" in slot 1..."};
        if(!state.programSucceeded.value_or(false))
            return finish(VisionPreparation::Failed,"Slot 1 installation failed. "+state.programDetail);
        stage(ConfirmingInstall,nowMs);
        actions_.readSlots();
        return {VisionPreparation::Pending,"Reconnecting and verifying Titan slot 1..."};
    }
    if(stage_==ConfirmingInstall && !state.nativeSlots.connected)
        return {VisionPreparation::Pending,"Reconnecting Titan after installation..."};
    if(!state.nativeSlots.connected)return finish(VisionPreparation::Failed,"Titan disconnected during slot 1 setup. Reconnect it and retry Start vision.");
    if(state.programmerBusy)return finish(VisionPreparation::Failed,"Another Titan programming task interrupted script startup.");
    if(stage_==Activating) {
        if(!state.nativeSlots.activationPending && state.nativeSlots.directory && matches((*state.nativeSlots.directory)[titanStartupSlot-1]) &&
           state.active && state.active->slot==titanStartupSlot && titan::matchesInstalledScript(*state.active,(*state.nativeSlots.directory)[titanStartupSlot-1]))
            return finish(VisionPreparation::Ready);
        return {VisionPreparation::Pending,"Waiting for "+requested_.title+" to run in slot 1..."};
    }
    if(state.nativeSlots.pending || !state.nativeSlots.directory || state.nativeSlots.receivedNs<=previousDirectoryNs_)
        return {VisionPreparation::Pending,"Waiting for a fresh Titan slot directory..."};
    if(state.nativeSlots.activationPending)return {VisionPreparation::Pending,"Waiting for Titan slot selection..."};
    const auto& installed=(*state.nativeSlots.directory)[titanStartupSlot-1];
    if(!matches(installed)) {
        if(stage_==ConfirmingInstall)
            return finish(VisionPreparation::Failed,"Slot 1 did not report the expected receiver after installation. Vision was not started.");
        previousDirectoryNs_=state.nativeSlots.receivedNs;
        if(!actions_.programReceiver(requested_.gpc,installedTitle(installed)))
            return finish(VisionPreparation::Failed,"Could not prepare slot 1 for installation. Refresh its contents and retry Start vision.");
        stage(Programming,nowMs);
        return {VisionPreparation::Pending,"Installing "+requested_.title+" in slot 1..."};
    }
    if(stage_==Reading && state.active && state.active->slot==titanStartupSlot && titan::matchesInstalledScript(*state.active,installed))
        return finish(VisionPreparation::Ready);
    // A replaced active slot can still be running its old code. Always reload
    // after installation, then wait for runtime metadata rather than a USB ACK.
    if(!actions_.activate(titanStartupSlot))return finish(VisionPreparation::Failed,"Titan could not select slot 1. Check the slot status and retry Start vision.");
    stage(Activating,nowMs);
    return {VisionPreparation::Pending,"Selecting Titan slot 1..."};
}
}
