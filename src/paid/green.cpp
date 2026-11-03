#include "green.h"
#include <algorithm>
#include <cmath>
#include <vector>
#include <QtEndian>
namespace apollo::paid {
bool GreenPlanner::updateDelay(double delay){
    if(!std::isfinite(delay)||delay< -350||delay>250)return false;
    if(!cycle_||missingSince_){delay_=delay;pendingDelay_.reset();}else pendingDelay_=delay;return true;
}
bool GreenPlanner::updateReleasePercent(double percent){
    if(!std::isfinite(percent)||percent<10||percent>100)return false;
    if(!cycle_||missingSince_){releasePercent_=percent;pendingReleasePercent_.reset();}else pendingReleasePercent_=percent;return true;
}
void GreenPlanner::resetTracking(){history_.clear();released_=armed_=precontact_=false;contact_.reset();deadline_.reset();lastObservation_.reset();missingSince_=lastTime_.value_or(0);}
void GreenPlanner::newCycle(){
    if(pendingDelay_){delay_=*pendingDelay_;pendingDelay_.reset();}
    if(pendingReleasePercent_){releasePercent_=*pendingReleasePercent_;pendingReleasePercent_.reset();}
    if(++cycle_==0)cycle_=1;history_.clear();released_=armed_=precontact_=false;contact_.reset();deadline_.reset();lastObservation_.reset();
}
GreenPlanner::Motion GreenPlanner::motion(double now,double span,bool fullBar) const{
    std::vector<std::array<double,2>> points;
    for(const auto& p:history_)if(!fullBar||now-p[0]<=80.001)points.push_back({p[0]-now,p[1]*span});
    if(!fullBar&&points.size()>5)points.erase(points.begin(),points.end()-5);
    if(points.size()<3||points.back()[0]-points.front()[0]<24)return {};
    const auto n=double(points.size());double mt=0,mg=0;for(auto p:points){mt+=p[0]/n;mg+=p[1]/n;}
    double cov=0,var=0;for(auto p:points){cov+=(p[0]-mt)*(p[1]-mg);var+=(p[0]-mt)*(p[0]-mt);}
    if(var<=0)return {};double speed=-cov/var,linearError=0,linearSse=0;
    for(auto p:points){const auto residual=p[1]-(mg-speed*(p[0]-mt));linearError=std::max(linearError,std::abs(residual));linearSse+=residual*residual;}
    const auto tolerance=std::max(1.8,std::abs(points.front()[1]-points.back()[1])*.23);
    Motion result{speed,linearError<=tolerance,speed>.015?std::optional<double>(std::max(0.,points.back()[1]/speed)):std::nullopt};
    if(fullBar&&points.size()>=5&&points.back()[0]-points.front()[0]>=48&&linearError>1){
        // Bounded three-column least-squares fit, matching the reference's scaled time basis.
        double a[3][4]{};
        for(auto p:points){const std::array<double,3> row{1,p[0]/100,p[0]*p[0]/10000};for(int i=0;i<3;++i){for(int j=0;j<3;++j)a[i][j]+=row[i]*row[j];a[i][3]+=row[i]*p[1];}}
        bool solved=true;
        for(int i=0;i<3;++i){int pivot=i;for(int j=i+1;j<3;++j)if(std::abs(a[j][i])>std::abs(a[pivot][i]))pivot=j;
            if(std::abs(a[pivot][i])<1e-12){solved=false;break;}for(int j=0;j<4;++j)std::swap(a[i][j],a[pivot][j]);
            const auto scale=a[i][i];for(int j=i;j<4;++j)a[i][j]/=scale;
            for(int k=0;k<3;++k)if(k!=i){const auto factor=a[k][i];for(int j=i;j<4;++j)a[k][j]-=factor*a[i][j];}}
        if(solved){
            double quadSse=0,quadError=0;for(auto p:points){const auto t=p[0]/100;const auto r=p[1]-(a[0][3]+a[1][3]*t+a[2][3]*t*t);quadSse+=r*r;quadError=std::max(quadError,std::abs(r));}
            const auto velocity=-a[1][3]/100,acceleration=-2*a[2][3]/10000;
            const auto curvature=std::abs(acceleration)*points.front()[0]*points.front()[0]/2;
            const bool improved=quadSse<linearSse*.45&&std::sqrt(linearSse/n)-std::sqrt(quadSse/n)>=.5;
            const auto priorVelocity=velocity+acceleration*points.front()[0];
            if(curvature>=std::max(2.,std::abs(points.front()[1]-points.back()[1])*.08)&&improved&&quadError<=tolerance&&velocity>=.015&&velocity<=4&&priorVelocity>=.015&&priorVelocity<=4){
                const auto gap=std::max(0.,points.back()[1]),discriminant=velocity*velocity+2*acceleration*gap;
                if(discriminant<=0)return {velocity,false,{}};const auto future=std::sqrt(discriminant),estimate=2*gap/(velocity+future);
                if(future<=4&&estimate<=250)result={velocity,true,estimate};
            }
        }
    }
    return result;
}
MeterDecision GreenPlanner::step(std::optional<MeterObservation> observation,double now,quint64 sequence){
    const auto idle=[&](const char* reason){return MeterDecision{false,false,cycle_,QString::fromLatin1(reason),0};};
    if(!std::isfinite(now))return idle("Invalid capture timestamp.");
    if(lastSequence_&&sequence<=lastSequence_)return idle("Out-of-order frame.");lastSequence_=sequence;
    if(lastTime_&&now<*lastTime_){newCycle();missingSince_=now;}else if(lastTime_&&now-*lastTime_>=75)newCycle();lastTime_=now;
    if(!observation){if(!missingSince_)missingSince_=now;history_.clear();armed_=precontact_=false;contact_.reset();deadline_.reset();return idle("Meter not visible.");}
    const auto o=*observation;
    if(!cycle_||missingSince_)newCycle();
    else if(lastObservation_){const auto p=*lastObservation_;if(o.fullBar!=p.fullBar||std::abs(o.center()-p.center())>std::max(65.,p.width*5)||std::abs(o.y-p.y)>std::max(55.,p.width*4)||o.width/p.width<.55||o.width/p.width>1.8)newCycle();}
    missingSince_.reset();lastObservation_=o;
    // Keep geometry and APGD measurements raw. Calibrate a point inside the
    // independently measured bar so only a short forecast is needed there.
    const auto fullSpan=o.bottom-o.entry;
    const auto span=o.fullBar?fullSpan*releasePercent_/100:1;
    const auto gap=o.gap()-(o.fullBar?fullSpan-span:0);
    if(!std::isfinite(span)||span<=0){resetTracking();return idle("Bar endpoints unavailable.");}
    const auto historyGap=gap/span;
    if(o.fullBar&&deadline_&&*deadline_<=now)released_=true;
    if(released_)return {true,true,cycle_,"Release scheduled.",0};
    if(!history_.empty()&&gap>history_.back()[1]*span+std::max(4.,o.width*.35)){const bool had=deadline_.has_value();newCycle();if(had){missingSince_=now;return idle("Fill reversed; timer cancelled.");}}
    if(history_.empty()||now>history_.back()[0]){history_.push_back({now,historyGap});if(history_.size()>24)history_.pop_front();}
    while(!history_.empty()&&now-history_.front()[0]>160)history_.pop_front();
    if(gap>=std::max(3.,o.width*.15))precontact_=true;
    const auto m=motion(now,span,o.fullBar);
    if(history_.size()>=3&&history_.back()[0]-history_.front()[0]>=24){
        const auto start=o.fullBar||history_.size()<=5?0:history_.size()-5;const auto travel=(history_[start][1]-history_.back()[1])*span;
        if(precontact_&&m.consistent&&m.speed>=.015&&m.speed<=4&&(armed_||travel>std::max(4.,o.width*.18)))armed_=true;
        else if(deadline_&&!contact_&&now<*deadline_){newCycle();missingSince_=now;return idle("Prediction invalidated.");}
    }
    if(o.fullBar&&armed_&&!contact_&&gap>0){
        auto start=std::max(0,int(history_.size())-2);while(start>0&&now-history_[start][0]<24)--start;
        const bool reversed=history_.size()>=2&&(history_.back()[1]-history_[history_.size()-2][1])*span>std::max(.8,o.width*.04);
        const bool stalled=history_.size()-start>=2&&history_.back()[0]-history_[start][0]>=24&&(history_[start][1]-history_.back()[1])*span<=std::max(1.,o.width*.025);
        if(reversed||stalled||!m.consistent||m.speed<.015||m.speed>4){newCycle();missingSince_=now;return idle("Fill stalled or reversed; timer cancelled.");}
    }
    if(!armed_)return {true,false,cycle_,"Waiting for rising fill.",0};
    if(gap<=0&&!contact_)contact_=o.fullBar&&deadline_?std::min(now,*deadline_-delay_):now;
    if(o.fullBar){
        if(deadline_&&*deadline_<=now)released_=true;
        else if(contact_)deadline_=*contact_+std::max(0.,delay_);
        else if(m.contact&&m.consistent){const auto remaining=*m.contact+delay_;deadline_=remaining<=80?std::optional<double>(now+std::max(0.,remaining)):std::nullopt;}
    }else if(!deadline_){
        if(delay_>=0&&contact_)deadline_=*contact_+delay_;
        else if(delay_<0&&m.speed>.015&&m.contact){const auto remaining=*m.contact+delay_;if(remaining<=80)deadline_=now+std::max(0.,remaining);}
    }
    if(!o.fullBar&&delay_<0&&deadline_&&now<*deadline_&&gap>0&&m.speed>.015&&m.contact)deadline_=std::min(*deadline_,now+std::max(0.,*m.contact+delay_));
    if(deadline_){const auto remaining=std::max(0,int(std::ceil(*deadline_-now)));released_=remaining==0;return {true,true,cycle_,"Release scheduled.",remaining};}
    return {true,false,cycle_,"Tracking meter.",0};
}
QByteArray greenPacket(quint32 session,quint32 sequence,const MeterDecision& d){
    const auto append16=[](QByteArray& b,quint16 v){char x[2];qToBigEndian(v,reinterpret_cast<uchar*>(x));b.append(x,2);};
    const auto append32=[](QByteArray& b,quint32 v){char x[4];qToBigEndian(v,reinterpret_cast<uchar*>(x));b.append(x,4);};
    QByteArray b("APMG",4);b.append(char(1));b.append(char(d.active?(d.release?3:1):0));append16(b,24);append32(b,session);append32(b,sequence);
    append16(b,d.active?d.cycle:0);append16(b,d.active&&d.release?d.remaining:0);append16(b,75);quint16 sum=0;for(auto c:b)sum+=quint8(c);append16(b,sum);return b;
}
}
