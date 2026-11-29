#pragma once
#include <QString>
#include <functional>

namespace apollo::app {
struct VisionPreparation {
    enum State { Ready, Pending, Failed } state{Ready};
    QString detail;
    int startupPercent{40}; // Capture is ready when script preparation starts.
};

// One explicit start may connect an already paired console once. It never pairs,
// changes transport, or retries a failed connection without another user start.
class RemoteVisionStart final {
public:
    VisionPreparation prepare(bool paired,bool connected,bool connecting,const QString& error,
                              qint64 now,const std::function<void()>& connect) {
        if(!paired)return {VisionPreparation::Failed,"Set up PS5 pairing in Connection, then press Start vision."};
        if(connected){cancel();return {};}
        if(!pending_){
            pending_=true;started_=now;ownsConnection_=!connecting;
            if(ownsConnection_)connect();
            return {VisionPreparation::Pending,"Connecting PS5 Remote Play..."};
        }
        if(!error.isEmpty())return {VisionPreparation::Failed,error};
        if(now<started_ || now-started_>30000)return {VisionPreparation::Failed,"Remote Play startup timed out. Check the PS5 and USB controller, then retry Start vision."};
        return {VisionPreparation::Pending,"Waiting for Remote Play and the USB controller..."};
    }
    bool cancel(){const bool owned=pending_&&ownsConnection_;pending_=false;ownsConnection_=false;return owned;}
private:
    bool pending_{},ownsConnection_{};
    qint64 started_{};
};
}
