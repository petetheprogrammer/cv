#include "engine.h"
#include <QRandomGenerator>
#include <QtEndian>
#include <cmath>
#include <cstring>
#include <limits>
#include <utility>
namespace apollo::paid {
void Engine::stop(){product_.clear();modelHash_.clear();settings_={};aim_.reset();green_=GreenPlanner{};session_=sequence_=pressGeneration_=lastFrame_=0;initial_=true;}
bool Engine::configure(const QString& product,const QJsonObject& settings,const QByteArray& modelHash,QString& error){
    if((product!="aim-engine"&&product!="auto-green")||modelHash.size()!=32){error="Invalid paid detector configuration.";return false;}
    if(product!=product_||modelHash!=modelHash_){stop();product_=product;modelHash_=modelHash;session_=QRandomGenerator::system()->generate();if(!session_)session_=1;}
    if(product=="aim-engine"){
        const auto parsed=AimSettings::read(settings,error);if(!parsed)return false;
        if(settings!=settings_)aim_.reset();aimSettings_=*parsed;
    }else{
        const auto target=settings.value("target").toString("bar_top");
        if(target!="bar_top"&&target!="green_entry"&&target!="green_cap"){error="Invalid meter target.";return false;}
        if(!settings_.isEmpty()&&target!=settings_.value("target").toString("bar_top")){green_=GreenPlanner{};initial_=true;pressGeneration_=0;}
        const auto v=settings.value("delay_ms");const auto delay=v.isUndefined()?0:v.toDouble(NAN);
        const auto p=settings.value("release_percent");const auto percent=p.isUndefined()?100:p.toDouble(NAN);
        if(!std::isfinite(percent)||percent<10||percent>100){error="Meter release point must be between 10 and 100 percent.";return false;}
        if(!green_.updateDelay(delay)){error="Meter timing must be between -350 and 250 ms.";return false;}
        green_.updateReleasePercent(percent);
    }
    settings_=settings;error.clear();return true;
}
mlb::Output Engine::process(const QByteArray& bytes,int width,int height,qint64 captured,qint64 now,const cv::ControllerInput& input){
    if(product_.isEmpty())return {{},"Paid detector is not configured.",{}, {}};
    if(sequence_==std::numeric_limits<quint32>::max()){stop();return {{},"Frame limit reached. Restart vision.",{}, {}};}++sequence_;
    const auto neutral=[&](const QString& why){aim_.reset();green_.resetTracking();pressGeneration_=0;initial_=false;
        return mlb::Output{product_=="aim-engine"?aimPacket(session_,sequence_,aimSettings_,{},false):greenPacket(session_,sequence_,{}),why,{}, {}};};
    const auto limit=product_=="aim-engine"?50'000'000:75'000'000;
    if(width<16||height<16||width>3840||height>2160||captured<=0||now<captured||now-captured>=limit||captured<=lastFrame_)
        return neutral("Waiting for fresh detector measurements.");
    lastFrame_=captured;
    if(bytes.size()<44||bytes.size()>255||bytes.left(4)!=(product_=="aim-engine"?"APAD":"APGD")||quint8(bytes[4])!=1||quint8(bytes[5])!=1||bytes.mid(12,32)!=modelHash_)
        return neutral("Invalid detector measurements or model identity.");
    const auto count=qFromBigEndian<quint16>(reinterpret_cast<const uchar*>(bytes.constData()+6));
    const auto revision=qFromBigEndian<quint32>(reinterpret_cast<const uchar*>(bytes.constData()+8));
    const int stride=product_=="aim-engine"?24:32;
    if(count>(product_=="aim-engine"?8:1)||bytes.size()!=44+count*stride||revision!=(product_=="aim-engine"?aimSettings_.revision:1))
        return neutral("Waiting for detector settings to match.");
    const auto real=[&](int offset){const auto bits=qFromBigEndian<quint32>(reinterpret_cast<const uchar*>(bytes.constData()+offset));float n;std::memcpy(&n,&bits,4);return double(n);};
    for(int offset=44;offset<bytes.size();offset+=4)if(!std::isfinite(real(offset)))return neutral("Nonfinite detector measurement.");
    if(product_=="aim-engine"){
        std::vector<Target> targets;
        for(int i=0;i<count;++i){const int base=44+24*i;Target t{{real(base),real(base+4),real(base+8),real(base+12)},real(base+16),0};const auto label=real(base+20);
            if(t.box[0]<0||t.box[1]<0||t.box[2]>width||t.box[3]>height||t.box[2]<=t.box[0]||t.box[3]<=t.box[1]||t.confidence<0||t.confidence>1||label<0||label>65535||label!=std::floor(label))return neutral("Invalid target bounds.");
            t.label=int(label);if(t.confidence>=aimSettings_.confidence)targets.push_back(t);
        }
        const auto result=aim_.step(targets,width,height,captured,aimSettings_);const bool initial=std::exchange(initial_,false);
        return {aimPacket(session_,sequence_,aimSettings_,result,!initial),result.target?"Target tracking ready.":"No target inside the aiming radius.",{}, {}};
    }
    const bool held=input.connected&&input.squareHeld&&input.pressGeneration>0&&input.pressNs>0&&input.receivedNs>0&&qint64(input.receivedNs)<=now+1'000'000&&now-qint64(input.receivedNs)<75'000'000&&quint64(captured)>=input.pressNs;
    std::optional<MeterObservation> observation;
    if(count){MeterObservation o{real(44),real(48),real(52),real(56),real(60),real(64),real(68),real(72)==1};
        if(o.x<0||o.y<0||o.width<=0||o.height<=0||o.x+o.width>width+1||o.y+o.height>height+1||o.tip<0||o.tip>height||o.entry<0||o.entry>height||o.bottom<0||o.bottom>height||(real(72)!=0&&real(72)!=1)||o.fullBar!=(settings_.value("target").toString("bar_top")!="green_entry"))return neutral("Invalid meter bounds.");
        observation=o;
    }
    MeterDecision decision;
    if(held){if(pressGeneration_!=input.pressGeneration){green_.resetTracking();pressGeneration_=input.pressGeneration;}decision=green_.step(observation,captured/1e6,sequence_);}
    else{pressGeneration_=0;green_.step({},captured/1e6,sequence_);decision.reason="Hold Square / X to track the meter.";}
    if(std::exchange(initial_,false))decision={};
    return {greenPacket(session_,sequence_,decision),decision.reason,{}, {}};
}
}
