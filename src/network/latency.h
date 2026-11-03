#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace apollo::network {
enum class ProbeState { Reply, Unanswered, Error };
struct Sample {
    std::uint64_t atMs{};
    ProbeState state{ProbeState::Error};
    double rttMs{};
};
struct Statistics {
    unsigned attempts{}, replies{}, unanswered{}, errors{};
    std::optional<double> medianMs,p95Ms,variationMs,unansweredPercent;
    bool reliable{};
    std::string reason;
};
inline Statistics summarize(const std::vector<Sample>& samples,std::uint64_t now) {
    Statistics s;std::vector<double> values;std::uint64_t lastReply{};
    for(const auto& sample:samples) {
        if(sample.atMs>now || now-sample.atMs>60'000)continue;
        if(sample.state==ProbeState::Error){++s.errors;continue;}
        ++s.attempts;
        if(sample.state==ProbeState::Unanswered){++s.unanswered;continue;}
        if(!std::isfinite(sample.rttMs)||sample.rttMs<0||sample.rttMs>750){++s.errors;--s.attempts;continue;}
        ++s.replies;values.push_back(sample.rttMs);lastReply=std::max(lastReply,sample.atMs);
    }
    if(s.attempts)s.unansweredPercent=100.0*s.unanswered/s.attempts;
    if(!values.empty()) {
        std::sort(values.begin(),values.end());const auto n=values.size();
        s.medianMs=n%2?values[n/2]:(values[n/2-1]+values[n/2])/2;
        s.p95Ms=values[static_cast<std::size_t>(std::ceil(.95*n))-1];
        s.variationMs=*s.p95Ms-*s.medianMs;
    }
    if(s.replies<10)s.reason="Collecting at least 10 replies...";
    else if(!lastReply || now-lastReply>2500)s.reason="Replies are stale; timing suggestions paused.";
    else if(s.errors)s.reason="Probe errors in the last minute; timing suggestions paused.";
    else if(*s.unansweredPercent>10)s.reason="Too many unanswered probes; timing suggestions paused.";
    else if(*s.variationMs>10)s.reason="Delay is varying too much; timing suggestions paused.";
    else {s.reliable=true;s.reason="Measurements stable enough to record a timing sample.";}
    return s;
}
struct CalibrationPoint {double rttMs{};int timingMs{};};
struct Suggestion {std::optional<int> timingMs;bool limited{};std::string reason;};
inline Suggestion suggest(const Statistics& s,const std::vector<CalibrationPoint>& points,int currentTiming) {
    if(currentTiming< -350 || currentTiming>250)return {{},false,"Current timing is outside Green Meter's range."};
    if(!s.reliable || !s.medianMs)return {{},false,s.reason};
    if(points.size()<2)return {{},false,"Save two known-good timings at different latency levels first."};
    double mx{},my{},low=750,high=0;
    for(const auto& p:points) {
        if(!std::isfinite(p.rttMs)||p.rttMs<0||p.rttMs>750||p.timingMs< -350||p.timingMs>250)
            return {{},false,"Invalid calibration; clear it and record new samples."};
        mx+=p.rttMs;my+=p.timingMs;low=std::min(low,p.rttMs);high=std::max(high,p.rttMs);
    }
    if(high-low<5)return {{},false,"Record another known-good timing when median RTT differs by at least 5 ms."};
    mx/=points.size();my/=points.size();double xx{},xy{};
    for(const auto& p:points){xx+=(p.rttMs-mx)*(p.rttMs-mx);xy+=(p.rttMs-mx)*(p.timingMs-my);}
    const auto slope=xy/xx;double error{};
    for(const auto& p:points){const auto d=p.timingMs-(my+slope*(p.rttMs-mx));error+=d*d;}
    if(std::abs(slope)>2 || std::sqrt(error/points.size())>5)
        return {{},false,"Timing samples disagree; no dependable suggestion yet."};
    if(*s.medianMs<low || *s.medianMs>high)
        return {{},false,"Current RTT is outside your recorded range. Calibrate these conditions first."};
    const auto predicted=std::clamp(static_cast<int>(std::lround(my+slope*(*s.medianMs-mx))),-350,250);
    const auto bounded=std::clamp(predicted,std::max(-350,currentTiming-25),std::min(250,currentTiming+25));
    return {bounded,bounded!=predicted,"Experimental estimate from your saved timings; verify with shots."};
}

// A per-enable baseline prevents repeated 25 ms clamps from walking the timing
// indefinitely. Never restores or changes a setting on Stop or bad measurements.
class TimingFollower {
public:
    bool enable(std::string key,int timing) {
        if(key.empty()||timing< -350||timing>250)return false;
        key_=std::move(key);baseline_=lastApplied_=timing;enabled_=true;return true;
    }
    void disable(){enabled_=false;}
    bool enabled() const{return enabled_;}
    int baseline() const{return baseline_;}
    std::optional<int> next(const std::string& key,int current,const Suggestion& advice,bool ready) {
        if(!enabled_)return {};
        if(key!=key_||current!=lastApplied_||!ready){disable();return {};}
        if(!advice.timingMs)return {};
        const auto value=std::clamp(*advice.timingMs,std::max(-350,baseline_-25),std::min(250,baseline_+25));
        if(value==current)return {};
        return value;
    }
    void applied(int value){lastApplied_=value;}
private:
    bool enabled_{};int baseline_{},lastApplied_{};std::string key_;
};
}
