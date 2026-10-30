#pragma once
// Private laboratory replay. Never linked into the customer application.
#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QString>
#include <algorithm>
#include <cmath>
#include <vector>

namespace apollo::practice {
struct PitchPoint { double ms{},x{},y{}; };
struct PitchStep { QByteArray packet; QString status; bool active{}; double x{},y{}; };
class PreviewPitch {
    std::vector<PitchPoint> points_;
    quint32 session_{QRandomGenerator::system()->generate()|1u},sequence_{},action_{};
    quint64 captured_{},frame_{},previous_{},started_{};
    bool active_{},released_{},neutral_{},menuPressed_{};
    int warm_{};
    double releaseMs_{-1},targetX_{},targetY_{},observedX_{},observedY_{};
    bool targetValid_{};
    int menuButton_{1};
    double aimX_{},aimY_{};
    bool lockedAim_{};
    PitchStep packet(int flags,double x,double y,const QString& why,int button=0) {
        if(sequence_==UINT32_MAX)return {{},"Reopen the preview to reset its session."};
        QByteArray b(32,0);
        auto put=[&](int at,int n,quint32 value){while(n--){b[at+n]=char(value);value>>=8;}};
        if(flags==1&&(lockedAim_||aimX_||aimY_))flags=5;
        put(0,4,0x4150504c);b[4]=5;b[5]=char(flags);put(6,2,32);
        put(8,4,session_);put(12,4,++sequence_);put(16,4,flags==1||flags==2||flags==4||flags==5?action_:0);put(20,2,80);
        if(flags==1||flags==5){b[22]=char(std::lround(100+100*x));b[23]=char(std::lround(100+100*y));}
        if(flags==4||flags==5){b[24]=char(std::lround(100+100*aimX_));b[25]=char(std::lround(100+100*aimY_));}
        if(flags==2)b[26]=char(button);
        quint32 sum{};for(int i=0;i<30;++i)sum+=quint8(b[i]);put(30,2,sum);
        return {b,why,flags==1||flags==5,x,y};
    }
public:
    bool active()const{return active_;}
    bool configured()const{return !points_.empty();}
    bool neutralFresh(quint64 now)const{return neutral_&&captured_&&captured_<=now&&now-captured_<100'000'000;}
    PitchStep menuPacket(bool pressed,int button=1){
        if(active_)return stop("Cannot select a pitch during a gesture.");
        if(button<1||button>5)return stop("Unsupported pitch selection button.");
        if(pressed&&menuPressed_&&button!=menuButton_)return stop("Release the selection button before changing it.");
        if(pressed&&!menuPressed_){if(action_==UINT32_MAX)return stop("Reopen the preview to reset actions.");++action_;}
        menuPressed_=pressed;menuButton_=button;return packet(pressed?2:0,0,0,"Selecting a pitch for this explicit test.",button);
    }
    PitchStep aimPacket(bool pressed,double x,double y){
        if(active_||!std::isfinite(x)||!std::isfinite(y)||std::abs(x)>.6||std::abs(y)>.6)return stop("Invalid bounded practice aim.");
        if(pressed&&!menuPressed_){if(action_==UINT32_MAX)return stop("Reopen the preview to reset actions.");++action_;}
        aimX_=pressed?x:0;aimY_=pressed?y:0;
        menuPressed_=pressed;return packet(pressed?4:0,0,0,"Holding the practice aim; right stick is neutral.");
    }
    bool testAim(double x,double y){if(!std::isfinite(x)||!std::isfinite(y)||std::abs(x)>.6||std::abs(y)>.6)return false;aimX_=x;aimY_=y;return true;}
    PitchStep assistReady(bool handshake){return packet(handshake?0:16,0,0,"Aim with the left stick, then press R2 / RT to lock and pitch.");}
    PitchStep beginLockedAim(double x,double y){
        if(active_||!std::isfinite(x)||!std::isfinite(y)||std::abs(x)>1||std::abs(y)>1||action_==UINT32_MAX)return stop("Invalid aim lock.");
        ++action_;aimX_=x;aimY_=y;lockedAim_=true;menuPressed_=false;
        return holdLockedAim();
    }
    PitchStep holdLockedAim(){return packet(4,0,0,"Aim locked. You can let go. Checking the learned motion and live target...");}
    void clearLockedAim(){aimX_=aimY_=0;lockedAim_=false;menuPressed_=false;}
    void preparedAim(){warm_=3;released_=true;previous_=0;menuPressed_=false;}
    PitchStep stop(const QString& why){active_=released_=false;warm_=0;previous_=0;return packet(8,0,0,why);}
    bool configure(const QJsonObject& p,QString& error) {
        stop("Profile changed.");points_.clear();captured_=frame_=previous_=0;releaseMs_=-1;targetValid_=false;
        const auto fail=[&]{points_.clear();error="A complete bounded observed route is required.";return false;};
        const auto rows=p["points"].toArray();
        if(p["schema"]!=1||(p["loops"]!=1&&p["loops"]!=2)||p["source"]!="observed-preview"||rows.size()<30||rows.size()>600)return fail();
        for(const auto& row:rows){
            const auto a=row.toArray();if(a.size()!=3)return fail();
            for(const auto& v:a)if(!v.isDouble()||!std::isfinite(v.toDouble()))return fail();
            PitchPoint point{a[0].toDouble(),a[1].toDouble(),a[2].toDouble()};
            if(point.ms<0||point.ms>5000||std::abs(point.x)>1||std::abs(point.y)>1)return fail();
            if(!points_.empty()&&(point.ms<=points_.back().ms||point.ms-points_.back().ms>100))return fail();
            points_.push_back(point);
        }
        if(points_.front().ms!=0||std::hypot(points_.front().x,points_.front().y)>.05||
           points_.back().ms<500||std::hypot(points_.back().x,points_.back().y)<.8)return fail();
        if(p.contains("releaseStartMs")){
            const auto target=p["observedTarget"].toArray();releaseMs_=p["releaseStartMs"].toDouble(-1);
            if(!p["releaseStartMs"].isDouble()||releaseMs_<300||releaseMs_>=points_.back().ms||target.size()!=2)return fail();
            for(const auto& v:target)if(!v.isDouble()||!std::isfinite(v.toDouble()))return fail();
            observedX_=target[0].toDouble();observedY_=target[1].toDouble();
            const auto r=std::hypot(observedX_,observedY_);if(r<.65||r>1.25||observedY_<.25)return fail();
        }
        if(p["loops"]==1){
            const auto hold=p["holdStartMs"].toDouble(-1);
            if(p["preparation"]!="single-pass-route"||p["flickDurationMs"]!=20||releaseMs_<500||
               !p["holdStartMs"].isDouble()||hold<200||releaseMs_-hold<300||
               points_.back().ms!=releaseMs_+120)return fail();
            const auto anchor=std::lower_bound(points_.begin(),points_.end(),releaseMs_,[](const PitchPoint& a,double ms){return a.ms<ms;});
            if(anchor==points_.end()||anchor->ms!=releaseMs_||anchor->y>-.25||points_.end()-anchor!=5)return fail();
            // The route ends at its observed release anchor; only the final
            // straight flick is generated. Retargeting cannot rewrite the route.
            const int offsets[]{5,10,20,120};
            const auto endpoint=points_.back();
            if(std::abs(std::hypot(endpoint.x,endpoint.y)-1)>.001)return fail();
            for(int i=0;i<4;++i){const auto& q=*(anchor+i+1);const double f=std::min(1.,offsets[i]/20.);
                if(q.ms!=releaseMs_+offsets[i]||std::hypot(q.x-std::lerp(anchor->x,endpoint.x,f),q.y-std::lerp(anchor->y,endpoint.y,f))>.001)return fail();}
        }
        const double scale=p.value("drawingScale").toDouble(1);
        if((p.contains("drawingScale")&&!p["drawingScale"].isDouble())||!std::isfinite(scale)||scale<.7||scale>1.4)return fail();
        if(scale!=1){
            const double hold=p["holdStartMs"].toDouble(-1),scaled=hold*scale;
            if(!p["holdStartMs"].isDouble()||hold<200||releaseMs_<0||scaled>releaseMs_-300)return fail();
            const auto first=std::lower_bound(points_.begin(),points_.end(),hold,[](const PitchPoint& a,double ms){return a.ms<ms;});
            if(first==points_.end()||std::abs(first->ms-hold)>1)return fail();
            const auto anchor=*first;std::vector<PitchPoint> changed;
            for(const auto& point:points_)if(point.ms<=hold)changed.push_back({point.ms*scale,point.x,point.y});
            // Extend the stationary hold for faster drawing; shorten it for
            // slower drawing. The final release deadline remains unchanged.
            if(scale<1)changed.push_back(anchor);
            for(const auto& point:points_)if(point.ms>std::max(scaled,hold))changed.push_back(point);
            points_=std::move(changed);
        }
        const auto offset=p.value("releaseOffsetMs").toDouble(0);
        if((p.contains("releaseOffsetMs")&&!p["releaseOffsetMs"].isDouble())||!std::isfinite(offset)||offset!=std::floor(offset)||std::abs(offset)>200)return fail();
        if(offset!=0){
            std::size_t first=0,last=0;double longest=0;
            if(p["loops"]==1){
                const auto anchor=std::lower_bound(points_.begin(),points_.end(),releaseMs_,[](const PitchPoint& a,double ms){return a.ms<ms;});
                if(anchor==points_.end()||anchor->ms!=releaseMs_)return fail();
                last=std::size_t(anchor-points_.begin());
                longest=releaseMs_-p["holdStartMs"].toDouble()*scale;
            }else for(std::size_t i=1;i+1<points_.size();++i){
                if(releaseMs_>=0&&points_[i].ms>releaseMs_)break;
                if(std::hypot(points_[i].x,points_[i].y)<.8)continue;
                std::size_t j=i;while(j+1<points_.size()&&std::hypot(points_[j+1].x-points_[i].x,points_[j+1].y-points_[i].y)<.06)++j;
                if(j+1<points_.size()&&(releaseMs_<0||std::abs(points_[j].ms-releaseMs_)<100)&&points_[j].ms-points_[i].ms>longest){first=i;last=j;longest=points_[j].ms-points_[i].ms;}
            }
            if(longest<300||longest+offset<100||points_.back().ms+offset>5000)return fail();
            const auto end=points_[last];const double cut=end.ms+offset;
            std::vector<PitchPoint> adjusted;
            for(std::size_t i=0;i<=last;++i)if(points_[i].ms<cut)adjusted.push_back(points_[i]);
            adjusted.push_back({cut,end.x,end.y});
            for(std::size_t i=last+1;i<points_.size();++i){auto point=points_[i];point.ms+=offset;adjusted.push_back(point);}
            points_=std::move(adjusted);
            if(releaseMs_>=0)releaseMs_+=offset;
        }
        error.clear();return true;
    }
    void observeTarget(const QJsonArray& target){
        targetValid_=false;if(target.size()!=2)return;
        for(const auto& v:target)if(!v.isDouble()||!std::isfinite(v.toDouble()))return;
        const double x=target[0].toDouble(),y=target[1].toDouble(),r=std::hypot(x,y);
        if(r<.65||r>1.25||y<.25||std::hypot(x-observedX_,y-observedY_)>.08)return;
        targetX_=x/r;targetY_=y/r;targetValid_=true;
    }
    void observe(quint64 captured,quint64 seq,quint64 now,bool valid,bool neutral){
        if(!valid){captured_=0;neutral_=false;return;}
        if(!captured||captured>now||now-captured>=100'000'000||seq<=frame_||captured<=captured_)return;
        captured_=captured;frame_=seq;neutral_=neutral;
    }
    PitchStep step(quint64 now,bool connected,bool enabled,bool trigger,bool manual,bool requireNeutral=true){
        const bool delayed=previous_&&(now<=previous_||now-previous_>75'000'000);previous_=now;
        if(!enabled)return stop("Output off. Read the preview, prepare Titan, then enable a practice pitch.");
        if(points_.empty())return stop("Read one complete timed route first.");
        if(!connected||manual)return stop("Stopped by manual input, receiver change or connection loss.");
        if(releaseMs_>=0&&!targetValid_)return stop("Pitch location changed or release target lost. Read a fresh route and confirm its cyan target.");
        if(delayed||!captured_||captured_>now||now-captured_>=100'000'000)return stop("Stopped: capture or output timing is stale.");
        if(!active_){
            if(!trigger)released_=true;
            if(warm_<3){++warm_;return packet(0,0,0,"Preparing the neutral receiver handshake...");}
            if(!(trigger&&released_))return packet(0,0,0,"Ready. Press Pitch once or R3 while the preview dot is centred.");
            released_=false;
            if(requireNeutral&&!neutral_)return packet(0,0,0,"Wait for the preview dot to reset to centre, then press again.");
            if(action_==UINT32_MAX)return stop("Reopen the preview to reset its action counter.");
            ++action_;active_=true;started_=now;
        }
        const double elapsed=(now-started_)/1e6;
        if(elapsed>=points_.back().ms){active_=false;return packet(0,0,0,"Pitch motion complete. Check the game's accuracy and release result.");}
        const auto hi=std::upper_bound(points_.begin(),points_.end(),elapsed,[](double ms,const PitchPoint& p){return ms<p.ms;});
        const auto& a=*(hi-1);const auto& b=*hi;const double f=(elapsed-a.ms)/(b.ms-a.ms);
        double x=std::lerp(a.x,b.x,f),y=std::lerp(a.y,b.y,f);
        if(releaseMs_>=0&&elapsed>releaseMs_){
            // Preserve the observed drawing. Only redirect the final downswing.
            const auto anchor=std::lower_bound(points_.begin(),points_.end(),releaseMs_,[](const PitchPoint& p,double t){return p.ms<t;});
            const double distance=std::hypot(points_.back().x-anchor->x,points_.back().y-anchor->y);
            const double blend=distance>.5?std::clamp(std::hypot(x-anchor->x,y-anchor->y)/distance,0.,1.):0.;
            x+=blend*(targetX_-points_.back().x);y+=blend*(targetY_-points_.back().y);
        }
        return packet(1,std::clamp(x,-1.,1.),std::clamp(y,-1.,1.),"Replaying the observed pitching motion toward the cyan target...");
    }
};
}
