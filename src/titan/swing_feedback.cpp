#include "swing_feedback.h"
#include <algorithm>
#include <limits>

namespace apollo::titan {
namespace {
std::uint32_t read(std::span<const std::uint8_t> bytes,int offset,int count) {
    std::uint32_t value=0;while(count--)value=(value<<8)|bytes[offset++];return value;
}
void write(SwingFeedbackRouter::Payload& bytes,int offset,int count,std::uint32_t value) {
    while(count--){bytes[offset+count]=static_cast<std::uint8_t>(value);value>>=8;}
}
std::uint16_t checksum(std::span<const std::uint8_t> bytes) {
    std::uint16_t value=0;for(int i=0;i<34;++i)value+=bytes[i];return value;
}
void stamp(SwingFeedbackRouter::Payload& bytes,std::uint32_t sequence) {
    write(bytes,12,4,sequence);write(bytes,34,2,checksum(bytes));
}
}
std::optional<SwingFeedbackRouter::Payload> SwingFeedbackRouter::prepare(
    std::span<const std::uint8_t> bytes,std::uint64_t captured,std::uint64_t now,std::uint32_t revision) {
    const auto reject=[&](const char* reason,Rejection kind=Rejection::Invalid)->std::optional<Payload>{error_=reason;rejection_=kind;return {};};
    if(bytes.size()!=36||read(bytes,0,4)!=0x41505357||bytes[4]!=3||read(bytes,6,2)!=36||read(bytes,34,2)!=checksum(bytes))
        return reject("Invalid swing feedback packet.");
    const auto flags=unsigned(bytes[5]),action=read(bytes,16,2),pulse=read(bytes,18,2),ttl=read(bytes,20,2),wait=read(bytes,28,2);
    const auto session=read(bytes,8,4),sequence=read(bytes,12,4);
    const auto button=bytes[26];
    if(!session||!sequence||!revision||read(bytes,22,4)!=revision||!ttl||ttl>150||button<1||button>3||bytes[27]||
       (flags!=0&&flags!=1&&flags!=3&&flags!=8)||(flags!=3&&(action||pulse||wait))||
       (flags==3&&(!action||pulse<40||pulse>600||wait>750)))
        return reject("Swing settings changed or fields are invalid.");
    if((bytes[30]!=0&&bytes[30]!=1&&bytes[30]!=3) || (bytes[30]==3&&flags!=3) ||
        (bytes[30] && ((flags!=1&&flags!=3)||bytes[31]>200||bytes[32]>200||
        !bytes[33]||bytes[33]>75||bytes[33]>ttl)) || (!bytes[30]&&(bytes[31]||bytes[32]||bytes[33])))
        return reject("Invalid PCI axes or lease.");
    if(!captured||!now||(captured>now&&captured-now>1'000'000ULL))return reject("Invalid swing capture timestamp.");
    const auto age=now>captured?now-captured:0;
    if(age>=std::min<std::uint64_t>(75'000'000ULL,ttl*1'000'000ULL))return reject("Delayed swing frame dropped; waiting for fresh input.",Rejection::Expired);
    // Round the lease deduction up so forwarding cannot extend frame validity.
    const auto leaseAge=static_cast<std::uint32_t>((age+999'999ULL)/1'000'000ULL);
    if(leaseAge>=ttl)return reject("Swing lease expired; waiting for fresh input.",Rejection::Expired);
    if(bytes[30] && leaseAge>=bytes[33])return reject("PCI frame expired; waiting for fresh input.",Rejection::Expired);
    const bool newSession=session!=session_;
    if((newSession||revision!=revision_||button!=button_||!active_)&&flags!=0&&flags!=8)
        return reject("Waiting for swing neutral handshake.",Rejection::AwaitingNeutral);
    if(!newSession&&(sequence<=sourceSequence_||deviceSequence_==std::numeric_limits<std::uint32_t>::max()))
        return reject("Repeated or exhausted swing sequence.");
    Payload result{};std::copy(bytes.begin(),bytes.end(),result.begin());
    write(result,20,2,ttl-leaseAge);
    if(result[30])result[33]-=static_cast<std::uint8_t>(leaseAge);
    const auto waitAge=static_cast<std::uint32_t>(age/1'000'000ULL);
    write(result,28,2,wait>waitAge?wait-waitAge:0);
    const auto next=newSession?1:deviceSequence_+1;stamp(result,next);
    session_=session;sourceSequence_=sequence;deviceSequence_=next;revision_=revision;button_=button;active_=flags!=8;suspended_=false;error_.clear();rejection_=Rejection::None;return result;
}
std::optional<SwingFeedbackRouter::Payload> SwingFeedbackRouter::stop() {
    return cancel(true);
}
std::optional<SwingFeedbackRouter::Payload> SwingFeedbackRouter::suspend() {
    return cancel(false);
}
std::optional<SwingFeedbackRouter::Payload> SwingFeedbackRouter::cancel(bool hard) {
    if(!active_&&!(hard&&suspended_))return {};
    active_=false;
    suspended_=!hard;
    if(deviceSequence_==std::numeric_limits<std::uint32_t>::max())return {};
    Payload result{};write(result,0,4,0x41505357);result[4]=3;result[5]=hard?8:0;write(result,6,2,36);
    write(result,8,4,session_);write(result,20,2,1);write(result,22,4,revision_);result[26]=button_;
    stamp(result,++deviceSequence_);return result;
}
}
