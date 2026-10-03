#include "titan/swing_feedback.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <iostream>
using uint8=std::uint8_t;using uint16=std::uint16_t;using uint32=std::uint32_t;
using int16=std::int16_t;
constexpr bool TRUE=true,FALSE=false;
std::array<uint8,255> feedback{};bool ready=false;
bool gcv_ready(){const bool result=ready;ready=false;return result;}
uint8 gcv_read(uint8 offset){return feedback.at(offset);}
template<class T>void gcv_read(uint8 offset,T* value){*value=0;for(std::size_t i=0;i<sizeof(T);++i)*value=static_cast<T>((*value<<8)|feedback.at(offset+i));}
#include "../../gpc/include/apollo_swing_receiver.gph"
using Router=apollo::titan::SwingFeedbackRouter;
int checks=0;
void check(bool condition,const char* message){++checks;if(!condition){std::cerr<<"FAIL: "<<message<<'\n';std::exit(1);}}
void put(Router::Payload& bytes,int offset,int count,uint32 value){while(count--){bytes[offset+count]=uint8(value);value>>=8;}}
uint32 get(const Router::Payload& bytes,int offset,int count){uint32 value=0;while(count--)value=(value<<8)|bytes[offset++];return value;}
void seal(Router::Payload& bytes){uint16 sum=0;for(int i=0;i<34;++i)sum+=bytes[i];put(bytes,34,2,sum);}
Router::Payload packet(uint32 sequence,uint8 flags=0,uint16 action=0,uint16 wait=0,uint8 button=1,uint32 revision=7,uint32 session=123,uint16 ttl=150){
    Router::Payload bytes{};put(bytes,0,4,0x41505357);bytes[4]=3;bytes[5]=flags;put(bytes,6,2,36);put(bytes,8,4,session);put(bytes,12,4,sequence);
    put(bytes,16,2,action);put(bytes,18,2,flags==3?80:0);put(bytes,20,2,ttl);put(bytes,22,4,revision);bytes[26]=button;put(bytes,28,2,wait);seal(bytes);return bytes;
}
void send(const Router::Payload& bytes){std::copy(bytes.begin(),bytes.end(),feedback.begin());ready=true;}
bool receive(const Router::Payload& bytes,uint32 elapsed=0,bool held=false){send(bytes);return apsw_tick(held,elapsed);}
int main(){
    const std::uint64_t now=1'000'000'000ULL;Router router;
    check(!router.prepare(packet(1,3,1),now,now,7),"First action requires neutral");
    check(router.retryable()&&router.rejection()==Router::Rejection::AwaitingNeutral,"Waiting for neutral can recover without turning the user's setting off");
    const auto neutral=router.prepare(packet(1),now,now,7);check(neutral.has_value(),"Fresh neutral handshake accepted");
    check(!receive(*neutral),"Neutral never presses a button");
    const auto scheduled=router.prepare(packet(2,3,1,200),now-20'000'000ULL,now,7);
    check(scheduled&&get(*scheduled,20,2)==130&&get(*scheduled,28,2)==180,"Host transit subtracts elapsed time from wait and lease");
    check(!receive(*scheduled),"Scheduled swing waits");
    auto heartbeat=router.prepare(packet(3,1),now,now,7);check(heartbeat.has_value(),"Heartbeat accepted");
    check(!receive(*heartbeat,100)&&apsw_wait==80,"Heartbeat refreshes lease without restarting wait");
    auto duplicate=router.prepare(packet(4,3,1,200),now,now,7);check(duplicate.has_value(),"Repeated action can carry a fresh frame sequence");
    check(!receive(*duplicate,60)&&apsw_wait==20,"Repeated action does not restart waiting");
    check(apsw_tick(false,20)&&apsw_remaining==80,"Swing begins when scheduled wait elapses");
    heartbeat=router.prepare(packet(5,1),now,now,7);check(receive(*heartbeat,50)&&apsw_remaining==30,"Heartbeat cannot extend pulse length");
    check(!apsw_tick(false,30),"Pulse ends after its bounded duration");
    duplicate=router.prepare(packet(6,3,1),now,now,7);check(!receive(*duplicate),"Same action cannot fire twice");
    auto next=router.prepare(packet(7,3,2,40),now,now,7);check(!receive(*next),"Next action can be scheduled");
    const auto stopped=router.stop();check(stopped&&(*stopped)[5]==8&&get(*stopped,20,2)==1&&get(*stopped,28,2)==0,"Stop generates explicit abort with no scheduled action");
    check(!receive(*stopped)&&!apsw_pending&&!apsw_remaining,"Stop immediately cancels scheduled output");
    check(!router.stop(),"Repeated stop has no redundant output");
    check(!router.prepare(packet(8,3,3),now,now,7),"Stopped router requires neutral before any action");

    check(!receive(packet(1,0,0,0,1,7,200)),"Receiver can establish a new neutral session");
    check(!receive(packet(2,3,1,100,1,7,200)),"Receiver schedules action");
    check(!apsw_tick(true,10)&&!apsw_pending&&!apsw_armed,"Physical Circle stop cancels and disarms while waiting");
    check(!receive(packet(3,3,2,0,1,7,200)),"Actions received after manual override are consumed while disarmed");
    receive(packet(4,0,0,0,1,7,200));
    check(!receive(packet(5,3,2,0,1,7,200)),"Consumed manual-override action cannot retrigger after neutral");
    check(receive(packet(6,3,3,0,1,7,200)),"A later action fires after neutral");
    check(!apsw_tick(true,1)&&!apsw_remaining,"Circle stop also cancels an active pulse");
    receive(packet(7,0,0,0,1,7,200));receive(packet(8,3,4,120,1,7,200,50));
    check(!apsw_tick(false,50)&&!apsw_armed&&!apsw_pending,"Lease expiry cancels scheduled action");
    check(!receive(packet(9,1,0,0,1,7,200)),"Heartbeat cannot rearm an expired lease");
    receive(packet(10,0,0,0,1,7,200));check(!receive(packet(11,3,4,0,1,7,200)),"Expired action remains consumed across neutral");
    check(receive(packet(12,3,5,0,1,7,200)),"Fresh action can run after expiry and neutral");
    check(!receive(packet(12,3,5,0,1,7,200))&&!apsw_armed,"Replayed frame cancels active pulse");
    receive(packet(13,0,0,0,1,7,200));auto corrupt=packet(14,3,6,0,1,7,200);corrupt[30]^=1;
    check(!receive(corrupt)&&!apsw_armed,"Malformed checksum cancels and disarms");
    receive(packet(15,0,0,0,1,7,200));
    check(!receive(packet(16,3,7,0,2,7,200))&&!apsw_armed,"Changed button requires neutral");
    receive(packet(17,0,0,0,2,7,200));check(!receive(packet(18,3,7,0,2,7,200)),"Rejected changed-button action stays consumed");
    check(receive(packet(19,3,8,0,2,7,200))&&apsw_button==2,"Neutral selects Square without accepting arbitrary button IDs");
    check(!receive(packet(20,3,9,0,2,8,200))&&!apsw_armed,"Changed settings revision requires neutral");
    receive(packet(21,0,0,0,3,8,200));check(receive(packet(22,3,10,0,3,8,200))&&apsw_button==3,"New revision and Circle can be armed with neutral");
    check(!receive(packet(23,8,0,0,3,8,200))&&!apsw_remaining,"Explicit abort cancels active pulse");
    receive(packet(24,0,0,0,3,8,200));
    receive(packet(25,3,11,60,3,8,200));
    check(receive(packet(26,3,12,0,3,8,200),70)&&apsw_remaining==70,"Overrun consumes pulse time and another action cannot interrupt");
    check(!apsw_tick(false,70),"Elapsed wait plus pulse never creates an extra full pulse");
    check(!receive(packet(27,3,12,0,3,8,200)),"Action consumed while another swing runs is never queued");

    Router validation;
    check(!validation.prepare(packet(1),now-75'000'000ULL,now,7),"75 ms capture age expires");
    check(validation.retryable()&&validation.rejection()==Router::Rejection::Expired,"Expired frame is a recoverable drop, not permanent disarm");
    check(!validation.prepare(packet(1),now+2'000'000ULL,now,7),"Future capture timestamp is rejected");
    check(!validation.retryable(),"Invalid timestamp remains a hard error");
    check(!validation.prepare(packet(1),now,now,8),"Receiver revision must match active host settings");
    check(validation.prepare(packet(1),now,now,7).has_value(),"Valid neutral survives failed candidates");
    check(!validation.retryable()&&validation.rejection()==Router::Rejection::None,"Fresh input clears rejection status");
    check(!validation.prepare(packet(1),now,now,7),"Duplicate source sequence rejected");
    check(!validation.prepare(packet(2,3,1,0,2),now,now,7),"Host button change requires neutral");
    check(!validation.prepare(packet(2,3,1,0,1,8),now,now,8),"Host revision change requires neutral");
    check(validation.prepare(packet(2,0,0,0,2,8),now,now,8).has_value(),"Neutral changes host revision and button");
    for(int invalidButton:{0,4,255})check(!validation.prepare(packet(3,0,0,0,uint8(invalidButton),8),now,now,8),"Host rejects arbitrary button identifiers");
    auto reserved=packet(3,0,0,0,2,8);reserved[27]=1;seal(reserved);check(!validation.prepare(reserved,now,now,8),"Reserved bytes must be zero");
    check(!validation.prepare(packet(3,3,1,751,2,8),now,now,8),"Wait above 750 ms rejected");
    check(!validation.prepare(packet(3,1,0,1,2,8),now,now,8),"Heartbeat cannot schedule a wait");
    auto invalidPulse=packet(3,3,1,0,2,8);put(invalidPulse,18,2,601);seal(invalidPulse);check(!validation.prepare(invalidPulse,now,now,8),"Pulse above 600 ms rejected");
    put(invalidPulse,18,2,39);seal(invalidPulse);check(!validation.prepare(invalidPulse,now,now,8),"Pulse below 40 ms rejected");
    const auto rounded=validation.prepare(packet(3,3,1,1,2,8),now-1'500'000ULL,now,8);
    check(rounded&&get(*rounded,20,2)==148&&get(*rounded,28,2)==0,"Lease rounds down remaining validity and elapsed wait clamps at zero");
    check(!receive(packet(28,0,0,0,255,8,200))&&!apsw_armed,"Receiver independently rejects arbitrary buttons");

    Router recovery;
    auto recoveryNeutral=recovery.prepare(packet(1,0,0,0,1,7,900),now,now,7);
    check(recoveryNeutral&&!receive(*recoveryNeutral),"Recovery test establishes neutral session");
    auto waiting=recovery.prepare(packet(2,3,1,120,1,7,900),now,now,7);
    check(waiting&&!receive(*waiting)&&apsw_pending,"Recovery test queues one future swing");
    check(!recovery.prepare(packet(3,3,1,100,1,7,900),now-80'000'000ULL,now,7)&&recovery.retryable(),"Delayed action is rejected without relaxing capture age");
    auto cancel=recovery.suspend();
    check(cancel&&!receive(*cancel)&&!apsw_pending,"Recoverable drop cancels the receiver's queued swing immediately");
    check(!recovery.prepare(packet(4,3,1,80,1,7,900),now,now,7)&&recovery.retryable(),"Fresh action after cancellation still waits for neutral");
    recoveryNeutral=recovery.prepare(packet(5,0,0,0,1,7,900),now,now,7);
    check(recoveryNeutral&&!receive(*recoveryNeutral),"Fresh neutral restores output without a user toggle");
    waiting=recovery.prepare(packet(6,3,1,0,1,7,900),now,now,7);
    check(waiting&&!receive(*waiting),"Cancelled action cannot fire again after recovery");
    waiting=recovery.prepare(packet(7,3,2,0,1,7,900),now,now,7);
    check(waiting&&receive(*waiting),"Next measured pitch can swing after recovery");
    auto malformed=packet(8,0,0,0,1,7,900);malformed[30]^=1;
    check(!recovery.prepare(malformed,now,now,7)&&!recovery.retryable(),"Corrupt packets still require permanent disarm");

    Router fullSwing;
    auto fullNeutral=fullSwing.prepare(packet(1,0,0,0,1,7,1000),now,now,7);
    check(fullNeutral&&!receive(*fullNeutral),"Full swing starts with neutral handshake");
    auto full=packet(2,3,1,0,1,7,1000);put(full,18,2,350);seal(full);
    auto accepted=fullSwing.prepare(full,now,now,7);
    check(accepted&&receive(*accepted)&&apsw_remaining==350,"350 ms full swing accepted by host and GPC");
    check(apsw_tick(false,75)&&apsw_remaining==275,"Started press progresses without extending duration");
    auto gap=fullSwing.suspend();
    check(gap&&receive(*gap)&&apsw_remaining==275,"Late frame cancels waiting work but cannot truncate started press");
    check(apsw_tick(false,150)&&apsw_remaining==125&&!apsw_armed,"Finite full swing survives expired vision lease");
    auto abort=fullSwing.stop();
    check(abort&&(*abort)[5]==8&&!receive(*abort)&&!apsw_remaining,"Explicit user Stop still aborts a suspended full swing immediately");
    receive(packet(1,0,0,0,1,7,1001));
    full=packet(2,3,1,0,1,7,1001);put(full,18,2,600);seal(full);
    check(receive(full)&&apsw_tick(false,599)&&!apsw_tick(false,1),"Longest full swing ends at exactly 600 ms even without heartbeats");
    check(!receive(packet(3,3,1,0,1,7,1001)),"Completing a hold never replays the same action");
    receive(packet(4,0,0,0,1,7,1001));
    full=packet(5,3,2,0,1,7,1001);put(full,18,2,350);seal(full);receive(full);
    check(!apsw_tick(true,1)&&!apsw_remaining,"Physical Circle aborts a long full swing immediately");
    Router pciRouter;
    auto pn=pciRouter.prepare(packet(1,0,0,0,1,7,2000),now,now,7);
    check(pn&&!receive(*pn)&&!apsw_pci_override(0,0),"Neutral has no PCI control");
    auto pp=packet(2,3,1,0,1,7,2000);put(pp,18,2,350);
    pp[30]=1;pp[31]=30;pp[32]=160;pp[33]=75;seal(pp);
    auto pa=pciRouter.prepare(pp,now-20'000'000,now,7);
    check(pa&&(*pa)[33]==55&&receive(*pa)&&apsw_pci_x==-70&&apsw_pci_y==60,
        "PCI axes decode correctly and lease deducts processing age");
    check(apsw_pci_override(0,0),"Centered manual stick permits PCI");
    check(!apsw_pci_override(20,0)&&!apsw_pci_override(15,0)&&apsw_pci_override(11,0),
        "Manual override is immediate and hysteresis prevents handoff chatter");
    check(!apsw_pci_override(0,-20)&&apsw_pci_override(0,0),"Negative vertical manual axis also wins");
    check(apsw_tick(false,55)&&!apsw_pci_override(0,0)&&apsw_remaining==295,
        "PCI expires independently without truncating the full swing");
    pp=packet(3,3,1,0,1,7,2000);pp[30]=1;pp[31]=200;pp[32]=0;pp[33]=75;seal(pp);
    pa=pciRouter.prepare(pp,now,now,7);
    check(pa&&receive(*pa)&&apsw_pci_override(0,0)&&apsw_remaining==295,"Fresh PCI heartbeat cannot extend swing hold");
    auto ps=pciRouter.suspend();
    check(ps&&receive(*ps)&&!apsw_pci_override(0,0),"Suspend immediately releases axes but preserves finite button hold");
    auto hard=pciRouter.stop();check(hard&&!receive(*hard)&&!apsw_pci_override(0,0),"Hard stop cancels both outputs");
    for(int index=0;index<6;++index){
        auto bad=pp;
        if(index==0)bad[30]=2;
        if(index==1)bad[31]=201;
        if(index==2)bad[32]=201;
        if(index==3)bad[33]=76;
        if(index==4)bad[33]=0;
        if(index==5)bad[30]=0;
        seal(bad);
        check(!pciRouter.prepare(bad,now,now,7)&&!pciRouter.retryable(),"Host rejects invalid PCI fields");
        check(!receive(bad)&&!apsw_pci_override(0,0),"GPC independently rejects invalid PCI fields");
    }
    auto badNeutral=packet(4,0,0,0,1,7,2000);badNeutral[30]=1;badNeutral[31]=100;badNeutral[32]=100;badNeutral[33]=75;seal(badNeutral);
    check(!pciRouter.prepare(badNeutral,now,now,7)&&!receive(badNeutral),"Neutral cannot carry active PCI");
    auto legacy=packet(4);legacy[4]=2;seal(legacy);
    check(!pciRouter.prepare(legacy,now,now,7)&&!receive(legacy),"Unverified legacy protocol cannot arm receiver");
    // Use the real GPC state machine: an off-center physical stick wins outside
    // the window, but cannot dilute the calibrated target during the swing.
    auto snapPacket=[](uint32 seq,uint16 wait=0,uint16 pulse=600,uint16 action=1){
        auto bytes=packet(seq,3,action,wait,1,7,3000);put(bytes,18,2,pulse);
        bytes[30]=3;bytes[31]=170;bytes[32]=80;bytes[33]=75;seal(bytes);return bytes;
    };
    Router snapRouter;
    auto sn=snapRouter.prepare(packet(1,0,0,0,1,7,3000),now,now,7);
    check(sn&&!receive(*sn),"Snap begins with a new neutral session");
    auto sp=snapRouter.prepare(snapPacket(2,100),now,now,7);
    check(sp&&!receive(*sp)&&!apsw_pci_override(-100,100),"Snap cannot override a stick early in the pitch");
    check(!apsw_tick(false,49)&&!apsw_pci_override(0,0),"Even centered sticks remain manual outside the window");
    check(!apsw_tick(false,1)&&apsw_pci_override(-100,100)&&apsw_pci_x==70&&apsw_pci_y==-20,
        "Snap starts exactly 50 ms before the press and overrides a fully held stick");
    check(!apsw_tick(false,25)&&!apsw_pci_override(-100,100),"Expired snap axes release independently while swing is waiting");
    sp=snapRouter.prepare(snapPacket(3,25),now-20'000'000,now,7);
    check(sp&&(*sp)[33]==55&&!receive(*sp)&&apsw_pci_override(-100,100)&&apsw_wait==25,
        "Fresh snap axes restore the existing action without moving its deadline");
    check(apsw_tick(false,25)&&apsw_remaining==600&&apsw_pci_override(-100,100),"Snap remains active when the button begins");
    for(uint32 seq=4;seq<=9;++seq){
        sp=snapRouter.prepare(snapPacket(seq),now,now,7);
        check(sp&&receive(*sp,50)&&apsw_pci_override(-100,100),"Fresh heartbeats maintain a bounded snap");
    }
    sp=snapRouter.prepare(snapPacket(10),now,now,7);
    check(sp&&receive(*sp,50)&&!apsw_pci_override(0,0)&&!apsw_pci_override(-100,100)&&apsw_remaining==250,
        "Snap ends after 350 ms even when a longer button hold and fresh packets remain");
    sp=snapRouter.prepare(snapPacket(11),now,now,7);
    check(sp&&receive(*sp)&&!apsw_pci_override(0,0),"Repeated action cannot restart a completed snap");
    sp=snapRouter.prepare(snapPacket(12,0,600,2),now,now,7);
    check(sp&&receive(*sp)&&!apsw_pci_override(0,0),"Action consumed during another pulse cannot seize PCI");
    apsw_tick(false,250);
    receive(packet(13,0,0,0,1,7,3000));
    check(!receive(snapPacket(14,0,600,2))&&!apsw_pci_override(0,0),"Consumed action still cannot seize PCI after rearming");
    check(receive(snapPacket(15,0,40,3))&&apsw_pci_override(-100,100),"A new short swing can snap");
    check(!apsw_tick(false,40)&&!apsw_pci_override(0,0),"Short button hold ends snap at 40 ms");
    check(receive(snapPacket(16,0,350,4))&&apsw_pci_override(-100,100),"Another genuine swing can snap");
    check(!apsw_tick(true,1)&&!apsw_pci_override(0,0),"Physical Circle cancels snap immediately");
    receive(packet(17,0,0,0,1,7,3000));receive(snapPacket(18,0,350,5));
    check(receive(packet(19,0,0,0,1,7,3000))&&!apsw_pci_override(0,0),"Neutral suspension releases snap while preserving committed button hold");
    check(!receive(packet(20,8,0,0,1,7,3000))&&!apsw_pci_override(0,0),"Explicit Stop cancels both snap and button");
    auto badSnap=packet(21,1,0,0,1,7,3000);badSnap[30]=3;badSnap[31]=100;badSnap[32]=100;badSnap[33]=75;seal(badSnap);
    check(!snapRouter.prepare(badSnap,now,now,7)&&!receive(badSnap),"Host and receiver forbid snap without a scheduled action");
    std::cout<<checks<<" swing router and actual GPC receiver checks passed\n";
}
