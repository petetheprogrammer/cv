#include "titan/aim_feedback.h"
#include "titan/aim_hold.h"
#include <array>
#include <algorithm>
#include <cmath>
#include <bit>
#include <cstdlib>
#include <iostream>
#include <type_traits>
#include <utility>
using uint8=std::uint8_t;
using uint16=std::uint16_t;
using uint32=std::uint32_t;
using int16=std::int16_t;
using fix32=double;
constexpr bool TRUE=true,FALSE=false;
// Stubs provide GCV/get_actual to the actual GPC header. No USB is opened.
enum : uint8 {PS4_CROSS,PS4_CIRCLE,PS4_SQUARE,PS4_TRIANGLE,PS4_L1,PS4_R1,PS4_SHARE,PS4_OPTIONS,
 PS4_L3,PS4_R3,PS4_UP,PS4_DOWN,PS4_LEFT,PS4_RIGHT,PS4_PS,PS4_TOUCH,PS4_L2,PS4_R2,PS4_RX,PS4_RY};
std::array<uint8,255> buffer{};
std::array<double,20> physical{}, output{};
bool updated{};
double get_actual(uint8 button) {return physical.at(button);}
void set_val(uint8 control,double value) {output.at(control)=value;}
double clamp(double value,double lower,double upper) {return std::clamp(value,lower,upper);}
bool gcv_ready() {return std::exchange(updated,false);}
uint8 gcv_read(uint8 offset) {return buffer.at(offset);}
template<class T> void gcv_read(uint8 offset,T* value) {
    std::make_unsigned_t<T> result{};
    for(unsigned i=0;i<sizeof(T);++i) result=static_cast<decltype(result)>((result<<8)|buffer.at(offset+i));
    *value=std::bit_cast<T>(result);
}
#include "../../gpc/include/apollo_aim_receiver.gph"
void vm_output() {output=physical;apai_apply();}
int checks{};
void check(bool value,const char* label) {++checks;if(!value){std::cerr<<label<<'\n';std::exit(1);}}
void put(int offset,uint32 value,int size) {for(int i=size-1;i>=0;--i){buffer[offset+i]=value;value>>=8;}}
void checksum() {unsigned sum=0;for(int i=0;i<30;++i)sum+=buffer[i];put(30,sum,2);}
void packet(uint32 seq,bool active=false,int x=0,int y=0,uint32 session=123) {
    buffer.fill(0);put(0,0x41504149,4);buffer[4]=1;buffer[5]=active;put(6,32,2);
    put(8,session,4);put(12,seq,4);put(16,static_cast<uint16>(x),2);put(18,static_cast<uint16>(y),2);
    buffer[20]=16;put(22,50,2);put(24,1,4);checksum();updated=true;
}
int main() {
    packet(1);apai_tick(1);check(apai_session==123&&!apai_active,"neutral handshake");
    physical[16]=100;packet(2,true,-1234,3500);apai_tick(1);
    check(apai_active&&apai_x==-1234&&apai_y==3500,"signed correction decoded");
    physical[PS4_RX]=0;physical[PS4_RY]=0;physical[PS4_CROSS]=100;
    vm_output();
    check(output[PS4_RX]==-12.34&&output[PS4_RY]==35,"centered physical stick still receives automatic pull");
    check(output[PS4_CROSS]==100&&output[PS4_L2]==100,"other controls pass through during assistance");
    physical[PS4_RX]=12.34;physical[PS4_RY]=-35;vm_output();
    check(output==physical,"opposing physical stick immediately overrides all assistance");
    apai_tick(49);check(apai_active,"lease before expiry");apai_tick(1);check(!apai_active,"50ms watchdog expires");
    vm_output();check(output==physical,"lease expiry restores physical stick");
    packet(3,true,100,0);apai_tick(1);physical[16]=0;apai_tick(0);check(!apai_active,"release passthrough");
    vm_output();check(output==physical,"activation release restores physical stick");
    physical[16]=100;packet(3,true,100,0);apai_tick(0);check(!apai_active,"duplicate cannot renew");
    for(const auto [x,y]:{std::pair{10001,0},{-10001,0},{0,10001},{0,-10001}}) {
        packet(4,true,x,y);apai_tick(0);check(!apai_active,"out of range rejected on either signed axis");
    }
    packet(5,true,100,0);apai_tick(0);check(apai_active,"valid reacquisition");
    packet(6,true,100,0);buffer[30]^=1;apai_tick(0);check(!apai_active,"checksum cancels");
    packet(1,true,100,0,456);apai_tick(0);check(!apai_active&&apai_session==123,"new worker cannot start mid-hold");
    physical[16]=0;packet(1,false,0,0,456);apai_tick(0);check(apai_session==456,"new neutral worker accepted");
    physical[16]=9;packet(2,true,100,0,456);apai_tick(0);check(!apai_active,"trigger threshold");
    physical[16]=10;packet(3,true,100,0,456);apai_tick(0);check(apai_active,"trigger activates at ten percent");
    packet(4,true,0,0,456);apai_tick(0);vm_output();
    check(apai_active&&output==physical,"visible centered target preserves manual aim");
    packet(5,false,0,0,456);apai_tick(0);vm_output();
    check(!apai_active&&output==physical,"target loss immediately restores physical stick");
    physical[PS4_RX]=0;physical[PS4_RY]=0;
    packet(6,true,-10000,10000,456);apai_tick(0);vm_output();
    check(apai_active&&output[PS4_RX]==-100&&output[PS4_RY]==100,"full-range signed correction reaches physical output");
    apai_tick(50);vm_output();check(!apai_active&&output==physical,"full-strength correction expires to passthrough");
    for(int length=0;length<32;++length) {
        apollo::titan::AimFeedbackRouter router;
        check(!router.prepare(std::span(buffer.data(),length),1'000'000'000,1'001'000'000,16,1,true),"host truncation");
    }
    apollo::titan::AimFeedbackRouter router;
    packet(1,true,-10000,10000);
    auto result=router.prepare(std::span(buffer.data(),32),1'000'000'000,1'020'000'000,16,1,true);
    check(result&&(*result)[23]==30,"host deducts frame age");
    check(!router.prepare(std::span(buffer.data(),32),1'000'000'000,1'020'000'000,16,1,true),"host replay");
    packet(2,true,123,0);
    check(!router.prepare(std::span(buffer.data(),32),1'000'000'000,1'050'000'000,16,1,true),"host expired frame");
    check(!router.prepare(std::span(buffer.data(),32),1'000'000'000,1'010'000'000,16,2,true),"host stale settings");
    result=router.prepare(std::span(buffer.data(),32),1'000'000'000,1'010'000'000,16,1,false);
    check(result&&!(*result)[5]&&!(*result)[16]&&!(*result)[17],"released host sends neutral");
    auto stop=router.stop();check(stop&&!(*stop)[5]&&(*stop)[23]==1,"explicit stop packet");
    check(!router.stop(),"stop once");
    for(const auto [x,y]:{std::pair{10001,0},{-10001,0},{0,10001},{0,-10001}}) {
        packet(3,true,x,y);
        check(!router.prepare(std::span(buffer.data(),32),1'000'000'000,1'010'000'000,16,1,true),"host rejects corrections above full signed range");
    }
    apollo::titan::AimHoldTracker holds;
    apollo::core::ControllerState input;input.connected=true;input.triggers[0]=1;
    holds.update(input,100);auto first=holds.snapshot(16,100);check(first.held&&first.pressedNs==100,"hold starts");
    input.triggers[0]=0;holds.update(input,200);input.triggers[0]=1;holds.update(input,300);
    check(holds.snapshot(16,300).generation>first.generation,"coalesced release/repress invalidates old hold");
    check(!holds.snapshot(16,75'000'300).held,"stale native hold");
    holds.clear();check(!holds.snapshot(16,400).held,"disconnect clears hold");
    apai_active=true;apai_x=10000;apai_y=0;
    double previousHelp=101;
    for(int x:{0,8,16,24,32,40,60,100}) {
        physical[PS4_RX]=x;physical[PS4_RY]=0;vm_output();
        const auto help=output[PS4_RX]-x;
        check(help>=0&&help<=previousHelp,"same-direction assistance fades monotonically without slowing manual input");
        previousHelp=help;
        if(x>=40)check(output==physical,"large same-direction movement is exact physical passthrough");
    }
    physical[PS4_RX]=9;physical[PS4_RY]=0;apai_x=-10000;vm_output();
    check(output==physical,"light deliberate movement away cannot be cancelled or reversed");
    physical[PS4_RX]=-3;apai_x=2000;vm_output();
    check(output[PS4_RX]==17,"small resting drift does not disable assistance");
    // Exercise direction, output bounds and cross-axis escape over a stick grid.
    for(int ax:{-10000,-3500,0,3500,10000})for(int ay:{-10000,-3500,0,3500,10000})for(int x=-100;x<=100;x+=5)for(int y=-100;y<=100;y+=5) {
        apai_x=ax;apai_y=ay;physical[PS4_RX]=x;physical[PS4_RY]=y;vm_output();
        check(std::abs(output[PS4_RX])<=100&&std::abs(output[PS4_RY])<=100,"blended output remains in range");
        const bool opposing=(std::abs(x)>8&&x*ax<0)||(std::abs(y)>8&&y*ay<0);
        if(std::max(std::abs(x),std::abs(y))>=40||opposing||(!ax&&!ay))
            check(output==physical,"manual override or zero assistance preserves the entire physical state");
        if(std::abs(x)>8)check(output[PS4_RX]*x>0&&std::abs(output[PS4_RX])>=std::abs(x),"deliberate X movement is never slowed or reversed");
        if(std::abs(y)>8)check(output[PS4_RY]*y>0&&std::abs(output[PS4_RY])>=std::abs(y),"deliberate Y movement is never slowed or reversed");
    }
    // Native host adds recoil to validated vision feedback. No fabricated
    // target is needed, and an independent R2 hold authorizes recoil only.
    apollo::titan::AimFeedbackRouter recoilRouter;
    physical.fill(0); apai_cancel();
    auto deliver=[&](const std::optional<apollo::titan::AimFeedbackRouter::Payload>& payload) {
        check(payload.has_value(),"recoil routing accepted");
        std::copy(payload->begin(),payload->end(),buffer.begin());updated=true;apai_tick(0);vm_output();
    };
    auto routed=[&](uint32 seq,bool target,int x,int y,bool aimHeld,bool fireHeld,bool enabled=true,int rx=-3,int ry=10) {
        packet(seq,target,x,y,900);
        return recoilRouter.prepare(std::span(buffer.data(),32),1'000'000'000,1'001'000'000,16,1,aimHeld,{enabled,rx,ry,fireHeld});
    };
    deliver(routed(1,false,0,0,false,false));
    check(apai_version==2 && apai_recoil_enabled && !apai_active && !apai_recoil_active,"v2 neutral handshake arms the configured R2 channel");
    physical[PS4_R2]=100;
    deliver(routed(2,false,0,0,false,true));
    check(!apai_active && apai_recoil_active && output[PS4_RX]==-3 && output[PS4_RY]==10,"R2 recoil runs without L2 or a detected target");
    check(output[PS4_R2]==100 && output[PS4_CROSS]==0,"recoil never synthesizes fire or another button");
    physical[PS4_R2]=0;apai_tick(0);vm_output();
    check(!apai_recoil_active && output==physical,"physical R2 release stops recoil without waiting for another frame");
    physical[PS4_R2]=100;physical[PS4_L2]=100;
    deliver(routed(3,true,2000,-400,true,true));
    check(apai_active && apai_recoil_active && output[PS4_RX]==17 && output[PS4_RY]==6,"target correction and signed recoil combine once");
    physical[PS4_L2]=0;apai_tick(0);vm_output();
    check(!apai_active && apai_recoil_active && output[PS4_RX]==-3 && output[PS4_RY]==10,"releasing aim hold preserves firing recoil");
    physical[PS4_L2]=100;
    deliver(routed(4,true,2000,-400,true,true));
    physical[PS4_R2]=0;apai_tick(0);vm_output();
    check(apai_active && !apai_recoil_active && output[PS4_RX]==20 && output[PS4_RY]==-4,"releasing fire preserves held target assistance");
    physical[PS4_R2]=100;
    deliver(routed(5,true,10000,-10000,true,true,true,100,-100));
    check(output[PS4_RX]==100 && output[PS4_RY]==-100,"combined recoil and assistance are clamped to stick limits");
    physical[PS4_RX]=-9;vm_output();
    check(output==physical,"manual movement opposing combined correction immediately wins");
    physical[PS4_RX]=40;vm_output();check(output==physical,"large manual movement bypasses both correction channels");
    physical[PS4_RX]=0;apai_tick(49);vm_output();
    check(!apai_active && !apai_recoil_active && output==physical,"deducted 49ms lease expires both channels");
    deliver(routed(6,false,0,0,false,true));
    deliver(recoilRouter.stop());
    check(!apai_active && !apai_recoil_active && output==physical,"explicit master stop cancels recoil while R2 remains held");
    // Turning recoil off cannot leak its previous amplitudes into the next packet.
    auto disabled=routed(7,true,100,0,true,true,false);
    check(disabled && (*disabled)[5]==1 && !(*disabled)[21] && !(*disabled)[28] && !(*disabled)[29],"disabled recoil emits only target assistance");
    deliver(disabled);
    check(!apai_recoil_active,"recoil disable immediately cancels the receiver even mid-hold");
    physical.fill(0);deliver(routed(8,false,0,0,false,false));
    physical[PS4_R2]=100;deliver(routed(9,false,0,0,false,true,true,0,0));
    check(!apai_recoil_active && output==physical,"zero X/Y values have no output");
    for(const auto [x,y]:{std::pair{101,0},{-101,0},{0,101},{0,-101}}) {
        check(!routed(10,false,0,0,false,true,true,x,y),"host rejects out of range recoil on either axis");
    }
    packet(10,false,0,0,900);
    check(!recoilRouter.prepare(std::span(buffer.data(),32),1'000'000'000,1'050'000'000,16,1,false,{true,0,10,true}),"expired frames cannot authorize recoil without a target");
    check(!recoilRouter.prepare(std::span(buffer.data(),32),1'000'000'000,1'001'000'000,16,2,false,{true,0,10,true}),"old settings cannot restore recoil after a toggle");
    for(int malformed=0;malformed<5;++malformed) {
        deliver(routed(10+malformed,false,0,0,false,true));
        check(apai_recoil_active,"malformed packet fixture begins with active recoil");
        if(malformed==0)buffer[28]=101;
        if(malformed==1)buffer[29]=155; // -101
        if(malformed==2)buffer[21]=0; // active recoil without the user's enable
        if(malformed==3)buffer[5]=0; // nonzero amplitudes on a neutral packet
        if(malformed==4)buffer[5]=4; // unknown flag
        put(12,100+malformed,4);checksum();updated=true;apai_tick(0);vm_output();
        check(!apai_active && !apai_recoil_active && output==physical,"malformed recoil cancels both channels");
    }
    packet(1);buffer[4]=2;buffer[21]=1;checksum();updated=true;apai_tick(0);
    check(apai_session==900 && !apai_recoil_active,"a new session cannot initialize while R2 is held");
    // The same edge identity checks gate both native queue requirements.
    holds.clear();input={};input.connected=true;input.triggers[0]=1;input.triggers[1]=1;
    holds.update(input,1000);const auto aimEdge=holds.snapshot(16,1000), fireEdge=holds.snapshot(17,1000);
    check(holds.matches(aimEdge,1000)&&holds.matches(fireEdge,1000),"independent aim and fire holds match when fresh");
    input.triggers[1]=0;holds.update(input,2000);input.triggers[1]=1;holds.update(input,3000);
    check(holds.matches(aimEdge,3000)&&!holds.matches(fireEdge,3000),"R2 release/repress invalidates queued recoil even if aim hold never changed");
    check(!holds.matches(holds.snapshot(17,3000),75'003'000),"stale recoil hold cannot authorize a write");
    std::cout<<checks<<" aim receiver and routing checks passed\n";
}
