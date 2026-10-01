#include "native_bridge.h"
#include "native_protocol.h"
#include "overlapped_write.h"
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <bit>
#include <mutex>
#include <thread>
#include <vector>
#include <cwctype>
#include <chrono>
#include <limits>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <setupapi.h>
extern "C" {
#include <hidsdi.h>
#include <hidpi.h>
}
#endif

namespace apollo::titan {
namespace {
std::uint64_t nowNs() { return monotonicTimestampMs()*1'000'000; }
#ifdef _WIN32
struct DeviceSet { HDEVINFO value; ~DeviceSet(){if(value!=INVALID_HANDLE_VALUE)SetupDiDestroyDeviceInfoList(value);} };
struct Handle { HANDLE value{INVALID_HANDLE_VALUE}; ~Handle(){if(value && value!=INVALID_HANDLE_VALUE)CloseHandle(value);} };
// The OVERLAPPED and its buffer must outlive a pending operation, including
// exceptions thrown by a feedback write while an input read is outstanding.
struct PendingIo {
    HANDLE device;
    OVERLAPPED& operation;
    bool active{};
    ~PendingIo() {
        if(active) {
            DWORD ignored{};
            CancelIoEx(device,&operation);
            GetOverlappedResult(device,&operation,&ignored,TRUE);
        }
    }
    bool finish(DWORD& transferred) {
        const bool okay=GetOverlappedResult(device,&operation,&transferred,TRUE)!=FALSE;
        active=false;
        return okay;
    }
};
std::wstring findTitan() {
    GUID guid{}; HidD_GetHidGuid(&guid);
    DeviceSet set{SetupDiGetClassDevsW(&guid,nullptr,nullptr,DIGCF_PRESENT|DIGCF_DEVICEINTERFACE)};
    if(set.value==INVALID_HANDLE_VALUE) throw QStringLiteral("Windows could not enumerate HID devices.");
    std::wstring found;
    bool matchingInterfaceBusy=false;
    for(DWORD index=0;;++index) {
        SP_DEVICE_INTERFACE_DATA item{}; item.cbSize=sizeof(item);
        if(!SetupDiEnumDeviceInterfaces(set.value,nullptr,&guid,index,&item)) break;
        DWORD bytes{}; SetupDiGetDeviceInterfaceDetailW(set.value,&item,nullptr,0,&bytes,nullptr);
        if(bytes<sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W)||bytes>65536) continue;
        std::vector<std::byte> storage(bytes);
        auto* detail=reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(storage.data());
        detail->cbSize=sizeof(*detail);
        if(!SetupDiGetDeviceInterfaceDetailW(set.value,&item,detail,bytes,nullptr,nullptr)) continue;
        Handle metadata{CreateFileW(detail->DevicePath,0,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,0,nullptr)};
        if(metadata.value==INVALID_HANDLE_VALUE) {
            // This is only an error hint, never enough to select/open a device.
            std::wstring hint=detail->DevicePath;
            std::transform(hint.begin(),hint.end(),hint.begin(),[](wchar_t c){return std::towlower(c);});
            if(hint.find(L"vid_2508&pid_0032")!=std::wstring::npos) matchingInterfaceBusy=true;
            continue;
        }
        HIDD_ATTRIBUTES attributes{}; attributes.Size=sizeof(attributes);
        if(!HidD_GetAttributes(metadata.value,&attributes)||attributes.VendorID!=0x2508||attributes.ProductID!=0x0032) continue;
        PHIDP_PREPARSED_DATA preparsed{};
        if(!HidD_GetPreparsedData(metadata.value,&preparsed)) continue;
        HIDP_CAPS caps{}; const auto result=HidP_GetCaps(preparsed,&caps); HidD_FreePreparsedData(preparsed);
        if(result!=HIDP_STATUS_SUCCESS||caps.UsagePage!=0xffff||caps.Usage!=1||caps.InputReportByteLength!=65||caps.OutputReportByteLength!=65) continue;
        if(!found.empty()) throw QStringLiteral("More than one Titan Two is connected. Connect one PROG device.");
        found=detail->DevicePath;
    }
    if(found.empty()&&matchingInterfaceBusy) throw QStringLiteral("Titan Two is busy. Close another Apollo, Gtuner or Helios session, then reconnect.");
    if(found.empty()) throw QStringLiteral("Titan Two PROG interface was not found. Check its USB connection.");
    return found;
}
ReportWriteResult writeReport(HANDLE device, const GcvHidReport& report, DWORD timeoutMs) {
    WindowsWriteApi api;
    return writeOverlappedReport(api,device,report.data(),static_cast<DWORD>(report.size()),timeoutMs);
}
bool monitorCommand(HANDLE device, bool enable) {
    GcvHidReport report{}; // HID report ID 0, followed by USB payload.
    report[1]=enable?0xf0:0xf1;
    return static_cast<bool>(writeReport(device,report,500));
}
#endif
}
struct NativeBridge::Impl {
    mutable std::mutex mutex;
    Status current;
    std::jthread worker;
    std::uint64_t firstFrameNs{};
    ControllerInputTracker controllerInput;
    AimHoldTracker aimInput;
    struct Feedback {
        std::vector<GcvHidReport> reports;
        std::uint64_t expiresAtNs{}, generation{};
        std::optional<ActiveScriptMetadata> expectedScript;
        std::optional<std::uint64_t> expectedPressGeneration;
        std::optional<AimHold> expectedAimHold;
        std::optional<AimHold> expectedRecoilHold;
    };
    std::optional<Feedback> pendingFeedback;
    NativeFeedbackStatus feedback;
    std::optional<ActiveScriptMetadata> activeScript;
    NativeSlotStatus slotRead;
    SlotDirectoryDecoder slotDecoder;
    bool slotReadQueued{};
    std::uint64_t slotDeadlineNs{};
    bool activationQueued{};
    std::uint64_t activationDeadlineNs{};
    bool feedbackReady{};
    std::uint64_t feedbackGeneration{};
    bool scriptMatchesLocked(const std::optional<ActiveScriptMetadata>& expected) const {
        return !expected || (activeScript && *activeScript==*expected);
    }
    bool pressMatchesLocked(const std::optional<std::uint64_t>& expected,std::uint64_t timestamp) const {
        if(!expected) return true;
        const auto input=controllerInput.snapshot(timestamp);
        return input.connected && input.squareHeld && input.pressGeneration==*expected;
    }
    bool aimMatchesLocked(const std::optional<AimHold>& expected,std::uint64_t timestamp) const {
        if(!expected) return true;
        return aimInput.matches(*expected,timestamp);
    }
#ifdef _WIN32
    // Auto-reset retains a wake until consumed without a reset/submit race.
    Handle feedbackWake{CreateEventW(nullptr,FALSE,FALSE,nullptr)};
#endif
    void clearPendingLocked() {
        if(pendingFeedback) { ++feedback.dropped; pendingFeedback.reset(); }
        ++feedbackGeneration;
    }
    void clearSlotsLocked(const QString& detail) {
        ++slotRead.revision;
        slotRead.directory.reset(); slotRead.pending = false; slotRead.receivedNs = 0;
        slotRead.detail = detail; slotReadQueued = false; slotDeadlineNs = 0; slotDecoder.reset();
        slotRead.activationPending=false; slotRead.requestedSlot=0;
        slotRead.activationDetail.clear(); activationQueued=false; activationDeadlineNs=0;
    }
    void endFeedbackSession() {
        std::lock_guard lock(mutex);
        controllerInput.clear(); aimInput.clear();
        feedbackReady=false;
        clearPendingLocked();
        feedback.lastSentNs=0;
        feedback.lastAck.reset();
        activeScript.reset();
        clearSlotsLocked(QStringLiteral("Connect Titan to read memory slots."));
    }
    void wake() {
#ifdef _WIN32
        if(feedbackWake.value) SetEvent(feedbackWake.value);
#endif
    }
    void fail(const QString& detail) {
        std::lock_guard lock(mutex); current={}; current.state=State::Fault; current.detail=detail; activeScript.reset(); controllerInput.clear(); aimInput.clear();
        clearSlotsLocked(detail);
    }
#ifdef _WIN32
    void processSlotRead(HANDLE device) {
        {
            std::lock_guard lock(mutex);
            if(slotRead.activationPending) {
                const auto timestamp=NativeBridge::monotonicNs();
                if(timestamp>=activationDeadlineNs) {
                    slotRead.activationPending=false; activationQueued=false; ++slotRead.revision;
                    slotRead.activationDetail=QStringLiteral("Titan did not confirm the slot switch. Double-click to retry.");
                } else if(activationQueued && feedbackReady) {
                    activationQueued=false;
                    // The sole HID owner serializes this with feedback and reads.
                    const auto request=buildSlotActivationRequest(slotRead.requestedSlot);
                    if(!request || !writeReport(device,*request,20))
                        throw QStringLiteral("The Titan slot-switch command could not be sent.");
                }
            }
        }
        bool send{};
        {
            std::lock_guard lock(mutex);
            if(!slotRead.pending) return;
            const auto timestamp = NativeBridge::monotonicNs();
            if (slotRead.pending && slotDeadlineNs && timestamp >= slotDeadlineNs)
                clearSlotsLocked(QStringLiteral("The Titan slot list was incomplete or unsupported. Refresh to retry."));
            if (slotReadQueued && feedbackReady) {
                slotReadQueued = false; slotDeadlineNs = timestamp + 1'000'000'000ULL;
                slotDecoder.reset(); send = true;
            }
        }
        if (send) {
            const auto result=writeReport(device,buildSlotDirectoryRequest(),20);
            if(!result) throw QString("Titan slot-directory request failed (Windows error %1; timeout %2).")
                .arg(result.error).arg(result.waitTimedOut?"yes":"no");
        }
    }
    DWORD slotWaitMs() const {
        std::lock_guard lock(mutex);
        return slotRead.pending || slotRead.activationPending ? 50 : INFINITE;
    }
    void sendPendingFeedback(HANDLE device, std::stop_token stop) {
        std::optional<Feedback> next;
        {
            std::lock_guard lock(mutex);
            if(!pendingFeedback) return;
            next=std::move(pendingFeedback);
            pendingFeedback.reset();
        }
        const auto started=NativeBridge::monotonicNs();
        {
            std::lock_guard lock(mutex);
            if(stop.stop_requested() || !feedbackReady || next->generation!=feedbackGeneration ||
               !started || started>=next->expiresAtNs || !scriptMatchesLocked(next->expectedScript) ||
               !pressMatchesLocked(next->expectedPressGeneration,started) || !aimMatchesLocked(next->expectedAimHold,started) ||
               !aimMatchesLocked(next->expectedRecoilHold,started)) {
                ++feedback.dropped;
                return;
            }
        }
        // Bound the complete fragment batch to 20 ms and its source deadline.
        // No other feedback payload can interleave: this is the sole HID thread.
        const auto deadline=std::min(next->expiresAtNs,started+20'000'000);
        bool writeIssued=false;
        try {
            for(const auto& report:next->reports) {
                auto timestamp=NativeBridge::monotonicNs();
                if(!writeIssued) {
                    // Revalidate after dequeue and immediately before starting
                    // the batch. Stopping/clearing/expiry while still unsent is
                    // an ordinary drop, not a broken USB connection.
                    std::lock_guard lock(mutex);
                    timestamp=NativeBridge::monotonicNs();
                    if(stop.stop_requested() || !feedbackReady || next->generation!=feedbackGeneration ||
                       !timestamp || timestamp>=deadline || !scriptMatchesLocked(next->expectedScript) ||
                       !pressMatchesLocked(next->expectedPressGeneration,timestamp) || !aimMatchesLocked(next->expectedAimHold,timestamp) ||
                       !aimMatchesLocked(next->expectedRecoilHold,timestamp)) {
                        ++feedback.dropped;
                        return;
                    }
                } else if(stop.stop_requested() || !timestamp || timestamp>=deadline) {
                    // A partial message may already be on the device. Do not
                    // continue with another payload on this connection.
                    throw QStringLiteral("Titan feedback expired before its complete USB message could be sent.");
                }
                const auto remainingMs=static_cast<DWORD>((deadline-timestamp+999'999)/1'000'000);
                writeIssued=true;
                const auto result=writeReport(device,report,std::min<DWORD>(20,remainingMs));
                if(canDropCancelledReport(result,next->reports.size())) {
                    std::lock_guard lock(mutex);
                    ++feedback.dropped; ++feedback.deadlineDrops;
                    return;
                }
                if(!result)
                    throw QString("Titan feedback USB write failed (Windows error %1; %2 bytes; timeout %3).")
                        .arg(result.error).arg(result.transferred).arg(result.waitTimedOut?"yes":"no");
                if(result.waitTimedOut) {
                    std::lock_guard lock(mutex); ++feedback.completedAfterWait;
                }
            }
            std::lock_guard lock(mutex);
            ++feedback.sent;
            feedback.lastSentNs=NativeBridge::monotonicNs();
        } catch(...) {
            std::lock_guard lock(mutex);
            ++feedback.dropped;
            throw;
        }
    }
#endif
    void run(std::stop_token stop) {
#ifdef _WIN32
        try {
            if(!feedbackWake.value) throw QStringLiteral("Could not allocate a Titan feedback event.");
            const auto path=findTitan();
            // Exclusive report ownership prevents a competing Gtuner/Helios
            // session from changing subscriptions underneath this monitor.
            Handle device{CreateFileW(path.c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_EXISTING,FILE_FLAG_OVERLAPPED,nullptr)};
            if(device.value==INVALID_HANDLE_VALUE) throw QStringLiteral("Titan Two is busy or unavailable. Close Gtuner or Helios, then reconnect.");
            if(stop.stop_requested()) return;
            if(!HidD_FlushQueue(device.value)) throw QStringLiteral("Could not clear the Titan input queue.");
            // Captured Gtuner startup's read-only device-information query.
            // The response contains firmware/version and device identity.
            GcvHidReport deviceInformation{};
            deviceInformation[1]=0x01;
            if(!writeReport(device.value,deviceInformation,500))
                throw QStringLiteral("Titan Two device-information query failed.");
            if(!monitorCommand(device.value,true)) throw QStringLiteral("Titan Two did not accept the monitor subscription.");
            struct Subscription { HANDLE device; ~Subscription(){monitorCommand(device,false);} } subscription{device.value};
            struct FeedbackSession { Impl* owner; ~FeedbackSession(){owner->endFeedbackSession();} } session{this};
            { std::lock_guard lock(mutex); feedbackReady=!stop.stop_requested(); }
            Handle event{CreateEventW(nullptr,TRUE,FALSE,nullptr)};
            if(!event.value) throw QStringLiteral("Could not allocate a Titan read event.");
            NativeInputDecoder decoder;
            NativeInputDecoder outputDecoder(MonitorStream::Output);
            // Opt-in evidence for unexpected manual stops. Record only physical
            // face-button transitions, including the original Q16.16 values;
            // never add another USB owner or log on the normal transport path.
            QFile buttonTrace;
            const auto traceRoot=qEnvironmentVariable("APOLLO_SWING_DIAGNOSTICS");
            const auto traceStart=NativeBridge::monotonicNs();
            if(!traceRoot.isEmpty() && QDir().mkpath(traceRoot)) {
                buttonTrace.setFileName(QDir(traceRoot).filePath(QString("buttons-%1.jsonl").arg(traceStart)));
                (void)buttonTrace.open(QIODevice::WriteOnly|QIODevice::NewOnly);
            }
            std::array<std::uint8_t,172> traceInput{};
            unsigned traceButtons=~0u;
            GcvProbeAckDecoder ackDecoder;
            auto previousRead=nowNs();
            while(!stop.stop_requested()) {
                sendPendingFeedback(device.value,stop);
                if(stop.stop_requested()) break;
                processSlotRead(device.value);
                std::array<std::uint8_t,65> report{};
                OVERLAPPED operation{}; operation.hEvent=event.value; ResetEvent(event.value);
                PendingIo pendingRead{device.value,operation};
                DWORD received{};
                if(!ReadFile(device.value,report.data(),static_cast<DWORD>(report.size()),&received,&operation)) {
                    const auto readError=GetLastError();
                    if(readError!=ERROR_IO_PENDING) throw QString("Titan USB read failed (Windows error %1).").arg(readError);
                    pendingRead.active=true;
                    const HANDLE events[]{event.value,feedbackWake.value};
                    while(!stop.stop_requested()) {
                        const auto waitResult=WaitForMultipleObjects(2,events,FALSE,slotWaitMs());
                        if(stop.stop_requested()) break;
                        if(waitResult==WAIT_OBJECT_0) break;
                        if(waitResult!=WAIT_OBJECT_0+1 && waitResult!=WAIT_TIMEOUT)
                            throw QString("Titan USB read wait failed (Windows error %1).").arg(GetLastError());
                        sendPendingFeedback(device.value,stop);
                        if(!stop.stop_requested()) processSlotRead(device.value);
                    }
                    if(stop.stop_requested()) break;
                    if(!pendingRead.finish(received))
                        throw QString("Titan USB read completion failed (Windows error %1).").arg(GetLastError());
                }
                const auto timestamp=nowNs();
                const auto preciseTimestamp=NativeBridge::monotonicNs();
                if(timestamp<previousRead || timestamp-previousRead>250'000'000) {
                    decoder.reset(); outputDecoder.reset(); ackDecoder.reset();
                    { std::lock_guard lock(mutex); activeScript.reset(); clearPendingLocked(); }
                    HidD_FlushQueue(device.value); previousRead=timestamp; continue;
                }
                previousRead=timestamp;
                if(received!=65 || report[0]!=0) {
                    decoder.reset(); outputDecoder.reset(); ackDecoder.reset();
                    { std::lock_guard lock(mutex); activeScript.reset(); clearPendingLocked(); }
                    continue;
                }
                const auto usbReport=std::span(report).subspan(1);
                if(buttonTrace.isOpen() && usbReport[0]==0x13 && usbReport[1]==0 && usbReport[2]==172 && usbReport[3]<3) {
                    const unsigned offset=unsigned(usbReport[3])*60;
                    std::copy_n(usbReport.begin()+4,std::min<unsigned>(60,172-offset),traceInput.begin()+offset);
                }
                if(usbReport[0]==0x03) {
                    std::lock_guard lock(mutex);
                    if(slotRead.pending && !slotReadQueued && preciseTimestamp < slotDeadlineNs) {
                        if(auto directory=slotDecoder.accept(usbReport,preciseTimestamp)) {
                            slotRead.directory=std::move(directory); slotRead.pending=false; slotDeadlineNs=0;
                            slotRead.receivedNs=preciseTimestamp; ++slotRead.revision;
                            slotRead.detail=QStringLiteral("Memory slots read directly from Titan Two.");
                        }
                    }
                }
                if(usbReport[0]==0x11) {
                    // Clear the old identity even when the new runtime report
                    // is unsupported. A slot change also cancels queued intent.
                    const auto metadata=parseActiveScriptMetadata(usbReport);
                    std::lock_guard lock(mutex);
                    activeScript=metadata; clearPendingLocked();
                    if(slotRead.activationPending && !activationQueued && metadata &&
                        slotRead.directory &&
                        matchesInstalledScript(*metadata,(*slotRead.directory)[slotRead.requestedSlot-1]) &&
                        preciseTimestamp<activationDeadlineNs) {
                        slotRead.activationPending=false; ++slotRead.revision;
                        slotRead.activationDetail=QString("Slot %1 is active.").arg(metadata->slot);
                    }
                }
                if(auto ack=ackDecoder.accept(usbReport,NativeBridge::monotonicNs())) {
                    std::lock_guard lock(mutex);
                    feedback.lastAck=*ack;
                }
                if(auto output=outputDecoder.accept(usbReport,timestamp)) {
                    std::lock_guard lock(mutex);
                    current.output=*output;
                }
                if(auto state=decoder.accept(usbReport,timestamp)) {
                    if(buttonTrace.isOpen()) {
                        if(preciseTimestamp-traceStart>240'000'000'000ULL || buttonTrace.size()>1024*1024) buttonTrace.close();
                        else if((state->buttons&15u)!=traceButtons) {
                            traceButtons=state->buttons&15u;
                            QJsonArray values;
                            for(unsigned i=0;i<25;++i) {
                                const auto* p=traceInput.data()+4*i;
                                const auto word=(std::uint32_t{p[0]}<<24)|(std::uint32_t{p[1]}<<16)|(std::uint32_t{p[2]}<<8)|p[3];
                                values.append(std::bit_cast<std::int32_t>(word)/65536.0);
                            }
                            const QJsonObject row{{"observed_ns",qint64(preciseTimestamp)},{"input_buttons",int(state->buttons)},
                                {"face_buttons",int(traceButtons)},{"values",values},
                                {"payload",QString::fromLatin1(QByteArray(reinterpret_cast<const char*>(traceInput.data()),172).toHex())}};
                            buttonTrace.write(QJsonDocument(row).toJson(QJsonDocument::Compact)+'\n');buttonTrace.flush();
                        }
                    }
                    std::lock_guard lock(mutex);
                    controllerInput.update(*state,preciseTimestamp);
                    aimInput.update(*state,preciseTimestamp);
                    if(!firstFrameNs) firstFrameNs=timestamp;
                    current.state=State::Connected; current.receiverActive=true; current.connected=true;
                    current.hasControllerData=true; current.input=*state; current.sequence=state->sequence;
                    current.lastFrameTimestampNs=timestamp; current.detail=QStringLiteral("Direct Titan Two HID monitoring.");
                }
            }
        } catch(const QString& error) { if(!stop.stop_requested()) fail(error); }
          catch(...) { if(!stop.stop_requested()) fail(QStringLiteral("The native Titan monitor stopped unexpectedly.")); }
#else
        (void)stop; fail(QStringLiteral("Direct Titan monitoring currently requires Windows."));
#endif
    }
};
NativeBridge::NativeBridge():impl_(std::make_unique<Impl>()) {}
NativeBridge::~NativeBridge(){disconnect();}
void NativeBridge::connect() {
    disconnect();
    { std::lock_guard lock(impl_->mutex); impl_->current.receiverActive=true; impl_->current.state=State::Waiting;
      impl_->current.detail=QStringLiteral("Opening the Titan Two PROG interface."); impl_->firstFrameNs=0; }
    impl_->worker=std::jthread([this](std::stop_token stop){impl_->run(stop);});
}
void NativeBridge::disconnect() {
    { std::lock_guard lock(impl_->mutex); impl_->feedbackReady=false; impl_->clearPendingLocked(); impl_->activeScript.reset();
      impl_->clearSlotsLocked(QStringLiteral("Connect Titan to read memory slots.")); }
    if(impl_->worker.joinable()){impl_->worker.request_stop();impl_->wake();impl_->worker.join();}
    std::lock_guard lock(impl_->mutex);impl_->current={};impl_->firstFrameNs=0;impl_->controllerInput.clear();impl_->aimInput.clear();
}
AimHold NativeBridge::aimHold(unsigned button) const {
    std::lock_guard lock(impl_->mutex);
    if(!impl_->feedbackReady) return {};
    return impl_->aimInput.snapshot(button,monotonicNs());
}
bool NativeBridge::submitFeedback(std::span<const std::uint8_t> payload, std::uint64_t expiresAtNs,
                                  std::optional<ActiveScriptMetadata> expectedScript,
                                  std::optional<std::uint64_t> expectedPressGeneration,
                                  std::optional<AimHold> expectedAimHold, std::optional<AimHold> expectedRecoilHold) {
    auto reports=buildGcvReports(payload);
    const auto timestamp=monotonicNs();
    {
        std::lock_guard lock(impl_->mutex);
        if(!reports || !timestamp || expiresAtNs<=timestamp || !impl_->feedbackReady || impl_->slotRead.activationPending || !impl_->scriptMatchesLocked(expectedScript) ||
           !impl_->pressMatchesLocked(expectedPressGeneration,timestamp) || !impl_->aimMatchesLocked(expectedAimHold,timestamp) ||
           !impl_->aimMatchesLocked(expectedRecoilHold,timestamp)) {
            ++impl_->feedback.dropped;
            return false;
        }
        if(impl_->pendingFeedback) ++impl_->feedback.dropped;
        impl_->pendingFeedback=Impl::Feedback{std::move(*reports),expiresAtNs,impl_->feedbackGeneration,std::move(expectedScript),expectedPressGeneration,expectedAimHold,expectedRecoilHold};
        ++impl_->feedback.queued;
    }
    impl_->wake();
    return true;
}
void NativeBridge::clearFeedback() {
    { std::lock_guard lock(impl_->mutex); impl_->clearPendingLocked(); }
    impl_->wake();
}
NativeFeedbackStatus NativeBridge::feedbackStatus() const {
    std::lock_guard lock(impl_->mutex);
    return impl_->feedback;
}
NativeControllerInput NativeBridge::controllerInput() const {
    std::lock_guard lock(impl_->mutex);
    return impl_->controllerInput.snapshot(monotonicNs());
}
bool NativeBridge::requestSlots() {
    {
        std::lock_guard lock(impl_->mutex);
        if(!impl_->feedbackReady || impl_->slotRead.activationPending) return false;
        if(impl_->slotRead.pending) return true;
        // Keep the last verified directory visible during a read. Its original
        // receivedNs is unchanged: a refresh cannot extend activation eligibility.
        ++impl_->slotRead.revision;
        impl_->slotRead.detail=impl_->slotRead.directory
            ? QStringLiteral("Updating memory slots from Titan Two...")
            : QStringLiteral("Reading memory slots directly from Titan Two...");
        impl_->slotRead.activationDetail.clear(); impl_->slotRead.requestedSlot=0;
        impl_->slotDeadlineNs=0; impl_->slotDecoder.reset();
        impl_->slotRead.pending=true; impl_->slotReadQueued=true;
    }
    impl_->wake();
    return true;
}
bool NativeBridge::activateSlot(int slot) {
    {
        std::lock_guard lock(impl_->mutex);
        const auto now=monotonicNs();
        if(slot<1 || slot>9 || !impl_->feedbackReady || impl_->slotRead.pending || impl_->slotRead.activationPending ||
            !impl_->slotRead.directory || !impl_->slotRead.receivedNs || now<impl_->slotRead.receivedNs ||
            now-impl_->slotRead.receivedNs>=60'000'000'000ULL || !(*impl_->slotRead.directory)[slot-1].hasScript ||
            !impl_->controllerInput.snapshot(now).connected) return false;
        impl_->clearPendingLocked();
        impl_->slotRead.activationPending=true; impl_->slotRead.requestedSlot=slot;
        impl_->slotRead.activationDetail=QString("Switching Titan to slot %1...").arg(slot);
        ++impl_->slotRead.revision; impl_->activationQueued=true;
        impl_->activationDeadlineNs=now+2'000'000'000ULL;
    }
    impl_->wake(); return true;
}

NativeSlotStatus NativeBridge::slotStatus() const {
    std::lock_guard lock(impl_->mutex);
    const auto timestamp=monotonicNs();
    if(impl_->slotRead.directory && (timestamp < impl_->slotRead.receivedNs || timestamp-impl_->slotRead.receivedNs >= 60'000'000'000ULL))
        impl_->clearSlotsLocked(QStringLiteral("Slot list expired. Refresh slots."));
    auto result=impl_->slotRead;
    result.connected=impl_->feedbackReady;
    if(!result.connected) { result.directory.reset(); result.pending=false; }
    return result;
}
std::optional<ActiveScriptMetadata> NativeBridge::activeScript() const {
    std::lock_guard lock(impl_->mutex);
    if(!impl_->current.hasControllerData || !impl_->feedbackReady) return {};
    const auto timestamp=nowNs();
    if(timestamp<impl_->current.lastFrameTimestampNs || timestamp-impl_->current.lastFrameTimestampNs>250'000'000) {
        impl_->activeScript.reset();
        impl_->clearPendingLocked();
        return {};
    }
    return impl_->activeScript;
}
std::uint64_t NativeBridge::monotonicNs() noexcept {
#ifdef _WIN32
    static const std::uint64_t frequency=[] {
        LARGE_INTEGER value{};
        if(!QueryPerformanceFrequency(&value) || value.QuadPart<=0 ||
           value.QuadPart>std::numeric_limits<std::int64_t>::max()/1'000'000'000LL)
            return std::uint64_t{0};
        return static_cast<std::uint64_t>(value.QuadPart);
    }();
    LARGE_INTEGER value{};
    if(!frequency || !QueryPerformanceCounter(&value) || value.QuadPart<0) return 0;
    const auto ticks=static_cast<std::uint64_t>(value.QuadPart);
    const auto seconds=ticks/frequency;
    constexpr auto maximum=static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
    if(seconds>maximum/1'000'000'000ULL) return 0;
    const auto whole=seconds*1'000'000'000ULL;
    const auto fraction=(ticks%frequency)*1'000'000'000ULL/frequency;
    return fraction<=maximum-whole ? whole+fraction : 0;
#else
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
#endif
}
Status NativeBridge::status() const {
    std::lock_guard lock(impl_->mutex);auto result=impl_->current;
    const auto timestamp=nowNs();
    if(result.output.connected && (timestamp<result.output.timestampNs || timestamp-result.output.timestampNs>75'000'000)) result.output={};
    if(result.hasControllerData && (timestamp<result.lastFrameTimestampNs || timestamp-result.lastFrameTimestampNs>250'000'000)) {
        result.state=State::Stale;result.connected=false;result.hasControllerData=false;result.input={};result.output={};
        result.detail=QStringLiteral("The direct Titan controller stream has paused.");
    }
    return result;
}
double NativeBridge::receivedHz() const {
    std::lock_guard lock(impl_->mutex);
    const auto& current=impl_->current;
    return current.sequence>1 && current.lastFrameTimestampNs>impl_->firstFrameNs ?
        (current.sequence-1)*1e9/(current.lastFrameTimestampNs-impl_->firstFrameNs):0.0;
}
} // namespace apollo::titan
