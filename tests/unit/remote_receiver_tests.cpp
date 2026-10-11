#include "remote/receiver.h"
#include <array>
#include <cstdlib>
#include <iostream>
using namespace apollo;
void check(bool v,const char* label){if(!v){std::cerr<<label<<'\n';std::exit(1);}}
template<std::size_t N>void put(std::array<std::uint8_t,N>& b,unsigned off,unsigned value,unsigned n){for(unsigned i=0;i<n;++i){b[off+n-1-i]=value;value>>=8;}}
template<std::size_t N>void sum(std::array<std::uint8_t,N>& b){unsigned n{};for(unsigned i=0;i<N-2;++i)n+=b[i];put(b,N-2,n,2);}
auto swing(unsigned seq,unsigned flags=0,unsigned action=0,unsigned wait=0){
    std::array<std::uint8_t,36> b{};put(b,0,0x41505357,4);b[4]=3;b[5]=flags;put(b,6,36,2);put(b,8,42,4);put(b,12,seq,4);
    put(b,16,action,2);put(b,18,flags==3?100:0,2);put(b,20,75,2);put(b,22,1,4);b[26]=1;put(b,28,wait,2);sum(b);return b;
}
auto green(unsigned seq,unsigned flags=0,unsigned shot=0,unsigned delay=0){
    std::array<std::uint8_t,24> b{};put(b,0,0x41504d47,4);b[4]=1;b[5]=flags;put(b,6,24,2);put(b,8,45,4);put(b,12,seq,4);put(b,16,shot,2);put(b,18,delay,2);put(b,20,75,2);sum(b);return b;
}
auto aim(unsigned seq,unsigned flags=0){
    std::array<std::uint8_t,32> b{};put(b,0,0x41504149,4);b[4]=1;b[5]=flags;put(b,6,32,2);put(b,8,51,4);put(b,12,seq,4);if(flags)put(b,16,5000,2);b[20]=16;put(b,22,50,2);put(b,24,1,4);sum(b);return b;
}
int main(){
    auto aged=swing(2,3,1,10);check(remote::agePacket(aged,2'100'000)&&aged[21]==72&&aged[29]==8,"Queue time reduces TTL and scheduled delay");
    check(!remote::agePacket(aged,72'000'000),"Expired queued action rejected");
    auto neutral=swing(1);neutral[21]=1;sum(neutral);check(remote::agePacket(neutral,2'000'000),"Cancellation remains deliverable within outer deadline");
    std::array<std::uint8_t,64> raw{};raw[0]=1;for(unsigned i=1;i<5;++i)raw[i]=128;raw[8]=8;
    core::ControllerState p;check(remote::decodeDualSenseUsb(raw,p)&&p.connected&&p.neutral(),"USB neutral mapping");
    raw[8]=0x21;raw[9]=0x22;raw[10]=3;raw[5]=255;raw[1]=0;raw[4]=255;
    check(remote::decodeDualSenseUsb(raw,p),"USB report accepted");
    check(p.pressed(core::Button::South)&&p.pressed(core::Button::Up)&&p.pressed(core::Button::Right)&&p.pressed(core::Button::RightBumper)&&p.pressed(core::Button::Start)&&p.pressed(core::Button::Home)&&p.pressed(core::Button::Touch),"Buttons and diagonal map");
    check(p.sticks[0]==-1&&p.sticks[3]==1&&p.triggers[0]==1,"Axes and trigger ranges");
    raw[0]=0x31;check(!remote::decodeDualSenseUsb(raw,p),"Bluetooth cannot use USB decoder");raw[0]=1;raw[8]=15;check(!remote::decodeDualSenseUsb(raw,p),"Invalid hat rejected");check(!remote::decodeDualSenseUsb(std::span(raw).first(63),p),"Truncated report rejected");
    p={};p.connected=true;p.sequence=1;
    std::uint64_t now=1'000'000'000;
    auto tick=[&](remote::Receiver& r,unsigned ms=1){now+=ms*1'000'000ULL;return r.tick(p,now,now);};
    remote::Receiver r,other;r.reset(remote::Profile::Swing);other.reset(remote::Profile::Swing);
    p.buttons=1;check(tick(r).neutral(),"Held reconnect starts neutral");check(!r.submit(swing(1)),"Cannot arm before physical neutral");p.buttons=0;tick(r);tick(other);
    check(r.submit(swing(1)),"Swing neutral handshake accepted");tick(r);
    check(r.submit(swing(2,3,1,10)),"Swing intent accepted");check(tick(r).neutral(),"Scheduled swing waits");
    check(tick(r,9).neutral(),"Not before scheduled time");check(tick(r).pressed(core::Button::South),"Swing begins when due");
    check(tick(other).neutral(),"Receivers do not share state");
    r.cancel();check(tick(r).neutral(),"Explicit cancellation ends active swing");
    check(r.submit(swing(3)),"Rearm after cancel");tick(r);r.submit(swing(4,3,2));tick(r);
    check(r.tick(p,now+80'000'000,now).neutral(),"Stale physical input cannot hold an output");now+=80'000'000;tick(r);
    r.reset(remote::Profile::Green);tick(r);r.submit(green(1));tick(r);
    p.buttons=1u<<unsigned(core::Button::West);r.submit(green(2,1,1));tick(r);r.submit(green(3,3,1));
    check(!tick(r).pressed(core::Button::West),"Green releases physical Square");r.cancel();
    check(!tick(r).pressed(core::Button::West),"Cancel cannot re-press completed release");p.buttons=0;tick(r);p.buttons=1u<<unsigned(core::Button::West);check(tick(r).pressed(core::Button::West),"New physical hold passes through");
    p.buttons=0;r.reset(remote::Profile::Aim);tick(r);r.submit(aim(1));tick(r);p.triggers[0]=1;r.submit(aim(2,1));
    check(tick(r).sticks[2]==0.5f,"Aim correction applied to right stick");
    p.sticks[2]=-0.5f;check(tick(r).sticks[2]==-0.5f,"Physical opposing stick wins");p.sticks[2]=0;p.triggers[0]=0;
    check(tick(r).sticks[2]==0,"Activation release cancels correction");
    p.triggers[0]=1;r.submit(aim(3,1));tick(r);check(tick(r,26).neutral(),"Long scheduler pause returns neutral instead of late work");
    p.triggers[0]=0;tick(r);p.buttons=1;check(tick(r).buttons==1,"Manual control resumes after neutral");
    std::cout<<"Remote receiver and wired DualSense checks passed\n";
}
