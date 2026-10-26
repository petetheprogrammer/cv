#include "engine.h"
#include <QJsonArray>
#include <QRandomGenerator>
#include <QtEndian>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

namespace apollo::mlb {
namespace {
constexpr qint64 ms=1'000'000,maximumAge=75*ms;
double length(const Point& p){return std::hypot(p[0],p[1]);}
Point sub(const Point& a,const Point& b){return {a[0]-b[0],a[1]-b[1]};}
Point center(const Detection& d){return {(d.box[0]+d.box[2])/2,(d.box[1]+d.box[3])/2};}
bool validBox(const Box& b){return std::all_of(b.begin(),b.end(),[](double v){return std::isfinite(v);}) && b[0]>=0 && b[1]>=0 && b[2]>=.01 && b[3]>=.01 && b[0]+b[2]<=1.00000001 && b[1]+b[3]<=1.00000001;}
bool inside(Point p,Box b,int w,int h){return p[0]>=b[0]*w && p[0]<=(b[0]+b[2])*w && p[1]>=b[1]*h && p[1]<=(b[1]+b[3])*h;}
int roundInt(double n){return static_cast<int>(std::nearbyint(n));} // Python's ties-to-even
double difference(const Box& a,const Box& b){double d=0;for(int i=0;i<4;++i)d=std::max(d,std::abs(a[i]-b[i]));return d;}
quint32 newSession(){quint32 value=0;while(!value)value=QRandomGenerator::system()->generate();return value;}
void append32(QByteArray& b,quint32 n){char bytes[4];qToBigEndian(n,reinterpret_cast<uchar*>(bytes));b.append(bytes,4);}
void append16(QByteArray& b,quint16 n){char bytes[2];qToBigEndian(n,reinterpret_cast<uchar*>(bytes));b.append(bytes,2);}
struct Command { int flags{},action{},wait{}; };
struct Prediction { ContactFit fit; Projection contact; bool strike{}; };
}
std::optional<Settings> Settings::read(const QJsonObject& value,QString& error) {
    Settings s;bool valid=true;
    const auto difficultyValue=value.value("swing_difficulty");
    const auto difficulty=readDifficulty(difficultyValue.isUndefined()?QString("all-star"):difficultyValue.toString());
    if(!difficulty){error="Choose All-Star, Hall of Fame or Legend for Auto Swing.";return {};}
    s.difficulty=*difficulty;
    const auto number=[&](const char* key,double fallback,double low,double high,bool integral=false){
        const auto v=value.value(QLatin1String(key));const double n=v.isUndefined()?fallback:v.toDouble(std::numeric_limits<double>::quiet_NaN());
        if((!v.isUndefined() && !v.isDouble()) || !std::isfinite(n) || n<low || n>high || (integral && std::floor(n)!=n)){valid=false;error=QString("Invalid Auto Swing setting: %1").arg(key);return fallback;}return n;
    };
    const auto boolean=[&](const char* key,bool fallback){const auto v=value.value(QLatin1String(key));if(v.isUndefined())return fallback;if(!v.isBool()){valid=false;error=QString("Invalid Auto Swing setting: %1").arg(key);}return v.toBool();};
    const auto box=[&](const char* key,Box fallback){const auto v=value.value(QLatin1String(key));if(v.isUndefined())return fallback;const auto a=v.toArray();Box b{};if(a.size()!=4){valid=false;error="Invalid Auto Swing box.";return fallback;}for(int i=0;i<4;++i){b[i]=a[i].toDouble(std::numeric_limits<double>::quiet_NaN());if(!a[i].isDouble())valid=false;}if(!validBox(b)){valid=false;error="Auto Swing boxes must fit inside the frame.";}return b;};
    s.confidence=number("swing_confidence",.35,.01,.95);s.revision=static_cast<quint32>(number("swing_revision",1,1,4294967295.,true));
    s.enabled=boolean("swing_enabled",false);s.strikesOnly=boolean("swing_strikes_only",true);s.pitchWindow=boolean("swing_pitch_window",true);
    s.focus=boolean("swing_focus_detection",false);s.baseline=boolean("swing_contact_button_baseline",false);s.autoZone=boolean("swing_auto_zone",false);
    s.pciEnabled=boolean("swing_pci_enabled",false);s.pciInvertY=boolean("swing_pci_invert_y",false);s.pciSquared=boolean("swing_pci_squared_response",false);s.pciSnap=boolean("swing_pci_snap",false);
    s.button=number("swing_button",1,1,3,true);s.pulseMs=number("swing_pulse_ms",350,40,600,true);s.cooldownMs=number("swing_cooldown_ms",2500,800,8000,true);
    s.lateGraceMs=number("swing_late_grace_ms",75,0,150,true);s.editBox=number("swing_edit_box",0,0,2,true);s.timingMs=number("swing_contact_timing_ms",0,-100,100,true);
    s.pciX=number("swing_pci_x_range",85,10,150,true);s.pciY=number("swing_pci_y_range",86,10,150,true);
    s.pciXOffset=number("swing_pci_x_offset",0,-100,100,true);s.pciYOffset=number("swing_pci_y_offset",0,-100,100,true);s.pciSmoothingMs=number("swing_pci_smoothing_ms",20,0,100,true);
    s.pitchBox=box("swing_pitch_box",s.pitchBox);s.zoneBox=box("swing_zone_box",s.zoneBox);
    if(!valid){if(error.isEmpty())error="Invalid Auto Swing settings.";return {};}
    error.clear();return s;
}
std::optional<Frame> Frame::decode(const QByteArray& packet,int width,int height,qint64 captured,qint64 now,QString& error) {
    const auto reject=[&](const char* why)->std::optional<Frame>{error=QLatin1String(why);return {};};
    // APBD is detections only. It cannot carry a button, deadline or PCI command.
    if(packet.size()<60 || packet.size()>220 || packet.first(4)!="APBD" || quint8(packet[4])!=1 || quint8(packet[7])!=0)return reject("Invalid ball-detection frame.");
    const auto flags=quint8(packet[5]),count=quint8(packet[6]);
    if(flags>15 || count>8 || packet.size()!=60+count*20 || width<240 || height<240 || width>7680 || height>7680 || captured<=0 || now<=0)return reject("Invalid ball-detection metadata.");
    Frame f;f.width=width;f.height=height;f.capturedNs=captured;f.decisionNs=now;f.fresh=now>=captured && now-captured<maximumAge;
    f.newFrame=flags&1;f.modelReady=flags&2;f.overflow=flags&8;f.revision=qFromBigEndian<quint32>(reinterpret_cast<const uchar*>(packet.constData()+8));f.modelHash=packet.mid(12,32);
    const auto real=[&](int offset){const auto bits=qFromBigEndian<quint32>(reinterpret_cast<const uchar*>(packet.constData()+offset));float n;std::memcpy(&n,&bits,4);return static_cast<double>(n);};
    Box zone{};for(int i=0;i<4;++i)zone[i]=real(44+i*4);
    if(flags&4){
        // APBD uses float32. An in-frame rectangle ending at 1.0 can round
        // slightly past the edge when its origin and extent are decoded.
        if(!std::all_of(zone.begin(),zone.end(),[](double n){return std::isfinite(n);}) ||
           zone[0]<0 || zone[1]<0 || zone[2]<.01-1e-9 || zone[3]<.01-1e-9 ||
           zone[0]+zone[2]>1+1e-7 || zone[1]+zone[3]>1+1e-7)return reject("Invalid measured strike-zone box.");
        for(int i=0;i<2;++i){zone[i+2]=std::clamp(zone[i+2],.01,1.);zone[i]=std::min(zone[i],1-zone[i+2]);}
        f.zoneCandidate=zone;
    }
    if(!f.revision || (!f.newFrame && count) || (!f.modelReady && count))return reject("Inconsistent ball-detection frame.");
    for(int i=0;i<count;++i) {
        Detection d;for(int j=0;j<4;++j)d.box[j]=real(60+i*20+j*4);d.confidence=real(60+i*20+16);
        if(!std::all_of(d.box.begin(),d.box.end(),[](double n){return std::isfinite(n);}) || !std::isfinite(d.confidence) || d.confidence<0 || d.confidence>1 ||
           d.box[0]<0 || d.box[1]<0 || d.box[2]<=d.box[0] || d.box[3]<=d.box[1] || d.box[2]>width || d.box[3]>height)return reject("Invalid ball detection.");
        f.detections.push_back(d);
    }
    error.clear();return f;
}

struct Engine::State {
    Settings settings;Calibration calibration;QByteArray modelHash;bool configured{},calibrated{};
    quint32 session{newSession()},sequence{};int action{},neutral{1};
    bool spent{},confirmed{},measured{},gapSafe{};
    qint64 lockout{},clearSince{},lastFrame{},decision{},pciResume{},pendingPrediction{};
    std::optional<std::pair<qint64,qint64>> pending;
    std::deque<Observation> samples;
    Point velocity{};
    std::deque<std::pair<qint64,qint64>> evidence;
    std::optional<Prediction> prediction;
    QString status{"Auto Swing off."};
    std::optional<Point> axes,filtered;
    qint64 pciUpdated{};int pciTtl{75};
    struct Forecast {qint64 stamp{},target{};Point point{};};
    std::deque<Forecast> forecasts;bool forecastReady{};
    std::optional<Box> zone,candidate;int zoneCount{},zoneWidth{},zoneHeight{};qint64 zoneSince{},zoneCheck{};
    void clearTrack(){samples.clear();velocity={};confirmed=false;evidence.clear();prediction.reset();}
    void clearPci(){axes.reset();filtered.reset();pciUpdated=0;pciTtl=75;forecasts.clear();forecastReady=false;}
    void disarm(const QString& why){clearTrack();clearPci();pending.reset();pendingPrediction=0;clearSince=0;lastFrame=0;decision=0;pciResume=0;measured=gapSafe=false;neutral=1;status=why;}
    Command cancel(const QString& why){pending.reset();pendingPrediction=0;prediction.reset();pciResume=decision+100*ms;clearPci();if(!measured){clearTrack();gapSafe=false;}status=why;return {};}
    void align(const Frame& f) {
        if(f.width!=zoneWidth || f.height!=zoneHeight){zone.reset();candidate.reset();zoneCount=0;zoneSince=zoneCheck=0;zoneWidth=f.width;zoneHeight=f.height;}
        const bool busy=pending || (!samples.empty() && f.capturedNs>=samples.back().ns && f.capturedNs-samples.back().ns<350*ms);
        if(!settings.autoZone || settings.editBox || !f.fresh || busy){candidate.reset();zoneCount=0;zoneSince=0;return;}
        if(zoneCheck && f.capturedNs-zoneCheck<100*ms)return;
        zoneCheck=f.capturedNs;
        if(!f.zoneCandidate){candidate.reset();zoneCount=0;zoneSince=0;return;}
        if(!candidate || difference(*candidate,*f.zoneCandidate)>5./f.height){candidate=f.zoneCandidate;zoneCount=1;zoneSince=f.capturedNs;}
        else {++zoneCount;for(int i=0;i<4;++i)(*candidate)[i]=((*candidate)[i]+(*f.zoneCandidate)[i])/2;}
        if(zoneCount>=3 && f.capturedNs-zoneSince>=200*ms && (!zone || difference(*candidate,*zone)>3./f.height)){zone=candidate;disarm("Strike zone aligned. Waiting for the next pitch.");}
    }
    std::optional<Detection> choose(const std::vector<Detection>& detections,const Frame& f,const Settings& s) {
        if(!samples.empty() && !confirmed && f.capturedNs-samples.front().ns>120*ms)clearTrack();
        std::vector<std::pair<double,Detection>> ranked;
        if(samples.empty()) {
            for(const auto& d:detections)if(!s.pitchWindow || inside(center(d),s.pitchBox,f.width,f.height))ranked.emplace_back(-d.confidence,d);
            std::sort(ranked.begin(),ranked.end(),[](const auto& a,const auto& b){return a.first<b.first;});
            if(ranked.size()>1 && ranked[1].first-ranked[0].first<.15)return {};
        } else {
            const auto& last=samples.back();const double dt=(f.capturedNs-last.ns)/1e6;if(dt<=0 || dt>100)return {};
            const Point expected{last.center[0]+velocity[0]*dt,last.center[1]+velocity[1]*dt};
            const double radius=std::max({f.height*.04,std::max(last.size[0],last.size[1])*4,length(velocity)*dt*.6+f.height*.012});
            for(const auto& d:detections) {
                const double wr=(d.box[2]-d.box[0])/std::max(1.,last.size[0]),hr=(d.box[3]-d.box[1])/std::max(1.,last.size[1]);
                const double distance=length(sub(center(d),expected));
                if(wr>=.25 && wr<=4 && hr>=.25 && hr<=4 && distance<=radius)ranked.emplace_back(distance,d);
            }
            std::sort(ranked.begin(),ranked.end(),[](const auto& a,const auto& b){return a.first<b.first;});
            if(ranked.size()>1 && ranked[1].first-ranked[0].first<std::max({f.height*.006,last.size[0],last.size[1]}))return {};
        }
        return ranked.empty()?std::nullopt:std::optional<Detection>(ranked.front().second);
    }
    void observe(const Detection& d,const Frame& f) {
        samples.push_back({f.capturedNs,center(d),{d.box[2]-d.box[0],d.box[3]-d.box[1]}});
        while(samples.size()>40 || (samples.size()>1 && f.capturedNs-samples.front().ns>240*ms))samples.pop_front();
        if(samples.size()>1){const auto& a=samples[samples.size()-2];const auto& b=samples.back();const double dt=(b.ns-a.ns)/1e6;if(dt>0)velocity={(b.center[0]-a.center[0])/dt,(b.center[1]-a.center[1])/dt};}
        if(confirmed || samples.size()<3)return;
        const auto& a=samples[samples.size()-3];const auto& b=samples[samples.size()-2];const auto& c=samples.back();
        const auto u=sub(b.center,a.center),v=sub(c.center,b.center);
        confirmed=b.ns>a.ns && b.ns-a.ns<=100*ms && c.ns>b.ns && c.ns-b.ns<=100*ms && std::min(length(u),length(v))>=std::max(.5,f.height*.0005) &&
            length(sub(c.center,a.center))>=std::max(3.,f.height*.003) && u[0]*v[0]+u[1]*v[1]>0;
        if(confirmed || samples.size()<4 || c.ns-samples.front().ns<40*ms || c.ns-samples.front().ns>120*ms)return;
        const auto travelVector=sub(c.center,samples.front().center);const double travel=length(travelVector);double path=0;
        for(size_t i=1;i<samples.size();++i){if(samples[i].ns<=samples[i-1].ns || samples[i].ns-samples[i-1].ns>100*ms)return;path+=length(sub(samples[i].center,samples[i-1].center));}
        if(travel<std::max(2.5,f.height*.0025) || path<=0 || travel/path<.8)return;
        const auto middle=sub(samples[samples.size()/2].center,samples.front().center);
        const double progress=(middle[0]*travelVector[0]+middle[1]*travelVector[1])/(travel*travel);confirmed=progress>=.15 && progress<=.85;
    }
    std::optional<Prediction> predict(const Frame& f,const Settings& s) {
        if(!confirmed)return {};
        const auto fit=fitContact(samples,calibration,f.height);if(!fit || fit->timeErrorMs>difficultyPolicy(s.difficulty).fitErrorMs())return {};
        const auto contactTime=fit->contactNs+s.timingMs*ms;const auto point=fit->project(contactTime);
        const double bound=std::min(s.zoneBox[2]*f.width,s.zoneBox[3]*f.height)*.22;
        if(!point || point->uncertainty>bound)return {};
        auto placement=point;auto placementTime=std::optional<qint64>(contactTime);
        if(calibration.pciRadius){placementTime=fit->timeAtRadius(calibration.radius,*calibration.pciRadius);placement=placementTime?fit->project(*placementTime):std::nullopt;}
        if(!placement || placement->uncertainty>bound)return {};
        const auto radius=fit->radiusAt(calibration.radius,*placementTime);if(!radius)return {};
        auto b=s.zoneBox;if(s.autoZone){b[0]-=b[2]*.1;b[1]-=b[3]*.1;b[2]*=1.2;b[3]*=1.2;}
        const double dx=std::max({b[0]*f.width-placement->point[0],0.,placement->point[0]-(b[0]+b[2])*f.width});
        const double dy=std::max({b[1]*f.height-placement->point[1],0.,placement->point[1]-(b[1]+b[3])*f.height});
        return Prediction{*fit,*point,std::hypot(dx,dy)<=*radius+1e-6};
    }
    bool stable(const Settings& s) {
        if(!prediction){evidence.clear();return false;}
        const auto stamp=samples.back().ns;if(!evidence.empty() && stamp-evidence.back().first>50*ms)evidence.clear();
        evidence.emplace_back(stamp,prediction->fit.contactNs);while(evidence.size()>3)evidence.pop_front();
        if(evidence.size()!=3 || evidence.back().first-evidence.front().first<30*ms)return false;
        qint64 lo=evidence.front().second,hi=lo;for(const auto& p:evidence){lo=std::min(lo,p.second);hi=std::max(hi,p.second);}return hi-lo<=std::llround(difficultyPolicy(s.difficulty).stabilitySpreadMs()*ms);
    }
    int wait(qint64 due,qint64 now)const{return std::clamp(roundInt((due-now)/1e6),0,750);}
    Command advance(const Frame& f,const Settings& s) {
        measured=gapSafe=false;
        if(!f.modelReady || f.modelHash!=modelHash || f.overflow){disarm(f.overflow?"Too many ball candidates. Automatic output paused.":"Ball detector is not ready for the selected model.");return {};}
        if(s.editBox){disarm("Adjusting boxes. Automatic swings paused.");return {};}
        if(calibrated && !calibration.matches(f.width,f.height,s.focus,s.button,s.baseline)){disarm("Contact calibration does not match the capture mode or swing button.");return {};}
        if(!s.enabled && pending)disarm("Auto Swing off. Pending swing cancelled.");
        if(!f.fresh || f.capturedNs<=0 || (lastFrame && (f.capturedNs<=lastFrame || f.capturedNs-lastFrame>150*ms))){disarm("Capture delayed. Waiting for fresh frames.");return {};}
        lastFrame=f.capturedNs;decision=std::max(f.capturedNs,f.decisionNs);
        std::vector<Detection> detections;bool release=false;
        for(const auto& d:f.detections)if(d.confidence>=s.confidence){detections.push_back(d);release|=!s.pitchWindow || inside(center(d),s.pitchBox,f.width,f.height);}
        if(f.newFrame){if(release)clearSince=0;else if(!clearSince)clearSince=f.capturedNs;}
        if(neutral){--neutral;status=s.enabled?"Arming. Waiting for a measured pitch.":"Detection preview. Auto Swing off.";return {};}
        if(pending && decision>pending->first+s.pulseMs*ms){pending.reset();clearTrack();}
        const bool pulseStarted=pending && decision>=pending->first;
        if(spent && !pending && s.enabled) {
            prediction.reset();
            if(f.capturedNs>=lockout && clearSince && f.capturedNs-clearSince>=350*ms){spent=false;clearTrack();status="Ready. Waiting for the next pitch.";return {};}
            status="Pitch consumed. Waiting for cooldown and ball to clear.";if(!s.pciEnabled || !confirmed)return {};
        }
        if(!f.newFrame) {
            const bool recent=!samples.empty() && decision>=samples.back().ns && decision-samples.back().ns<maximumAge;gapSafe=recent && confirmed;
            if(pulseStarted){prediction.reset();status="Swing pulse sent. Waiting for pitch to clear.";return {3,action,0};}
            if(pending){if(recent && pendingPrediction && decision>=pendingPrediction && decision-pendingPrediction<maximumAge)return {3,action,wait(pending->first,f.capturedNs)};return cancel("Swing cancelled. No new ball frame.");}
            if(!recent && !samples.empty()){clearTrack();status="Waiting for a new ball frame.";}return {};
        }
        const auto chosen=choose(detections,f,s);
        if(!chosen) {
            gapSafe=detections.empty() && confirmed && !samples.empty() && decision>=samples.back().ns && decision-samples.back().ns<maximumAge;
            if(pulseStarted){prediction.reset();status="Swing pulse sent. Waiting for pitch to clear.";return {3,action,0};}
            if(pending && detections.empty() && !samples.empty() && f.capturedNs-samples.back().ns<=maximumAge && pendingPrediction && decision-pendingPrediction<=maximumAge){status="Swing queued. Brief detection gap.";return {3,action,wait(pending->first,f.capturedNs)};}
            prediction.reset();if(pending)return cancel("Swing cancelled. Ball track lost or ambiguous.");
            if(!confirmed || (!samples.empty() && f.capturedNs-samples.back().ns>100*ms))clearTrack();
            status=s.enabled?"Waiting for a consistent ball track.":"Detection preview. Auto Swing off.";return {};
        }
        observe(*chosen,f);measured=true;
        if(!confirmed){prediction.reset();status="Confirming ball movement.";return {};}
        if(!calibrated){prediction.reset();status="Tracking ball. Import a reviewed timing calibration to enable Auto Swing.";return {};}
        prediction=predict(f,s);const bool ready=stable(s);
        if(!s.enabled){status=prediction?"Contact estimate available. Auto Swing off.":"Tracking ball. Auto Swing off.";return {};}
        if(spent && !pending){status=decision<pciResume?"Swing cancelled. Cancelling queued output.":"Swing already handled. Tracking PCI.";return {};}
        if(pending) {
            if(decision<pending->first) {
                if(!prediction){if(!pendingPrediction || decision-pendingPrediction>maximumAge)return cancel("Swing cancelled. Trajectory estimate lost.");status="Swing queued. Brief trajectory gap.";return {3,action,wait(pending->first,f.capturedNs)};}
                if(s.strikesOnly && !prediction->strike)return cancel("Swing cancelled. Projected pitch outside zone.");
                if(std::abs(prediction->fit.contactNs-pending->second)>std::llround(difficultyPolicy(s.difficulty).contactShiftMs()*ms))return cancel("Swing cancelled. Contact estimate shifted.");
                pendingPrediction=f.capturedNs;
            }
            status=decision<pending->first?"Swing queued.":"Swing pulse sent. Waiting for pitch to clear.";return {3,action,wait(pending->first,f.capturedNs)};
        }
        if(!prediction){status="Tracking ball. Need a consistent trajectory.";return {};}
        if(s.strikesOnly && !prediction->strike){status="Outside calibrated strike zone. Holding swing.";return {};}
        if(!ready){status="Tracking break. Waiting for a stable contact estimate.";return {};}
        auto due=prediction->fit.contactNs+std::llround((s.timingMs-calibration.commandMs)*1e6);const double delay=(due-decision)/1e6;
        if(delay<-difficultyPolicy(s.difficulty).lateAllowanceMs(s.lateGraceMs) || prediction->fit.contactNs<=decision){status="Pitch acquired after requested swing timing. No swing.";return {};}
        if((due-f.capturedNs)/1e6>75){status=QString("Tracking pitch. Swing in %1 ms.").arg(roundInt(delay));return {};}
        if(action>=65535){disarm("Command limit reached. Restart vision.");return {};}
        ++action;spent=true;due=std::max(decision,due);lockout=due+s.cooldownMs*ms;pending=std::make_pair(due,prediction->fit.contactNs);pendingPrediction=f.capturedNs;
        status=QString("Swing queued in %1 ms.").arg(std::max(0,roundInt(delay)));return {3,action,wait(due,f.capturedNs)};
    }
    std::optional<Point> pci(const Frame& f,const Settings& s) {
        const auto now=f.decisionNs;
        if(!f.fresh || !s.enabled || !s.pciEnabled || s.editBox || !lastFrame || now<pciResume || now<lastFrame || now-lastFrame>=maximumAge){clearPci();return {};}
        const bool committed=pending && pending->first<=now && now<pending->first+s.pulseMs*ms;
        std::optional<qint64> contact=pending?std::optional<qint64>(pending->first+std::llround(calibration.commandMs*1e6)):std::nullopt;
        if(committed && contact && *contact<=now){if(axes){pciTtl=75;return axes;}clearPci();return {};}
        const bool coasting=!measured && gapSafe && confirmed && axes && !samples.empty() && now>=samples.back().ns && now-samples.back().ns<maximumAge;
        if(!measured || !confirmed){if(committed && axes){pciTtl=75;return axes;}if(!coasting){clearPci();return {};}}
        if(samples.empty()){clearPci();return {};}
        const double cx=(s.zoneBox[0]+s.zoneBox[2]/2)*f.width,cy=(s.zoneBox[1]+s.zoneBox[3]/2)*f.height,hx=s.zoneBox[2]*f.width/2,hy=s.zoneBox[3]*f.height/2;
        const auto& last=samples.back();
        if(std::abs(last.center[0]-cx)>hx*2 || std::abs(last.center[1]-cy)>hy*2){if(committed && axes){pciTtl=75;return axes;}clearPci();return {};}
        // Preserve the last fitted measured trajectory across brief misses;
        // its validity stays anchored to the last observation, never a repeat.
        const auto fit=fitContact(samples,calibration,f.height);
        if(fit && calibration.pciRadius)contact=fit->timeAtRadius(calibration.radius,*calibration.pciRadius);
        else if(!contact && prediction)contact=prediction->fit.contactNs+s.timingMs*ms;
        const auto point=fit && contact?fit->project(*contact):std::nullopt;
        if(!point){if(committed && axes)return axes;clearPci();return {};}
        if(!coasting) {
            if(!forecasts.empty()) {
                const auto& prior=forecasts.back();const double distance=std::hypot((point->point[0]-prior.point[0])/hx,(point->point[1]-prior.point[1])/hy);
                if(last.ns<=prior.stamp)forecastReady=false;
                else {if(last.ns-prior.stamp>=maximumAge || std::abs(*contact-prior.target)>maximumAge || distance>.35)forecasts.clear();}
            }
            if(forecasts.empty() || last.ns>forecasts.back().stamp) {
                forecasts.push_back({last.ns,*contact,point->point});while(forecasts.size()>3)forecasts.pop_front();
                forecastReady=forecasts.size()==3 && last.ns-forecasts.front().stamp>=25*ms;
                for(const auto& p:forecasts)forecastReady&=std::hypot((point->point[0]-p.point[0])/hx,(point->point[1]-p.point[1])/hy)<=.35;
            }
        }
        const int power=s.pciSquared?2:1;
        Point desired{((point->point[0]-cx)/hx+s.pciXOffset/100.)*std::pow(s.pciX/100.,power),((point->point[1]-cy)/hy+s.pciYOffset/100.)*std::pow(s.pciY/100.,power)};
        if(power==1)for(auto& axis:desired)axis=std::clamp(axis,-1.,1.);
        const double radius=length(desired);if(radius>0){const double scale=std::min(1.,std::pow(radius,1./power))/radius;for(auto& axis:desired)axis*=scale;}
        if(s.pciInvertY)desired[1]*=-1;for(auto& axis:desired)axis*=100;
        if(!s.pciSnap && axes && pciUpdated && s.pciSmoothingMs) {
            const auto current=filtered.value_or(*axes);double response=s.pciSmoothingMs;
            if(forecastReady && !coasting) {
                const auto position=[&](Point p){for(auto& a:p)a/=100;const double scale=power==2?length(p):1;return Point{p[0]*scale/std::pow(s.pciX/100.,power),p[1]*scale/std::pow(s.pciY/100.,power)};};
                const double error=length(sub(position(current),position(desired))),fast=std::clamp((error-.1)/.5,0.,1.);
                response+=(std::min(4.,response)-response)*fast;
                if(pending && pending->first>=now && pending->first-now<=maximumAge)response=std::min(4.,response);
            }
            const double alpha=1-std::exp(-std::clamp((now-pciUpdated)/1e6,0.,75.)/response);
            for(int i=0;i<2;++i)desired[i]=current[i]+alpha*(desired[i]-current[i]);
        }
        filtered=desired;axes=Point{double(roundInt(desired[0])),double(roundInt(desired[1]))};pciUpdated=now;
        pciTtl=coasting?std::max(1,75-static_cast<int>(std::ceil((lastFrame-last.ns)/1e6))):75;
        return axes;
    }
    QByteArray packet(Command command,std::optional<Point> pciAxes,const Settings& s) {
        if(sequence==std::numeric_limits<quint32>::max()){disarm("Frame limit reached. Restart vision.");session=newSession();sequence=0;command={};pciAxes.reset();}
        ++sequence;
        if(s.pciSnap && command.flags!=3)pciAxes.reset();
        if(s.pciSnap && pciAxes){const auto end=pending?pending->first+std::min(s.pulseMs,350)*ms:0;if(!pending || decision<pending->first-50*ms || decision>=end)pciAxes.reset();else pciTtl=std::min(pciTtl,std::max(1,int(std::ceil((end-decision)/1e6))));}
        QByteArray bytes("APSW",4);bytes.append(char(3));bytes.append(char(command.flags?command.flags:pciAxes?1:0));append16(bytes,36);append32(bytes,session);append32(bytes,sequence);
        append16(bytes,command.action);append16(bytes,command.flags==3?s.pulseMs:0);append16(bytes,150);append32(bytes,s.revision);bytes.append(char(s.button));bytes.append(char(0));append16(bytes,command.wait);
        if(pciAxes){bytes.append(char(s.pciSnap?3:1));bytes.append(char(roundInt((*pciAxes)[0])+100));bytes.append(char(roundInt((*pciAxes)[1])+100));bytes.append(char(pciTtl));}
        else bytes.append(QByteArray(4,0));
        quint16 checksum=0;for(auto byte:bytes)checksum+=quint8(byte);append16(bytes,checksum);return bytes;
    }
};
Engine::Engine():state_(std::make_unique<State>()){}
Engine::~Engine()=default;
bool Engine::configure(const Settings& s,const Calibration& calibration,const QByteArray& modelHash,QString& error) {
    if(modelHash.size()!=32){error="Ball model identity is missing.";stop();return false;}
    auto& st=*state_;
    if(st.configured) {
        const bool editChanged=s.editBox!=st.settings.editBox;
        const bool zoneChanged=s.autoZone!=st.settings.autoZone || s.zoneBox!=st.settings.zoneBox ||
            modelHash!=st.modelHash || (editChanged && (s.editBox==2 || st.settings.editBox==2));
        // The pitching box only changes ball acquisition. Keep the confirmed
        // strike zone, but never carry partial confirmation across an edit.
        if(zoneChanged)st.zone.reset();
        if(zoneChanged || editChanged){st.candidate.reset();st.zoneCount=0;st.zoneSince=st.zoneCheck=0;}
    }
    st.disarm("Settings updated. Reacquiring pitch.");st.action=0;st.session=newSession();st.sequence=0;
    st.settings=s;st.calibration=calibration;st.modelHash=modelHash;st.configured=st.calibrated=true;error.clear();return true;
}
bool Engine::configurePreview(const Settings& settings,const QByteArray& modelHash,QString& error){
    auto safe=settings;safe.enabled=false;safe.pciEnabled=false;
    if(!configure(safe,Calibration{},modelHash,error))return false;
    state_->calibrated=false;return true;
}
Output Engine::step(const Frame& frame) {
    auto& st=*state_;if(!st.configured)return {{},"Auto Swing is not configured.",{}, {}};
    auto settings=st.settings;
    if(frame.revision!=settings.revision){st.disarm("Waiting for the ball detector to apply current settings.");return {st.packet({}, {},settings),st.status,{},st.zone};}
    st.align(frame);if(settings.autoZone){if(st.zone)settings.zoneBox=*st.zone;else settings.enabled=false;}
    const auto command=st.advance(frame,settings);const auto axes=st.pci(frame,settings);
    if(settings.autoZone && !st.zone && !settings.editBox)st.status="Waiting for the game's strike-zone rectangle. Automatic output paused.";
    return {st.packet(command,axes,settings),st.status,st.prediction?std::optional<Projection>(st.prediction->contact):std::nullopt,st.zone};
}
void Engine::stop(){state_=std::make_unique<State>();}
QJsonObject Engine::diagnostic() const {
    const auto& st=*state_;QJsonArray samples,sizes;
    for(const auto& row:st.samples){samples.append(QJsonArray{row.ns,row.center[0],row.center[1]});sizes.append(QJsonArray{row.size[0],row.size[1]});}
    return {{"measured",st.measured},{"confirmed",st.confirmed},{"samples",samples},{"sizes",sizes},
        {"settings",QJsonObject{{"focus_detection",st.settings.focus},{"button",st.settings.button},{"difficulty",difficultyPolicy(st.settings.difficulty).id},{"timing_tolerance_scale",difficultyPolicy(st.settings.difficulty).scale}}},{"message",st.status}};
}
}
