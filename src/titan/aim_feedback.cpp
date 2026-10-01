#include "aim_feedback.h"
#include <algorithm>
#include <limits>

namespace apollo::titan {
namespace {
unsigned r16(std::span<const std::uint8_t> b,int n) { return (unsigned(b[n])<<8)|b[n+1]; }
std::uint32_t r32(std::span<const std::uint8_t> b,int n) { return (std::uint32_t(r16(b,n))<<16)|r16(b,n+2); }
void w16(AimFeedbackRouter::Payload& b,int n,unsigned v) { b[n]=v>>8; b[n+1]=v; }
void w32(AimFeedbackRouter::Payload& b,int n,std::uint32_t v) { w16(b,n,v>>16); w16(b,n+2,v); }
unsigned sum(std::span<const std::uint8_t> b) { unsigned s=0; for(int i=0;i<30;++i) s+=b[i]; return s; }
void stamp(AimFeedbackRouter::Payload& b,std::uint32_t sequence) { w32(b,12,sequence); w16(b,30,sum(b)); }
}
std::optional<AimFeedbackRouter::Payload> AimFeedbackRouter::prepare(
    std::span<const std::uint8_t> b,std::uint64_t captured,std::uint64_t now,unsigned button,
    std::uint32_t revision,bool held,AimRecoil recoil) {
    auto reject=[&](const char* e)->std::optional<Payload> { error_=e; return {}; };
    if(b.size()!=32 || r32(b,0)!=0x41504149 || b[4]!=1 || b[5]>1 || r16(b,6)!=32 || sum(b)!=r16(b,30))
        return reject("Invalid aim feedback header or checksum.");
    const auto signed16=[&](int offset) { const int v=r16(b,offset); return v>=32768?v-65536:v; };
    if(recoil.x < -100 || recoil.x > 100 || recoil.y < -100 || recoil.y > 100)
        return reject("Recoil resistance must be between -100 and 100 percent.");
    const int x=signed16(16), y=signed16(18);
    const auto session=r32(b,8), sequence=r32(b,12), ttl=r16(b,22);
    if(!session || !sequence || button>=18 || b[20]!=button || b[21] || r16(b,28) ||
       !revision || r32(b,24)!=revision || !ttl || ttl>50 || x < -10000 || x>10000 || y < -10000 || y>10000 || (!b[5]&&(x||y)))
        return reject("Aim feedback does not match the current settings or limits.");
    if(!captured || !now || (captured>now && captured-now>1'000'000)) return reject("Invalid aim frame timestamp.");
    const auto age=now>captured?now-captured:0;
    if(age>=ttl*1'000'000ULL) return reject("Aim frame expired.");
    if(session==session_ && (sequence<=sourceSequence_ || deviceSequence_==UINT32_MAX)) return reject("Aim sequence repeated or exhausted.");
    Payload result{}; std::copy(b.begin(),b.end(),result.begin());
    if(!held) { result[5]=0; w16(result,16,0); w16(result,18,0); }
    // Python still produces validated v1 target feedback. Only the native host
    // adds the user's recoil settings and independently checked physical R2 hold.
    result[4]=2; result[21]=recoil.enabled?1:0;
    if(recoil.enabled && recoil.held && (recoil.x || recoil.y)) {
        result[5]|=2;
        result[28]=static_cast<std::uint8_t>(recoil.x);
        result[29]=static_cast<std::uint8_t>(recoil.y);
    }
    w16(result,22,ttl-static_cast<unsigned>(age/1'000'000));
    deviceSequence_=session==session_?deviceSequence_+1:1;
    stamp(result,deviceSequence_);
    session_=session; sourceSequence_=sequence; last_=result; active_=true; error_.clear(); return result;
}
std::optional<AimFeedbackRouter::Payload> AimFeedbackRouter::stop() {
    if(!active_ || deviceSequence_==UINT32_MAX) { active_=false; return {}; }
    auto result=last_; result[5]=0; w16(result,16,0); w16(result,18,0); w16(result,28,0); w16(result,22,1);
    stamp(result,++deviceSequence_); active_=false; return result;
}
}
