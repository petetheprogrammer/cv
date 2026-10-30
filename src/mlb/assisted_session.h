#pragma once
#include "assisted_pitch.h"

namespace apollo::mlb {
struct AssistedResult {
    practice::AssistStep step;
    QString readerCommand;
};
// Reader data is observation only. Native code owns freshness, route bounds,
// controller intent, aim locking and output. ProtectedExecution owns the lease.
class AssistedSession {
public:
    AssistedSession():assist_(route_){}
    bool configure(const QJsonObject& settings,QString& error) {
        stop();
        const auto scale=settings.value("drawingScale"),offset=settings.value("releaseOffsetMs");
        if(!scale.isDouble()||!offset.isDouble()||!std::isfinite(scale.toDouble())||
           scale.toDouble()<.7||scale.toDouble()>1.4||offset.toDouble()!=offset.toInt(1000)||
           offset.toInt() < -200||offset.toInt()>200) {
            error="Choose a drawing duration of 0.70–1.40 and release correction of -200–200 ms.";return false;
        }
        scale_=scale.toDouble();offset_=offset.toInt();enabled_=true;assist_.enable(true);return true;
    }
    void stop() {
        assist_.enable(false);QString unused;route_.configure({},unused);
        enabled_=false;profile_={};epoch_.clear();sequence_=captured_=guide_=0;
        lockReady_=visible_=false;
    }
    QString observe(const QJsonObject& o,quint64 now) {
        if(!enabled_)return "Assisted Pitching is off.";
        const auto captured=o["capturedNs"].toInteger(),sequence=o["sequence"].toInteger();
        if(o["schema"]!=1||!o["valid"].isBool()||!o["guideVisible"].isBool()||
           !o["lockReady"].isBool()||!o["epoch"].isString()||captured<=0||sequence<=0||
           quint64(captured)>now||now-quint64(captured)>=100'000'000||
           quint64(sequence)<=sequence_||quint64(captured)<=captured_) {
            stop();return "Pitch capture was invalid or stale. Start Assisted Pitching again.";
        }
        captured_=captured;sequence_=sequence;visible_=o["guideVisible"].toBool();
        if(visible_)guide_=captured_;
        const bool matching=epoch_.isEmpty()||o["epoch"].toString()==epoch_;
        lockReady_=matching&&o["lockReady"].toBool();
        auto p=matching?o["profile"].toObject():QJsonObject{};
        if(!p.isEmpty()){p["drawingScale"]=scale_;p["releaseOffsetMs"]=offset_;}
        if(assist_.phase()!=practice::AssistedPitch::Phase::Pitching&&p!=profile_) {
            profile_=p;QString why;
            if(!route_.configure(p,why)&&!p.isEmpty()){stop();return "Pitch route rejected: "+why;}
        }
        route_.observeTarget(o["target"].toArray());
        const auto point=o["point"].toArray();
        const bool neutral=point.size()==2&&point[0].isDouble()&&point[1].isDouble()&&
            std::hypot(point[0].toDouble(2),point[1].toDouble(2))<.12;
        route_.observe(captured_,sequence_,now,o["valid"].toBool(),neutral);
        return {};
    }
    AssistedResult step(practice::AssistInput input) {
        if(!enabled_)return {{{{},"Assisted Pitching is off."}}, {}};
        input.capturedNs=captured_;input.guideNs=guide_;
        input.freshProfile=lockReady_;input.guideVisible=visible_;
        auto result=assist_.tick(input);QString command;
        if(result.locked) {
            epoch_=QString::number(++epochCounter_);lockReady_=false;profile_={};
            command="lock:"+epoch_+"\n";
        }else if(result.resetReader) {
            epoch_.clear();lockReady_=false;profile_={};command="reset\n";
        }
        if(result.freezeReader)command+="replay\n";
        if(assist_.phase()==practice::AssistedPitch::Phase::Ready&&visible_&&
           result.output.packet.size()>5&&result.output.packet[5]==16)
            result.output.status=route_.configured()?"Pitch ready. Aim, then press R1 / RB to lock and throw.":
                "Learning the preview while you aim. R1 / RB locks the location and waits for readiness.";
        return {result,command};
    }
private:
    practice::PreviewPitch route_;practice::AssistedPitch assist_;
    QJsonObject profile_;QString epoch_;quint64 sequence_{},captured_{},guide_{},epochCounter_{};
    double scale_{1.2};int offset_{-50};bool enabled_{},visible_{},lockReady_{};
};
}
