#include "fishing_feedback.h"
#include <algorithm>
#include <limits>
namespace apollo::titan {
namespace {
std::uint32_t read(std::span<const std::uint8_t> b,int at,int n) {
    std::uint32_t v=0; while(n--) v=(v<<8)|b[at++]; return v;
}
void write(FishingFeedbackRouter::Payload& b,int at,int n,std::uint32_t v) {
    while(n--) { b[at+n]=static_cast<std::uint8_t>(v); v>>=8; }
}
std::uint16_t sum(std::span<const std::uint8_t> b) {
    std::uint16_t value=0; for(int i=0;i<26;++i)value+=b[i];return value;
}
void stamp(FishingFeedbackRouter::Payload& b,std::uint32_t sequence) {
    write(b,12,4,sequence);write(b,26,2,sum(b));
}
}
std::optional<FishingFeedbackRouter::Payload> FishingFeedbackRouter::prepare(
    std::span<const std::uint8_t> b,std::uint64_t captured,std::uint64_t now,std::uint32_t revision) {
    auto reject=[&](const char* reason,Rejection kind=Rejection::Invalid)->std::optional<Payload>{error_=reason;rejection_=kind;return {};};
    if(b.size()!=28 || read(b,0,4)!=0x41504649 || b[4]!=1 || read(b,6,2)!=28 || read(b,26,2)!=sum(b))
        return reject("Invalid fishing feedback packet.");
    const auto flags=unsigned(b[5]),pulse=read(b,18,2),ttl=read(b,20,2),action=read(b,16,2);
    const auto session=read(b,8,4),sequence=read(b,12,4);
    if(!session || !sequence || !revision || read(b,22,4)!=revision || !ttl || ttl>150 ||
       (flags!=0 && flags!=1 && flags!=3) || (flags!=3 && (action || pulse)) ||
       (flags==3 && (!action || pulse<40 || pulse>150))) return reject("Fishing settings changed or fields are invalid.");
    if(!captured || !now || (captured>now && captured-now>1'000'000ULL))return reject("Invalid fishing capture timestamp.");
    const auto age=now>captured?now-captured:0;
    if(age>=std::min<std::uint64_t>(75'000'000ULL,ttl*1'000'000ULL))
        return reject("Delayed fishing frame dropped; reacquiring fresh bobber input.",Rejection::Expired);
    const auto leaseAge=static_cast<std::uint32_t>((age+999'999ULL)/1'000'000ULL);
    if(leaseAge>=ttl)return reject("Fishing lease expired; waiting for fresh input.",Rejection::Expired);
    const bool newSession=session!=session_;
    if((newSession || revision!=revision_ || !active_) && flags!=0)return reject("Waiting for fishing neutral handshake.",Rejection::AwaitingNeutral);
    if(!newSession && (sequence<=sourceSequence_ || deviceSequence_==std::numeric_limits<std::uint32_t>::max()))
        return reject("Repeated or exhausted fishing sequence.");
    Payload result{};std::copy(b.begin(),b.end(),result.begin());
    write(result,20,2,ttl-leaseAge);
    const auto next=newSession?1:deviceSequence_+1;stamp(result,next);
    session_=session;sourceSequence_=sequence;deviceSequence_=next;revision_=revision;active_=true;error_.clear();rejection_=Rejection::None;return result;
}
std::optional<FishingFeedbackRouter::Payload> FishingFeedbackRouter::stop() {
    if(!active_)return {}; active_=false;
    if(deviceSequence_==std::numeric_limits<std::uint32_t>::max())return {};
    Payload result{};write(result,0,4,0x41504649);result[4]=1;write(result,6,2,28);
    write(result,8,4,session_);write(result,20,2,1);write(result,22,4,revision_);
    stamp(result,++deviceSequence_);return result;
}
}
