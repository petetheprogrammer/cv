#include "remote/script_output.h"
#include "output/bridge.h"
#include "titan/swing_feedback.h"
#include <array>
#include <cstdlib>
#include <iostream>
using namespace apollo;
void check(bool v,const char* label){if(!v){std::cerr<<label<<'\n';std::exit(1);}}
template<std::size_t N>void put(std::array<std::uint8_t,N>& b,unsigned off,unsigned value,unsigned n){for(unsigned i=0;i<n;++i){b[off+n-1-i]=value;value>>=8;}}
template<std::size_t N>void sum(std::array<std::uint8_t,N>& b){unsigned n{};for(unsigned i=0;i<N-2;++i)n+=b[i];put(b,N-2,n,2);}
auto swing(unsigned seq,unsigned flags=0,unsigned action=0,unsigned delay=0){
    std::array<std::uint8_t,36> b{};put(b,0,0x41505357,4);b[4]=3;b[5]=flags;put(b,6,36,2);put(b,8,42,4);put(b,12,seq,4);
    put(b,16,action,2);put(b,18,flags==3?100:0,2);put(b,20,75,2);put(b,22,1,4);b[26]=1;put(b,28,delay,2);sum(b);return b;
}
auto aim(unsigned seq,unsigned flags=0){
    std::array<std::uint8_t,32> b{};put(b,0,0x41504149,4);b[4]=1;b[5]=flags;put(b,6,32,2);put(b,8,51,4);put(b,12,seq,4);if(flags)put(b,16,5000,2);b[20]=16;put(b,22,50,2);put(b,24,1,4);sum(b);return b;
}
void fullSwingSurvivesMeasurementLoss(){
    remote::ScriptOutput output;output.setProfile(remote::Profile::Swing);
    titan::SwingFeedbackRouter router;
    core::ControllerState physical;physical.connected=true;
    std::uint64_t now=2'000'000'000;
    auto sample=[&]{now+=1'000'000;++physical.sequence;output.physical(physical,now,now);return output.tick(now);};
    sample();
    auto neutral=router.prepare(swing(1),now,now,1);
    check(neutral && output.submit(*neutral,now+20'000'000,now),"Full-swing neutral setup failed");sample();
    auto source=swing(2,3,1);put(source,18,600,2);source[30]=1;source[31]=150;source[32]=100;source[33]=75;sum(source);
    auto command=router.prepare(source,now,now,1);
    check(command && output.submit(*command,now+70'000'000,now),"600 ms swing rejected");
    const auto first=sample();check(first.pressed(core::Button::South) && first.sticks[0]==0.5f,"Full swing and PCI did not begin");
    for(int elapsed=1;elapsed<=600;++elapsed){
        if(elapsed==20){
            check(!router.prepare(swing(3,1),now-80'000'000,now,1) && router.retryable(),"Stale frame was not classified as retryable");
            output.suspendSwing(); // Same recovery path as the integrated app.
            const auto pause=router.suspend();
            check(pause && output.submit(*pause,now+10'000'000,now),"Recovery neutral rejected");
        }
        if(elapsed==40)check(output.submit(swing(4,1),now+500'000,now),"Expiring heartbeat was not queued");
        if(elapsed>=100 && elapsed%100==0)output.suspendSwing();
        const auto state=sample();
        check(state.pressed(core::Button::South)==(elapsed<600),"Measurement loss shortened or extended the 600 ms swing");
        if(elapsed>=20)check(state.sticks[0]==0,"Measurement loss kept stale PCI output");
    }
    for(int i=0;i<30;++i)check(sample().neutral(),"Completed swing replayed after recovery");
}
void pendingSwingAndHardStops(){
    for(int reason=0;reason<6;++reason){
        remote::ScriptOutput output;output.setProfile(remote::Profile::Swing);
        core::ControllerState physical;physical.connected=true;
        std::uint64_t now=3'000'000'000;
        auto sample=[&]{now+=1'000'000;++physical.sequence;output.physical(physical,now,now);return output.tick(now);};
        sample();output.submit(swing(1),now+20'000'000,now);sample();
        auto command=swing(2,3,1,reason==0?20:0);put(command,18,600,2);sum(command);
        check(output.submit(command,now+70'000'000,now),"Stop test swing rejected");
        check(sample().pressed(core::Button::South)==(reason!=0),"Stop test initial state incorrect");
        if(reason==0)output.suspendSwing(); // Never execute a waiting action after measurement loss.
        if(reason==1){output.suspendSwing();output.cancel();} // Stop/revocation after suspension.
        if(reason==2)physical.buttons=1u<<unsigned(core::Button::East);
        if(reason==3)output.disconnected();
        if(reason==4)output.setProfile(remote::Profile::Aim);
        if(reason==5){auto stop=swing(3,8);check(output.submit(stop,now+500'000,now),"Hard stop queue rejected");}
        for(int i=0;i<50;++i)check(!sample().pressed(core::Button::South),"Stop or lost pending action allowed a scripted swing");
    }
}
int main(){
    for(const auto& extension:{".py",".pyd",".PYD"}) {
        const auto script=[&](const char* stem){return QString("C:/customer/scripts/")+stem+extension;};
        check(output::remoteScriptProfile(script("mlb_auto_swing"))==remote::Profile::Swing,"Auto Swing source/compiled receiver selection failed");
        check(output::remoteScriptProfile(script("aim_engine"))==remote::Profile::Aim,"Aim source/compiled receiver selection failed");
        check(output::remoteScriptProfile(script("green_meter"))==remote::Profile::Green,"Green source/compiled receiver selection failed");
        check(output::remoteScriptProfile(script("unknown"))==remote::Profile::None,"Unknown script selected a receiver");
    }
    for(const auto* unsupported:{"mlb_auto_swing.dll","aim_engine.py.txt","green_meter.pyd.bak",""})
        check(output::remoteScriptProfile(unsupported)==remote::Profile::None,"Unsupported file selected a receiver");
    fullSwingSurvivesMeasurementLoss();pendingSwingAndHardStops();
    remote::ScriptOutput output;output.setProfile(remote::Profile::Swing);
    core::ControllerState physical;physical.connected=true;std::uint64_t now=1'000'000'000;
    auto sample=[&](unsigned ms=1){now+=ms*1'000'000ULL;++physical.sequence;output.physical(physical,now,now);return output.tick(now);};
    sample();check(output.submit(swing(1),now+20'000'000,now),"Neutral receiver setup rejected");sample();
    check(output.submit(swing(2,3,1,10),now+70'000'000,now),"Licensed decision queue rejected");sample();sample(10);
    check(sample().pressed(core::Button::South),"Scheduled swing did not execute");
    output.cancel();check(sample().neutral(),"Authorization cancellation left active swing running");
    output.submit(swing(3),now+20'000'000,now);sample();
    output.submit(swing(4,3,2,10),now+70'000'000,now);output.cancel();
    check(sample(10).neutral() && sample().neutral(),"Canceled queued decision later executed");
    check(!output.submit(aim(1),now+20'000'000,now),"Wrong receiver profile accepted");
    auto corrupt=swing(5,3,3);corrupt[18]^=1;
    check(!output.submit(corrupt,now+20'000'000,now),"Corrupt decision accepted");
    output.submit(swing(5),now+20'000'000,now);sample();
    output.submit(swing(6,3,3),now+1'000'000,now);check(sample(2).neutral(),"Expired queued decision executed");
    output.disconnected();check(!output.submit(swing(7),now+20'000'000,now),"Disconnected receiver accepted a decision");
    physical.buttons=1;check(sample().neutral(),"Held reconnect bypassed neutral requirement");physical.buttons=0;sample();
    output.setProfile(remote::Profile::Aim);sample();output.submit(aim(1),now+20'000'000,now);sample();
    physical.triggers[0]=1;sample();const auto old=output.hold(16,now);
    check(old.held && output.submit(aim(2,1),now+50'000'000,now,{},old),"Fresh aim hold was rejected");
    physical.triggers[0]=0;sample();physical.triggers[0]=1;
    check(sample().sticks[2]==0,"Old physical hold applied to a new press");
    const auto current=output.hold(16,now);
    check(current.generation!=old.generation,"Physical hold generation did not advance");
    check(!output.submit(aim(3,1),now+50'000'000,now,{},old),"Stale aim generation accepted");
    check(output.submit(aim(3,1),now+50'000'000,now,{},current),"Current aim generation rejected");sample();
    check(sample().sticks[2]==0.5f,"Current aim correction missing");
    output.cancel();check(sample().sticks[2]==0,"Revocation left active aim correction running");
    const auto received=now;const auto sequence=physical.sequence;
    output.physical(physical,received-1,now+1);check(output.input(now+1).sequence==sequence,"Repeated USB poll fabricated an edge or invalidated input");
    now+=80'000'000;output.physical(physical,received,now);
    check(!output.input(now).connected && output.tick(now).neutral(),"Stale physical report continued output");
    std::cout<<"Remote script cancellation, deadlines, profile isolation and physical-edge checks passed\n";
}
