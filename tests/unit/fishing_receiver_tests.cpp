#include "titan/fishing_feedback.h"
#include <array>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <type_traits>
using uint8=std::uint8_t;using uint16=std::uint16_t;using uint32=std::uint32_t;
constexpr bool TRUE=true,FALSE=false;
std::array<uint8,255> feedback{};bool ready=false;
bool gcv_ready(){bool r=ready;ready=false;return r;}
uint8 gcv_read(uint8 offset){return feedback.at(offset);}
template<class T> void gcv_read(uint8 offset,T* value){*value=0;for(size_t i=0;i<sizeof(T);++i)*value=static_cast<T>((*value<<8)|feedback.at(offset+i));}
#include "../../gpc/include/apollo_fishing_receiver.gph"
using Router=apollo::titan::FishingFeedbackRouter;
void check(bool value,const char* name){if(!value){std::cerr<<"FAIL: "<<name<<'\n';std::exit(1);}}
void put(Router::Payload& b,int at,int n,uint32 value){while(n--){b[at+n]=uint8(value);value>>=8;}}
Router::Payload packet(uint32 seq,uint8 flags=0,uint16 action=0,uint32 session=123){
    Router::Payload b{};put(b,0,4,0x41504649);b[4]=1;b[5]=flags;put(b,6,2,28);put(b,8,4,session);put(b,12,4,seq);
    put(b,16,2,action);put(b,18,2,flags==3?80:0);put(b,20,2,150);put(b,22,4,7);
    uint16 sum=0;for(int i=0;i<26;++i)sum+=b[i];put(b,26,2,sum);return b;
}
void send(const Router::Payload& b){std::copy(b.begin(),b.end(),feedback.begin());ready=true;}
int main(){
    Router router;const uint64_t now=1'000'000'000ULL;
    check(!router.prepare(packet(1,3,1),now,now,7),"cannot start with pulse");
    auto handshake=router.prepare(packet(1),now,now,7);check(handshake.has_value(),"neutral handshake");send(*handshake);
    check(!apfi_tick(false,0),"neutral does not press");
    auto pulse=router.prepare(packet(2,3,1),now,now,7);check(pulse.has_value(),"fresh pulse accepted");send(*pulse);
    check(apfi_tick(false,0),"pulse presses");
    auto again=router.prepare(packet(3,3,1),now,now,7);send(*again);check(apfi_tick(false,50),"same action still within pulse");
    check(!apfi_tick(false,31),"same action did not restart timer");
    send(packet(5,3,2));check(apfi_tick(false,0),"second action presses");
    auto stop=router.stop();check(stop.has_value(),"stop packet built");
    // Direct test packet used sequence 5; use a fresh neutral for receiver cancel.
    send(packet(6));check(!apfi_tick(false,0),"neutral immediately cancels");
    send(packet(7,3,3));check(apfi_tick(false,0),"new pulse");
    check(!apfi_tick(true,1),"physical L2 wins");
    send(packet(8,3,4));check(!apfi_tick(false,0),"manual input requires a new handshake");
    send(packet(9));apfi_tick(false,0);send(packet(10,3,5));check(apfi_tick(false,0),"rearmed pulse");
    check(!apfi_tick(false,150),"TTL cancels and disarms");
    send(packet(11,3,6));check(!apfi_tick(false,0),"expired pulse cannot resume without handshake");
    send(packet(12));apfi_tick(false,0);send(packet(13,3,7));apfi_tick(false,0);
    send(packet(13,3,7));check(!apfi_tick(false,1),"replay cancels");
    send(packet(14));apfi_tick(false,0);auto corrupt=packet(15,3,8);corrupt[26]^=1;send(corrupt);check(!apfi_tick(false,0),"bad checksum cancels");
    check(!router.prepare(packet(4,3,2),now,now,7),"stop requires neutral again");
    check(router.retryable() && router.rejection()==Router::Rejection::AwaitingNeutral,"Neutral handshake wait is recoverable");
    check(!router.prepare(packet(5),now,now+75'000'000ULL,7),"stale frame rejected");
    check(router.retryable() && router.rejection()==Router::Rejection::Expired,"Delayed frame is not a permanent user stop");
    check(!router.prepare(packet(5),now,now,8),"old settings rejected");
    check(!router.retryable(),"Invalid settings still require stop");
    check(!router.prepare(packet(5),now+2'000'000ULL,now,7),"future timestamp rejected");
    check(router.prepare(packet(5),now,now,7).has_value(),"valid neutral after bad packets");
    check(!router.prepare(packet(5),now,now,7),"duplicate source rejected");
    auto final=router.stop();check(final && (*final)[5]==0 && (*final)[21]==1,"stop is neutral with 1 ms TTL");
    Router recovery;
    auto neutral=recovery.prepare(packet(1,0,0,3500),now,now,7);
    check(neutral.has_value(),"Recovery session establishes neutral");send(*neutral);check(!apfi_tick(false,0),"Neutral does not cast");
    auto recoveryPulse=recovery.prepare(packet(2,3,1,3500),now,now,7);
    check(recoveryPulse.has_value(),"Fresh fishing pulse accepted");send(*recoveryPulse);check(apfi_tick(false,0),"Fresh pulse reaches receiver");
    check(!recovery.prepare(packet(3,3,1,3500),now,now+80'000'000ULL,7) && recovery.retryable(),"Expired retransmission dropped");
    auto cancel=recovery.stop();check(cancel.has_value(),"Recovery builds cancellation");send(*cancel);
    check(!apfi_tick(false,0) && !apfi_remaining,"Expired result cancels active L2 immediately");
    check(!recovery.prepare(packet(4,3,1,3500),now,now,7) && recovery.retryable(),"Action cannot bypass neutral recovery");
    neutral=recovery.prepare(packet(1,0,0,3501),now,now,7);
    check(neutral.has_value(),"Fresh worker session accepted");send(*neutral);check(!apfi_tick(false,0),"Recovery handshake cannot cast or reel");
    recoveryPulse=recovery.prepare(packet(2,3,1,3501),now,now+1'500'000ULL,7);
    check(recoveryPulse && (*recoveryPulse)[21]==148 && !recovery.retryable(),"Recovered pulse rounds remaining lease down and clears rejection");
    send(*recoveryPulse);check(apfi_tick(false,0),"New measured action works after recovery");
    std::cout<<"Fishing router and actual GPC receiver checks passed\n";
}
