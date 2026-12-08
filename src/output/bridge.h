#pragma once
#include "remote/bridge.h"
#include "cv/python_module.h"

namespace apollo::output {
inline remote::Profile remoteScriptProfile(const QString& path) {
    const auto name=cv::pythonSourceName(path);
    return name=="mlb_auto_swing.py"?remote::Profile::Swing:
        name=="aim_engine.py"?remote::Profile::Aim:
        name=="green_meter.py"?remote::Profile::Green:remote::Profile::None;
}
// Keeps output ownership explicit. Remote receiver metadata describes the
// compiled PC receiver selected below, never a discovered Titan memory slot.
class Bridge final {
public:
    bool remoteSelected()const{return remoteSelected_;}
    void configureRemote(bool selected,remote::Configuration c){disconnect();remoteSelected_=selected;configuration_=std::move(c);}
    const remote::Configuration& remoteConfiguration()const{return configuration_;}
    bool selectRemoteScript(const QString& path){
        profile_=remoteScriptProfile(path);
        remote_.setProfile(profile_);return profile_!=remote::Profile::None;
    }
    void connect(){if(remoteSelected_)remote_.connect(configuration_);else titan_.connect();}
    void disconnect(){titan_.disconnect();remote_.disconnect();}
    titan::Status status()const{return remoteSelected_?remote_.status():titan_.status();}
    titan::NativeControllerInput controllerInput()const{return remoteSelected_?remote_.controllerInput():titan_.controllerInput();}
    titan::AimHold aimHold(unsigned b)const{return remoteSelected_?remote_.aimHold(b):titan_.aimHold(b);}
    double receivedHz()const{return remoteSelected_?0:titan_.receivedHz();}
    void clearFeedback(){if(remoteSelected_)remote_.cancel();else titan_.clearFeedback();}
    bool tapRemoteCross(){return remoteSelected_&&remote_.tapCross();}
    void cancelRemoteCross(){if(remoteSelected_)remote_.cancelCross();}
    void suspendSwingFeedback(){if(remoteSelected_)remote_.suspendSwing();else titan_.clearFeedback();}
    titan::NativeFeedbackStatus feedbackStatus()const{return remoteSelected_?remote_.feedbackStatus():titan_.feedbackStatus();}
    std::optional<titan::ActiveScriptMetadata> activeScript()const{
        if(!remoteSelected_)return titan_.activeScript();
        if(!remote_.status().hasControllerData||profile_==remote::Profile::None)return {};
        return titan::ActiveScriptMetadata{1,profile_==remote::Profile::Swing?"Apollo Auto Swing":profile_==remote::Profile::Aim?"Apollo Aim Engine":"Apollo Green Meter",1,static_cast<std::uint8_t>(profile_==remote::Profile::Green?0:4),"Apollo"};
    }
    bool submitFeedback(std::span<const std::uint8_t> bytes,std::uint64_t expiry,
        std::optional<titan::ActiveScriptMetadata> expected={},std::optional<std::uint64_t> press={},
        std::optional<titan::AimHold> aim={},std::optional<titan::AimHold> recoil={}){
        if(!remoteSelected_)return titan_.submitFeedback(bytes,expiry,expected,press,aim,recoil);
        if(!expected||activeScript()!=expected)return false;
        return remote_.submit(bytes,expiry,press,aim,recoil);
    }
    bool requestSlots(){return !remoteSelected_&&titan_.requestSlots();}
    bool activateSlot(int n){return !remoteSelected_&&titan_.activateSlot(n);}
    titan::NativeSlotStatus slotStatus()const{
        if(!remoteSelected_)return titan_.slotStatus();
        titan::NativeSlotStatus s;s.detail="Remote Play uses the PC receiver. Titan memory slots are unavailable.";return s;
    }
    static std::uint64_t monotonicNs(){return titan::NativeBridge::monotonicNs();}
private:
    titan::NativeBridge titan_;
    remote::Bridge remote_;
    bool remoteSelected_{};
    remote::Profile profile_{remote::Profile::None};
    remote::Configuration configuration_;
};
}
