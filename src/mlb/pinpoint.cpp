#include "pinpoint.h"
#include <QJsonArray>
#include <QRandomGenerator>
#include <algorithm>
#include <cmath>

namespace apollo::mlb {
namespace {
constexpr std::uint64_t ms=1'000'000;
void put(QByteArray& p,int offset,int count,std::uint32_t n){while(count--){p[offset+count]=char(n);n>>=8;}}
}
bool PinpointProfile::read(const QJsonObject& object,PinpointProfile& result,QString& error){
    const auto p=object["pinpoint_profile"].toObject();
    if(p["schema"]!=1 || p["game"]!="mlb26" || p["pitch"]!="four-seam" || p["transport"]!="titan"){
        error="Calibrate an MLB The Show 26 four-seam profile for Titan Two.";return false;
    }
    const auto integer=[&](const char* name,int minimum,int maximum,int& target){
        const double n=p[name].toDouble(-1);if(!std::isfinite(n)||n!=std::floor(n)||n<minimum||n>maximum)return false;target=int(n);return true;
    };
    if(!integer("gestureMs",100,1500,result.gestureMs)||!integer("minimumHoldMs",50,1000,result.minimumHoldMs)||
       !integer("releaseMs",50,250,result.releaseMs)||!integer("timeoutMs",1000,5000,result.timeoutMs)||
       result.timeoutMs<=result.gestureMs+result.minimumHoldMs+result.releaseMs){error="Review the bounded gesture and release timing.";return false;}
    int width=0,height=0;if(!integer("captureWidth",32,4096,width)||!integer("captureHeight",32,2160,height)){error="Capture dimensions are missing from the practice profile.";return false;}
    result.frameSize=QSize(width,height);
    const auto box=p["cueRect"].toArray();
    if(box.size()!=4){error="Select the release indicator in the captured frame.";return false;}
    for(const auto& value:box)if(!value.isDouble()||!std::isfinite(value.toDouble())){error="Invalid release indicator region.";return false;}
    result.cueRect=QRectF(box[0].toDouble(),box[1].toDouble(),box[2].toDouble(),box[3].toDouble());
    if(result.cueRect.x()<0||result.cueRect.y()<0||result.cueRect.width()<.01||result.cueRect.height()<.01||
       result.cueRect.width()>.4||result.cueRect.height()>.4||result.cueRect.right()>1||result.cueRect.bottom()>1){error="Use a small region around the release indicator.";return false;}
    const auto encoded=p["cueRgb"].toString().toLatin1();
    if(encoded.size()!=4096){error="Release cue must contain exactly 32 by 32 RGB pixels.";return false;}
    const auto bytes=QByteArray::fromBase64(encoded,QByteArray::AbortOnBase64DecodingErrors);
    if(bytes.size()!=32*32*3){error="Invalid release cue pixels.";return false;}
    result.cue=QImage(reinterpret_cast<const uchar*>(bytes.constData()),32,32,96,QImage::Format_RGB888).copy();
    double mean[3]{},variance=0;for(int i=0;i<bytes.size();++i)mean[i%3]+=static_cast<unsigned char>(bytes[i]);for(auto& m:mean)m/=1024;
    for(int i=0;i<bytes.size();++i){const double delta=static_cast<unsigned char>(bytes[i])-mean[i%3];variance+=delta*delta;}variance/=bytes.size();
    if(variance<100){error="The selected cue is nearly blank. Select the visible release marker.";return false;}
    error.clear();return true;
}
bool PinpointEngine::configure(const QJsonObject& settings,QString& error){
    stop();configured_=PinpointProfile::read(settings,profile_,error);
    session_=QRandomGenerator::system()->generate();if(!session_)session_=1;sequence_=action_=0;
    frameNs_=frameSequence_=previousNs_=0;return configured_;
}
void PinpointEngine::stop(){phase_=Idle;released_=departed_=false;matchingFrames_=0;startedNs_=releaseNs_=0;configured_=false;}
double PinpointEngine::cueDifference(const QImage& sample,const QImage& cue){
    if(sample.isNull()||cue.size()!=QSize(32,32))return 1;
    const auto a=sample.scaled(32,32,Qt::IgnoreAspectRatio,Qt::SmoothTransformation).convertToFormat(QImage::Format_RGB888);
    const auto b=cue.convertToFormat(QImage::Format_RGB888);double sum=0;
    for(int y=0;y<32;++y)for(int x=0;x<96;++x)sum+=std::abs(int(a.constScanLine(y)[x])-int(b.constScanLine(y)[x]));
    return sum/(32*96*255.0);
}
void PinpointEngine::observe(const QImage& image,std::uint64_t captured,std::uint64_t sequence,std::uint64_t now){
    if(!configured_||image.isNull()||!captured||captured>now||now-captured>=150*ms||sequence<=frameSequence_||captured<=frameNs_)return;
    if(image.size()!=profile_.frameSize){frameNs_=0;return;}
    const QRect rect(int(profile_.cueRect.x()*image.width()),int(profile_.cueRect.y()*image.height()),
        int(profile_.cueRect.width()*image.width()),int(profile_.cueRect.height()*image.height()));
    if(!image.rect().contains(rect)||rect.width()<3||rect.height()<3)return;
    difference_=cueDifference(image.copy(rect),profile_.cue);frameNs_=captured;frameSequence_=sequence;
    if(phase_==Drawing||phase_==Waiting){
        if(difference_>.12){departed_=true;matchingFrames_=0;}
        else if(phase_==Waiting && captured>=startedNs_ && captured-startedNs_>=std::uint64_t(profile_.gestureMs+profile_.minimumHoldMs)*ms && departed_ && difference_<=.06 && sequence!=matchedSequence_){matchedSequence_=sequence;++matchingFrames_;}
        else if(difference_>.06)matchingFrames_=0;
    }
}
PinpointOutput PinpointEngine::output(int flags,float y,const QString& status){
    if(!session_||sequence_==UINT32_MAX)return {{},"Reopen pitching setup to reset the output session.",false,0,0};
    QByteArray p(28,0);put(p,0,4,0x41505054);p[4]=1;p[5]=char(flags);put(p,6,2,28);put(p,8,4,session_);put(p,12,4,++sequence_);
    put(p,16,4,flags==1?action_:0);put(p,20,2,80);
    if(flags==1){p[22]=100;p[23]=char(std::lround(100+100*std::clamp(y,-1.f,1.f)));}
    std::uint32_t sum=0;for(int i=0;i<26;++i)sum+=static_cast<unsigned char>(p[i]);put(p,26,2,sum);
    return {p,status,flags==1,0,y};
}
PinpointOutput PinpointEngine::cancel(const QString& reason){phase_=Idle;released_=departed_=false;matchingFrames_=0;return output(8,0,reason);}
PinpointOutput PinpointEngine::step(const PinpointInput& input){
    const auto now=input.nowNs;const bool delayed=previousNs_&&(now<=previousNs_||now-previousNs_>75*ms);previousNs_=now;
    if(!configured_)return cancel("Capture and save a release cue before enabling pitching.");
    if(!input.armed)return cancel("Pitching off. Manual controller input passes through.");
    if(!input.connected||input.cancel||!std::isfinite(input.physicalX)||!std::isfinite(input.physicalY)||std::abs(input.physicalX)>.25f||std::abs(input.physicalY)>.25f)
        return cancel("Stopped by controller input or connection loss. Release R3, then try again.");
    if(!now||!frameNs_||frameNs_>now||now-frameNs_>=150*ms)return cancel("Waiting for fresh capture of the release indicator.");
    if(delayed)return cancel("Pitch cancelled because controller timing paused. Release R3 to reset.");
    if(phase_==Idle){
        if(!input.trigger)released_=true;
        if(input.trigger&&released_){
            released_=false;
            if(difference_<=.12)return output(0,0,"The release cue is already visible. Review calibration before pitching.");
            if(action_==UINT32_MAX)return cancel("Reopen pitching setup to reset the action counter.");
            ++action_;startedNs_=now;phase_=Drawing;departed_=true;matchingFrames_=0;
        }else return output(0,0,"Ready. Choose and aim a four-seam, then press R3 or Pitch once.");
    }
    if(phase_==Cooldown){
        if(now-releaseNs_>=std::uint64_t(profile_.releaseMs+300)*ms && !input.trigger){phase_=Idle;released_=true;}
        return output(0,0,"Pitch complete. Release R3 before the next pitch.");
    }
    if(now-startedNs_>=std::uint64_t(profile_.timeoutMs)*ms)return cancel("Release cue was not found in time. Pitch cancelled; review calibration.");
    const double elapsed=(now-startedNs_)/double(ms);
    if(phase_==Drawing){
        if(elapsed<profile_.gestureMs)return output(1,-float(elapsed/profile_.gestureMs),"Tracing four-seam gesture...");
        phase_=Waiting;matchingFrames_=0;
    }
    if(phase_==Waiting){
        if(elapsed>=profile_.gestureMs+profile_.minimumHoldMs && matchingFrames_>=2){phase_=Releasing;releaseNs_=now;}
        else return output(1,-1,"Holding for the calibrated release cue...");
    }
    if(now-releaseNs_<std::uint64_t(profile_.releaseMs)*ms)return output(1,1,"Releasing pitch...");
    phase_=Cooldown;return output(0,0,"Pitch complete. Release R3 before the next pitch.");
}
}
