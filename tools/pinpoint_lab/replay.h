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
    PitchStep packet(int flags,double x,double y,const QString& why) {
        if(sequence_==UINT32_MAX)return {{},"Reopen the preview to reset its session."};
        QByteArray b(28,0);
        auto put=[&](int at,int n,quint32 value){while(n--){b[at+n]=char(value);value>>=8;}};
        put(0,4,0x4150504c);b[4]=1;b[5]=char(flags);put(6,2,28);
        put(8,4,session_);put(12,4,++sequence_);put(16,4,flags==1||flags==2?action_:0);put(20,2,80);
        if(flags==1){b[22]=char(std::lround(100+100*x));b[23]=char(std::lround(100+100*y));}
        quint32 sum{};for(int i=0;i<26;++i)sum+=quint8(b[i]);put(26,2,sum);
        return {b,why,flags==1,x,y};
    }
public:
    bool active()const{return active_;}
    bool configured()const{return !points_.empty();}
    bool neutralFresh(quint64 now)const{return neutral_&&captured_&&captured_<=now&&now-captured_<100'000'000;}
    PitchStep menuPacket(bool pressed){
        if(active_)return stop("Cannot select a pitch during a gesture.");
        if(pressed&&!menuPressed_){if(action_==UINT32_MAX)return stop("Reopen the preview to reset actions.");++action_;}
        menuPressed_=pressed;return packet(pressed?2:0,0,0,"Selecting the four-seam for this explicit test.");
    }
    PitchStep stop(const QString& why){active_=released_=false;warm_=0;previous_=0;return packet(8,0,0,why);}
    bool configure(const QJsonObject& p,QString& error) {
        stop("Profile changed.");points_.clear();captured_=frame_=previous_=0;
        const auto fail=[&]{points_.clear();error="A complete bounded two-loop preview is required.";return false;};
        const auto rows=p["points"].toArray();
        if(p["schema"]!=1||p["loops"]!=2||p["source"]!="observed-preview"||rows.size()<30||rows.size()>600)return fail();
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
        const auto offset=p.value("releaseOffsetMs").toDouble(0);
        if((p.contains("releaseOffsetMs")&&!p["releaseOffsetMs"].isDouble())||!std::isfinite(offset)||offset!=std::floor(offset)||std::abs(offset)>200)return fail();
        if(offset!=0){
            std::size_t first=0,last=0;double longest=0;
            for(std::size_t i=1;i+1<points_.size();++i){
                if(std::hypot(points_[i].x,points_[i].y)<.8)continue;
                std::size_t j=i;while(j+1<points_.size()&&std::hypot(points_[j+1].x-points_[i].x,points_[j+1].y-points_[i].y)<.06)++j;
                if(j+1<points_.size()&&points_[j].ms-points_[i].ms>longest){first=i;last=j;longest=points_[j].ms-points_[i].ms;}
            }
            if(longest<300||longest+offset<100||points_.back().ms+offset>5000)return fail();
            const auto end=points_[last];const double cut=end.ms+offset;
            std::vector<PitchPoint> adjusted;
            for(std::size_t i=0;i<=last;++i)if(points_[i].ms<cut)adjusted.push_back(points_[i]);
            adjusted.push_back({cut,end.x,end.y});
            for(std::size_t i=last+1;i<points_.size();++i){auto point=points_[i];point.ms+=offset;adjusted.push_back(point);}
            points_=std::move(adjusted);
        }
        error.clear();return true;
    }
    void observe(quint64 captured,quint64 seq,quint64 now,bool valid,bool neutral){
        if(!valid){captured_=0;neutral_=false;return;}
        if(!captured||captured>now||now-captured>=100'000'000||seq<=frame_||captured<=captured_)return;
        captured_=captured;frame_=seq;neutral_=neutral;
    }
    PitchStep step(quint64 now,bool connected,bool enabled,bool trigger,bool manual){
        const bool delayed=previous_&&(now<=previous_||now-previous_>75'000'000);previous_=now;
        if(!enabled)return stop("Output off. Read the preview, prepare Titan, then enable a practice pitch.");
        if(points_.empty())return stop("Read two complete preview loops first.");
        if(!connected||manual)return stop("Stopped by manual input, receiver change or connection loss.");
        if(delayed||!captured_||captured_>now||now-captured_>=100'000'000)return stop("Stopped: capture or output timing is stale.");
        if(!active_){
            if(!trigger)released_=true;
            if(warm_<3){++warm_;return packet(0,0,0,"Preparing the neutral receiver handshake...");}
            if(!(trigger&&released_))return packet(0,0,0,"Ready. Press Pitch once or R3 while the preview dot is centred.");
            released_=false;
            if(!neutral_)return packet(0,0,0,"Wait for the preview dot to reset to centre, then press again.");
            if(action_==UINT32_MAX)return stop("Reopen the preview to reset its action counter.");
            ++action_;active_=true;started_=now;
        }
        const double elapsed=(now-started_)/1e6;
        if(elapsed>=points_.back().ms){active_=false;return packet(0,0,0,"Pitch motion complete. Check the game's accuracy and release result.");}
        const auto hi=std::upper_bound(points_.begin(),points_.end(),elapsed,[](double ms,const PitchPoint& p){return ms<p.ms;});
        const auto& a=*(hi-1);const auto& b=*hi;const double f=(elapsed-a.ms)/(b.ms-a.ms);
        return packet(1,std::lerp(a.x,b.x,f),std::lerp(a.y,b.y,f),"Replaying the observed pitching motion...");
    }
};
}
