#pragma once
#include "replay.h"

namespace apollo::practice {
// R2 / RT is an analog trigger. Hysteresis prevents chatter near its threshold.
class ConfirmationTrigger {
    bool pressed_{};
public:
    static bool valid(double value){return std::isfinite(value)&&value>=0&&value<=1;}
    bool update(double value){
        if(!valid(value)){pressed_=false;return false;}
        if(value>=.55)pressed_=true;
        else if(value<=.20)pressed_=false;
        return pressed_;
    }
};
struct AssistInput {
    quint64 now{}, inputNs{}, capturedNs{}, guideNs{};
    bool connected{}, confirm{}, cancel{}, freshProfile{};
    double lx{},ly{},rx{},ry{};
    bool guideVisible{};
};
struct AssistStep {
    PitchStep output;
    bool resetReader{}, freezeReader{}, locked{}, finished{}, completed{};
};

// One deliberate button edge owns exactly one aim/read/throw cycle. Hardware
// reports remain physical input; replayed output must never re-enter this class.
class AssistedPitch {
public:
    enum class Phase { Off, Ready, Reading, Pitching, WaitForNextPitch };
    explicit AssistedPitch(PreviewPitch& engine):engine_(engine){}
    Phase phase()const{return phase_;}
    bool readyForIntent()const{return phase_==Phase::Ready&&released_&&warm_>=12;}
    bool running()const{return phase_==Phase::Reading||phase_==Phase::Pitching;}
    double lockedX()const{return x_;} double lockedY()const{return y_;}
    void enable(bool on){
        engine_.stop("Assisted mode changed.");engine_.clearLockedAim();
        phase_=on?Phase::Ready:Phase::Off;released_=false;previousButton_=false;
        warm_=0;previousTick_=0;guideGone_=false;
    }
    AssistStep cancel(const QString& reason){
        const bool wasRunning=running();auto out=engine_.stop(reason);engine_.clearLockedAim();
        if(phase_!=Phase::Off)phase_=Phase::Ready;
        released_=false;warm_=0;previousTick_=0;
        return {out,wasRunning,false,false,wasRunning,false};
    }
    AssistStep tick(const AssistInput& in){
        if(phase_==Phase::Off)return {};
        const bool edge=in.confirm&&!previousButton_;previousButton_=in.confirm;
        const bool stalled=previousTick_&&(in.now<=previousTick_||in.now-previousTick_>75'000'000);
        previousTick_=in.now;
        const auto fresh=[&](quint64 at,quint64 age){return at&&at<=in.now&&in.now-at<age;};
        const bool inputFresh=in.connected&&fresh(in.inputNs,75'000'000);
        const bool videoFresh=fresh(in.capturedNs,100'000'000);
        const bool guideFresh=fresh(in.guideNs,300'000'000);
        const bool finite=std::isfinite(in.lx)&&std::isfinite(in.ly)&&std::isfinite(in.rx)&&std::isfinite(in.ry)&&
            std::abs(in.lx)<=1&&std::abs(in.ly)<=1&&std::abs(in.rx)<=1&&std::abs(in.ry)<=1;
        const bool override=in.cancel||!finite||std::abs(in.rx)>.25||std::abs(in.ry)>.25;
        if(!inputFresh||!videoFresh||override||(running()&&stalled))return cancel("Assisted pitch stopped: input, capture or controller override.");
        if(phase_==Phase::WaitForNextPitch){
            if(!guideFresh)guideGone_=true;
            if(guideGone_&&guideFresh){phase_=Phase::Ready;released_=false;warm_=0;}
            return {{},false,false,false,false,false};
        }
        if(phase_==Phase::Ready){
            if(!guideFresh||!in.guideVisible){released_=false;warm_=0;return {engine_.stop("Select a pitch in the game; R2 / RT keeps its normal menu action.")};}
            if(!in.confirm)released_=true;
            if(warm_<12){++warm_;return {engine_.assistReady(warm_<=3)};}
            if(!(edge&&released_))return {engine_.assistReady(false)};
            released_=false;x_=in.lx;y_=in.ly;lockedAt_=in.now;leftReleased_=std::hypot(x_,y_)<.15;
            QString error;engine_.configure({},error);phase_=Phase::Reading;
            return {engine_.beginLockedAim(x_,y_),true,false,true,false,false};
        }
        if(!guideFresh)return cancel("Pitch preview disappeared; aim released.");
        if(edge)return cancel("Cancelled with R2 / RT; aim released.");
        if(std::hypot(in.lx,in.ly)<.15)leftReleased_=true;
        bool moved=false;
        if(leftReleased_)moved=std::hypot(in.lx,in.ly)>.25;
        else {
            // Returning the stick to centre is expected after locking. A new
            // direction or larger deflection takes manual control back.
            const double rr=x_*x_+y_*y_;
            const double along=rr>.001?(in.lx*x_+in.ly*y_)/rr:0;
            const double across=rr>.001?std::abs(in.lx*y_-in.ly*x_)/std::sqrt(rr):0;
            moved=along<-.15||along>1.2||across>.18;
        }
        if(moved)return cancel("Manual aim override; locked pitch cancelled.");
        if(phase_==Phase::Reading){
            if(in.now-lockedAt_>=29'000'000'000)return cancel("Could not read one clear route within 29 seconds; aim released.");
            if(!in.freshProfile||!engine_.configured())return {engine_.holdLockedAim()};
            // The demonstration is a preview, not the actual pitch clock.
            // Fresh post-lock validation lets the real gesture start now.
            engine_.preparedAim();auto out=engine_.step(in.now,true,true,true,false,false);
            if(!out.active)return cancel(out.status);
            phase_=Phase::Pitching;return {out,false,true,false,false,false};
        }
        auto out=engine_.step(in.now,true,true,false,false);
        if(out.packet.isEmpty()||out.packet[5]==8)return cancel(out.status);
        if(!out.active){
            engine_.clearLockedAim();phase_=Phase::WaitForNextPitch;guideGone_=false;released_=false;
            out.status="Pitch complete. Choose the next pitch, aim, then press R2 / RT again.";
            return {out,true,false,false,true,true};
        }
        return {out};
    }
private:
    PreviewPitch& engine_;
    Phase phase_{Phase::Off};
    quint64 previousTick_{},lockedAt_{};
    double x_{},y_{};
    int warm_{};
    bool released_{},previousButton_{},leftReleased_{},guideGone_{};
};
}
