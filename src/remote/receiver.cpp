#include "receiver.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <type_traits>
#include <utility>

namespace apollo::remote {
bool agePacket(std::span<std::uint8_t> p,std::uint64_t elapsedNs){
    const bool swing=p.size()==36,aim=p.size()==32,green=p.size()==24;
    if(!swing&&!aim&&!green)return false;
    auto get=[&](unsigned off){return (unsigned(p[off])<<8)|p[off+1];};
    auto put=[&](unsigned off,unsigned n){p[off]=static_cast<std::uint8_t>(n>>8);p[off+1]=static_cast<std::uint8_t>(n);};
    unsigned originalSum{};for(unsigned i=0;i<p.size()-2;++i)originalSum+=p[i];
    if(get(static_cast<unsigned>(p.size()-2))!=(originalSum&65535)||get(6)!=p.size()||p[0]!='A'||p[1]!='P'||
       (swing&&(p[2]!='S'||p[3]!='W'||p[4]!=3))||(green&&(p[2]!='M'||p[3]!='G'||p[4]!=1))||
       (aim&&(p[2]!='A'||p[3]!='I'||(p[4]!=1&&p[4]!=2))))return false;
    const unsigned ttlOffset=aim?22:20;
    const auto leaseAge=(elapsedNs+999'999)/1'000'000;
    // Explicit neutral/cancel packets keep their one-ms cancellation lease.
    const bool neutral=p[5]==0||(swing&&p[5]==8);
    if(!neutral){
        if(leaseAge>=get(ttlOffset))return false;
        if(swing&&p[30]&&leaseAge>=p[33])return false;
        put(ttlOffset,get(ttlOffset)-static_cast<unsigned>(leaseAge));
        if(swing&&p[30])p[33]-=static_cast<std::uint8_t>(leaseAge);
        if((swing||green)&&p[5]==3){const unsigned offset=swing?28:18;const auto age=elapsedNs/1'000'000;put(offset,get(offset)>age?get(offset)-static_cast<unsigned>(age):0);}
    }
    unsigned checksum{};for(unsigned i=0;i<p.size()-2;++i)checksum+=p[i];put(static_cast<unsigned>(p.size()-2),checksum);return true;
}
namespace {
using uint8=std::uint8_t; using uint16=std::uint16_t; using uint32=std::uint32_t;
using int16=std::int16_t; using fix32=double;
constexpr bool TRUE=true,FALSE=false;
enum : uint8 {PS4_CROSS,PS4_CIRCLE,PS4_SQUARE,PS4_TRIANGLE,PS4_L1,PS4_R1,
 PS4_SHARE,PS4_OPTIONS,PS4_L3,PS4_R3,PS4_UP,PS4_DOWN,PS4_LEFT,PS4_RIGHT,
 PS4_PS,PS4_TOUCH,PS4_L2,PS4_R2,PS4_RX,PS4_RY};
struct Vm {
    std::array<uint8,36> packet{};
    bool updated{};
    core::ControllerState physical{},output{};
    bool gcv_ready(){return std::exchange(updated,false);}
    uint8 gcv_read(uint8 offset){return packet.at(offset);}
    template<class T> void gcv_read(uint8 offset,T* value){
        std::make_unsigned_t<T> n{};
        for(unsigned i=0;i<sizeof(T);++i)n=static_cast<decltype(n)>((n<<8)|packet.at(offset+i));
        *value=std::bit_cast<T>(n);
    }
    double get_actual(uint8 control)const {
        if(control<16)return physical.buttons&(1u<<control)?100:0;
        if(control<18)return physical.triggers.at(control-16)*100.0;
        return physical.sticks.at(control-16)*100.0;
    }
    void set_val(uint8 control,double value){
        if(control>=18)output.sticks.at(control-16)=static_cast<float>(value/100.0);
    }
    double clamp(double v,double lo,double hi){return std::clamp(v,lo,hi);}
};
struct SwingVm : Vm {
#include "gpc/include/apollo_swing_receiver.gph"
};
struct AimVm : Vm {
// Generated from the same receiver; explicit array extent permits an instance
// member in C++ without changing the GPC compiler's input.
#include "remote_aim_receiver.generated.h"
};
struct GreenVm : Vm {
#include "gpc/include/apollo_meter_receiver.gph"
};
}
struct Receiver::Impl {
    Profile profile{Profile::None};
    SwingVm swing{}; AimVm aim{}; GreenVm green{};
    std::uint64_t tickNs{}, remainderNs{};
    bool neutralRequired{true};
    Vm& vm(){return profile==Profile::Swing?static_cast<Vm&>(swing):profile==Profile::Aim?static_cast<Vm&>(aim):static_cast<Vm&>(green);}
    void cancel(){swing.apsw_cancel();aim.apai_cancel();green.apmg_cancel();swing.updated=aim.updated=green.updated=false;}
};
Receiver::Receiver():impl_(std::make_unique<Impl>()){}
Receiver::~Receiver()=default;
void Receiver::reset(Profile profile){impl_=std::make_unique<Impl>();impl_->profile=profile;}
void Receiver::cancel(){impl_->cancel();}
void Receiver::suspendSwing(){
    if(impl_->profile!=Profile::Swing){cancel();return;}
    impl_->swing.updated=false;impl_->swing.apsw_suspend();
}
bool Receiver::submit(std::span<const std::uint8_t> packet){
    auto& s=*impl_;
    const auto size=s.profile==Profile::Swing?36:s.profile==Profile::Aim?32:s.profile==Profile::Green?24:0;
    if(!size||packet.size()!=static_cast<unsigned>(size)||s.neutralRequired)return false;
    auto& vm=s.vm();vm.packet.fill(0);std::copy(packet.begin(),packet.end(),vm.packet.begin());vm.updated=true;return true;
}
core::ControllerState Receiver::tick(const core::ControllerState& physical,std::uint64_t now,std::uint64_t received){
    auto& s=*impl_;
    const auto gap=s.tickNs&&now>=s.tickNs?now-s.tickNs:0;
    s.tickNs=now;
    if(!physical.connected||!core::validState(physical)||!received||now<received||now-received>=75'000'000||gap>=25'000'000){
        s.cancel();s.neutralRequired=true;s.remainderNs=0;
        auto out=core::neutralState(physical);out.connected=false;return out;
    }
    if(s.neutralRequired){
        bool neutral=!physical.buttons&&physical.triggers[0]<0.05f&&physical.triggers[1]<0.05f;
        for(auto axis:physical.sticks)neutral=neutral&&std::abs(axis)<0.15f;
        if(!neutral)return core::neutralState(physical);
        s.neutralRequired=false;
    }
    const auto total=gap+s.remainderNs;s.remainderNs=total%1'000'000;
    const auto ms=static_cast<uint32>(total/1'000'000);
    auto& vm=s.vm();vm.physical=vm.output=physical;
    if(s.profile==Profile::Swing){
        if(s.swing.apsw_tick(physical.pressed(core::Button::East),ms)){
            const auto bit=s.swing.apsw_button==1?core::Button::South:s.swing.apsw_button==2?core::Button::West:core::Button::East;
            vm.output.buttons|=1u<<static_cast<unsigned>(bit);
        }
        if(s.swing.apsw_pci_override(static_cast<int16>(physical.sticks[0]*100),static_cast<int16>(physical.sticks[1]*100))){
            vm.output.sticks[0]=s.swing.apsw_pci_x/100.0f;vm.output.sticks[1]=s.swing.apsw_pci_y/100.0f;
        }
    }else if(s.profile==Profile::Aim){s.aim.apai_tick(ms);s.aim.apai_apply();}
    else if(s.profile==Profile::Green&&s.green.apmg_tick(physical.pressed(core::Button::West),ms))
        vm.output.buttons&=~(1u<<static_cast<unsigned>(core::Button::West));
    return vm.output;
}
bool decodeDualSenseUsb(std::span<const std::uint8_t> r,core::ControllerState& out){
    if(r.size()!=64||r[0]!=1||(r[8]&15)>8)return false;
    core::ControllerState s; s.connected=true;
    for(unsigned i=0;i<4;++i)s.sticks[i]=(int(r[1+i])-128)/(r[1+i]<128?128.0f:127.0f);
    s.triggers={r[5]/255.0f,r[6]/255.0f};
    auto bit=[&](core::Button b,bool held){if(held)s.buttons|=1u<<static_cast<unsigned>(b);};
    bit(core::Button::West,r[8]&16);bit(core::Button::South,r[8]&32);
    bit(core::Button::East,r[8]&64);bit(core::Button::North,r[8]&128);
    const unsigned d=r[8]&15;
    bit(core::Button::Up,d==0||d==1||d==7);bit(core::Button::Right,d>=1&&d<=3);
    bit(core::Button::Down,d>=3&&d<=5);bit(core::Button::Left,d>=5&&d<=7);
    bit(core::Button::LeftBumper,r[9]&1);bit(core::Button::RightBumper,r[9]&2);
    bit(core::Button::Back,r[9]&16);bit(core::Button::Start,r[9]&32);
    bit(core::Button::LeftStick,r[9]&64);bit(core::Button::RightStick,r[9]&128);
    bit(core::Button::Home,r[10]&1);bit(core::Button::Touch,r[10]&2);
    out=s;return true;
}
}
