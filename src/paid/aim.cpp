#include "aim.h"
#include <algorithm>
#include <cmath>
#include <QtEndian>
namespace apollo::paid {
namespace {
double distance(Point a,Point b){return std::hypot(a[0]-b[0],a[1]-b[1]);}
double overlap(const std::array<double,4>& a,const std::array<double,4>& b){
    const auto area=[](auto x){return (x[2]-x[0])*(x[3]-x[1]);};
    const auto intersection=std::max(0.,std::min(a[2],b[2])-std::max(a[0],b[0]))*std::max(0.,std::min(a[3],b[3])-std::max(a[1],b[1]));
    const auto total=area(a)+area(b)-intersection;return total>0?intersection/total:0;
}
void append16(QByteArray& b,quint16 n){char x[2];qToBigEndian(n,reinterpret_cast<uchar*>(x));b.append(x,2);}
void append32(QByteArray& b,quint32 n){char x[4];qToBigEndian(n,reinterpret_cast<uchar*>(x));b.append(x,4);}
}
std::optional<AimSettings> AimSettings::read(const QJsonObject& value,QString& error){
    AimSettings s;bool valid=true;
    const auto number=[&](const char* key,double fallback,double low,double high,bool integral=false){
        const auto v=value.value(key);const auto n=v.isUndefined()?fallback:v.toDouble(NAN);
        if(!std::isfinite(n)||n<low||n>high||(integral&&std::floor(n)!=n)){valid=false;error=QString("Invalid aim setting: ")+key;return fallback;}return n;
    };
    s.button=number("aim_button",16,0,17,true);s.revision=number("aim_revision",1,1,0xffffffff,true);
    s.y=number("aim_y",.5,0,1);s.radius=number("aim_radius",240,20,960);s.strength=number("aim_strength",20,0,100);
    s.smoothing=number("aim_smoothing_ms",35,0,200);s.confidence=number("aim_confidence",.5,.05,1);
    s.lead=number("aim_lead_ms",0,0,100);s.deadzone=number("aim_deadzone",15,0,30);s.settle=number("aim_settle_px",3,0,20);
    if(!valid)return {};error.clear();return s;
}
AimResult AimTracker::step(const std::vector<Target>& targets,int width,int height,qint64 captured,const AimSettings& s){
    if(!captured || (frame_&&(captured<=frame_||captured-frame_>100'000'000)))reset();frame_=captured;
    const Point center{width/2.,height/2.};const auto point=[&](const Target& d){return Point{(d.box[0]+d.box[2])/2,d.box[1]+(d.box[3]-d.box[1])*s.y};};
    std::vector<std::pair<double,Target>> candidates;
    for(const auto& d:targets){const auto dist=distance(point(d),center);if(dist<=s.radius)candidates.emplace_back(dist,d);}
    std::stable_sort(candidates.begin(),candidates.end(),[](auto a,auto b){return a.first==b.first?a.second.confidence>b.second.confidence:a.first<b.first;});
    std::optional<Target> selected;bool same=false;
    if(lock_){
        const auto old=lock_->box;const double w=old[2]-old[0],h=old[3]-old[1];const auto horizon=std::clamp((captured-time_)/1e9,0.,.05);
        const Point shift{std::clamp(velocity_[0]*horizon,-w*.4,w*.4),std::clamp(velocity_[1]*horizon,-h*.4,h*.4)};
        auto predicted=old;for(int i=0;i<4;++i)predicted[i]+=shift[i%2];
        std::vector<std::pair<double,Target>> matches;
        for(const auto& [dist,d]:candidates){
            const double wr=(d.box[2]-d.box[0])/w,hr=(d.box[3]-d.box[1])/h;
            if(d.label!=lock_->label||wr<.4||wr>2.5||hr<.4||hr>2.5)continue;
            const auto a=overlap(d.box,old),b=overlap(d.box,predicted);if(std::max(a,b)>=.2)matches.emplace_back(.35*a+.65*b,d);
        }
        std::stable_sort(matches.begin(),matches.end(),[](auto a,auto b){return a.first==b.first?a.second.confidence>b.second.confidence:a.first>b.first;});
        const bool ambiguous=matches.size()>1&&matches[0].first-matches[1].first<.05&&distance(point(matches[0].second),point(matches[1].second))>w*.15;
        if(!matches.empty()&&!ambiguous){selected=matches[0].second;same=true;}
        else if(ambiguous||captured-time_<80'000'000)return {};
    }
    if(!selected){if(candidates.empty()){reset();return {};}selected=candidates.front().second;}
    if(!same||captured-time_>=80'000'000){velocity_={};position_.reset();}
    const auto position=point(*selected);const auto dt=time_?(captured-time_)/1e9:0.;
    if(same&&position_&&dt>0)for(int i=0;i<2;++i)velocity_[i]=.5*std::clamp((position[i]-(*position_)[i])/dt,-2000.,2000.)+.5*velocity_[i];
    Point aim{},error{},drive{};const auto snap=std::max(0.,(s.strength-50)/50);const auto gain=s.strength*(1+7*snap*snap);
    for(int i=0;i<2;++i){const auto size=selected->box[i+2]-selected->box[i];aim[i]=position[i]+std::clamp(velocity_[i]*s.lead/1000,-size*.25,size*.25);error[i]=aim[i]-center[i];drive[i]=std::abs(error[i])>s.settle&&s.strength>0?error[i]/s.radius*gain:0;}
    const auto magnitude=std::hypot(drive[0],drive[1]);auto output=std::min(100.,s.deadzone+magnitude);const auto brake=s.radius*.65*(s.smoothing/200);
    if(brake>0&&magnitude>0){const auto remaining=std::hypot(std::max(0.,std::abs(error[0])-s.settle),std::max(0.,std::abs(error[1])-s.settle));const auto progress=std::min(1.,remaining/brake);output=s.deadzone+(output-s.deadzone)*progress*(2-progress);}
    Point correction{};if(magnitude)for(int i=0;i<2;++i)correction[i]=drive[i]/magnitude*output;
    lock_=selected;position_=position;time_=captured;return {selected,aim,correction};
}
QByteArray aimPacket(quint32 session,quint32 sequence,const AimSettings& s,const AimResult& r,bool fresh){
    const bool visible=r.target&&fresh&&s.strength>0;QByteArray b("APAI",4);b.append(char(1));b.append(char(visible));append16(b,32);append32(b,session);append32(b,sequence);
    for(auto v:r.correction)append16(b,visible?static_cast<qint16>(std::nearbyint(v*100)):0);
    b.append(char(s.button));b.append(char(0));append16(b,50);append32(b,s.revision);append16(b,0);quint16 sum=0;for(auto c:b)sum+=quint8(c);append16(b,sum);return b;
}
}
