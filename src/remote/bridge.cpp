#include "bridge.h"
#include "control.h"
#include "credential_store.h"
#include "script_output.h"
#include <QStandardPaths>
#include <atomic>
#include <mutex>
#include <thread>

namespace apollo::remote {
namespace {std::uint64_t nowNs(){return titan::NativeBridge::monotonicNs();}}
struct Bridge::Impl {
    mutable std::mutex mutex;std::thread worker;std::atomic_bool stop{};
    titan::Status current;ScriptOutput output;Profile profile{Profile::None};std::uint64_t lastSeen{};
    bool fresh(std::uint64_t now) const {return lastSeen && now>=lastSeen && now-lastSeen<75'000'000 && output.input(now).connected;}
    void run(Configuration config) {
        try {
            QString error;QByteArray record;
            const auto directory=QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)+"/ApolloNativeRemotePlay/pairings";
            if(config.pairingId.isNull() || !CredentialStore(directory).load(config.pairingId,record,error))
                throw QString("Select a saved Apollo PS5 pairing in Connection settings. ")+error;
            const auto credentials=decodeCredentials(record);record.fill('\0');record.clear();
            if(!credentials) throw QString("The saved PS5 pairing could not be validated. Pair it again locally.");
            const auto result=probeControl(*credentials,stop,[this](const QString& status){
                std::lock_guard lock(mutex);if(!fresh(nowNs())) current.detail=status;
            },true,true,true,[this](const core::ControllerState& physical,quint64 age,const ControllerSend& send) {
                std::lock_guard lock(mutex);const auto now=nowNs();
                if(stop) return send(core::ControllerState{});
                const auto received=age<75'000'000 && now>age?now-age:0;
                auto input=physical;input.timestampNs=received;
                output.physical(input,received,now);
                const auto calculated=output.tick(now);
                if(!send(calculated)) return false;
                lastSeen=now;current.input=input;current.output=calculated;
                current.sequence=input.sequence;current.lastFrameTimestampNs=titan::monotonicTimestampMs()*1'000'000;
                current.detail=received?"PS5 connected through Apollo. USB DualSense input; use your TV or capture card.":"USB controller reports are stale. Release controls and check the cable.";
                return true;
            });
            std::lock_guard lock(mutex);
            if(!stop && !result.accepted) {current.state=titan::State::Fault;current.detail=result.error;}
        } catch(const QString& error) {std::lock_guard lock(mutex);current.state=titan::State::Fault;current.detail=error;}
        catch(...) {std::lock_guard lock(mutex);current.state=titan::State::Fault;current.detail="Remote Play stopped unexpectedly. Reconnect to continue.";}
        std::lock_guard lock(mutex);output.disconnected();lastSeen=0;current.receiverActive=false;current.input={};current.output={};
    }
};
Bridge::Bridge():impl_(std::make_unique<Impl>()){}
Bridge::~Bridge(){disconnect();}
void Bridge::connect(Configuration configuration) {
    disconnect();
    {std::lock_guard lock(impl_->mutex);impl_->current={};impl_->current.state=titan::State::Waiting;impl_->current.receiverActive=true;
        impl_->current.detail="Connecting to the saved PS5 using Apollo's native Remote Play transport...";impl_->stop=false;}
    impl_->worker=std::thread([this,configuration]{impl_->run(configuration);});
}
void Bridge::disconnect() {
    impl_->stop=true;if(impl_->worker.joinable()) impl_->worker.join();
    std::lock_guard lock(impl_->mutex);impl_->output.disconnected();impl_->lastSeen=0;impl_->current={};
    impl_->current.detail="Remote Play disconnected. Press Connect to start your saved PS5 session.";
}
void Bridge::setProfile(Profile profile) {std::lock_guard lock(impl_->mutex);impl_->profile=profile;impl_->output.setProfile(profile);}
void Bridge::cancel() {std::lock_guard lock(impl_->mutex);impl_->output.cancel();}
bool Bridge::tapCross() {
    std::lock_guard lock(impl_->mutex);
    const auto now=nowNs();
    return impl_->fresh(now) && impl_->output.tapCross(now);
}
void Bridge::cancelCross() {std::lock_guard lock(impl_->mutex);impl_->output.cancelCross();}
void Bridge::suspendSwing() {std::lock_guard lock(impl_->mutex);impl_->output.suspendSwing();}
titan::Status Bridge::status() const {
    std::lock_guard lock(impl_->mutex);auto current=impl_->current;
    current.connected=current.hasControllerData=impl_->fresh(nowNs());current.helperConnected=current.connected;
    if(current.connected) current.state=titan::State::Connected;
    else if(impl_->lastSeen && current.receiverActive) {current.state=titan::State::Stale;current.input={};current.output={};}
    return current;
}
titan::NativeControllerInput Bridge::controllerInput() const {std::lock_guard lock(impl_->mutex);return impl_->fresh(nowNs())?impl_->output.input(nowNs()):titan::NativeControllerInput{};}
titan::AimHold Bridge::aimHold(unsigned button) const {std::lock_guard lock(impl_->mutex);return impl_->fresh(nowNs())?impl_->output.hold(button,nowNs()):titan::AimHold{};}
titan::NativeFeedbackStatus Bridge::feedbackStatus() const {std::lock_guard lock(impl_->mutex);return impl_->output.feedback();}
bool Bridge::submit(std::span<const std::uint8_t> bytes,std::uint64_t expiry,std::optional<std::uint64_t> press,
    std::optional<titan::AimHold> aim,std::optional<titan::AimHold> recoil) {
    std::lock_guard lock(impl_->mutex);const auto now=nowNs();
    return impl_->fresh(now) && impl_->output.submit(bytes,expiry,now,press,aim,recoil);
}
}
