#include <array>
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <iostream>
using uint8=std::uint8_t;using uint16=std::uint16_t;using uint32=std::uint32_t;using int16=std::int16_t;using fix32=double;
constexpr bool TRUE=true,FALSE=false;
enum {PS4_CROSS,PS4_CIRCLE,PS4_SQUARE,PS4_TRIANGLE,PS4_L1,PS4_R1,PS4_SHARE,PS4_OPTIONS,PS4_L3,PS4_R3,PS4_UP,PS4_DOWN,PS4_LEFT,PS4_RIGHT,PS4_PS,PS4_TOUCH,PS4_L2,PS4_R2,PS4_LX,PS4_LY,PS4_RX,PS4_RY};
std::array<double,32> physical{},output{};std::array<uint8,255> bytes{};bool ready{};
double get_actual(uint8 i){return physical.at(i);}void set_val(uint8 i,double v){output.at(i)=v;}
double clamp(double v,double lo,double hi){return std::clamp(v,lo,hi);}
bool gcv_ready(){const bool r=ready;ready=false;return r;}uint8 gcv_read(uint8 i){return bytes.at(i);}
template<class T>void gcv_read(uint8 i,T* value){uint32 v=0;for(size_t n=0;n<sizeof(T);++n)v=(v<<8)|bytes.at(i+n);*value=static_cast<T>(v);}
#include "../../gpc/include/apollo_universal_receiver.gph"
int checks{};void check(bool ok,const char* why){++checks;if(!ok){std::cerr<<why<<'\n';std::exit(1);}}
void put(int i,int n,uint32 v){while(n){bytes[i+--n]=v&255;v>>=8;}}
std::array<uint32,6> sequences{},sessions{0,101,102,103,104,105},actions{};
void packet(int mode,int flags=0,int action=0,int delay=0){
 bytes.fill(0);const uint32 magic[]{0,0x41505357,0x41504149,0x41504d47,0x41504649,0x4150504c};
 const int length[]{0,36,32,24,28,32},version[]{0,3,2,1,1,6};int len=length[mode];
 put(0,4,magic[mode]);bytes[4]=version[mode];bytes[5]=flags;put(6,2,len);put(8,4,sessions[mode]);put(12,4,++sequences[mode]);
 if(mode==1){put(16,2,action);put(18,2,flags==3?200:0);put(20,2,150);put(22,4,1);bytes[26]=1;put(28,2,delay);}
 if(mode==2){put(16,2,flags?3000:0);bytes[20]=16;put(22,2,50);put(24,4,1);}
 if(mode==3){put(16,2,action);put(18,2,delay);put(20,2,150);}
 if(mode==4){put(16,2,action);put(18,2,flags==3?100:0);put(20,2,150);put(22,4,1);}
 if(mode==5){put(16,4,action);put(20,2,80);if(flags==1||flags==5){bytes[22]=140;bytes[23]=60;}if(flags==4||flags==5){bytes[24]=125;bytes[25]=75;}}
 uint16 sum=0;for(int i=0;i<len-2;++i)sum+=bytes[i];put(len-2,2,sum);ready=true;
}
void tick(int elapsed=0){output=physical;apu_tick(elapsed);}
void neutral(int mode){physical.fill(0);packet(mode);tick();check(apu_mode==mode,"fresh neutral selects mode");check(output==physical,"neutral handshake emits no controls");}
void active(int mode){
 const auto action=++actions[mode];
 if(mode==1){packet(mode,3,action);tick();check(output[PS4_CROSS]==100,"swing pulses through universal");}
 if(mode==2){physical[PS4_L2]=100;packet(mode,1);tick();check(output[PS4_RX]==30,"aim corrects only during physical hold");}
 if(mode==3){physical[PS4_SQUARE]=100;packet(mode,1,action);tick();packet(mode,3,action,25);tick();check(apmg_pending,"green release deadline armed");}
 if(mode==4){packet(mode,3,action);tick();check(output[PS4_L2]==100,"fishing pulse dispatched");}
 if(mode==5){packet(mode,5,action);tick();check(output[PS4_RX]==40&&output[PS4_RY]==-40&&output[PS4_LX]==25&&output[PS4_LY]==-25,"pitch and locked aim dispatched together");}
}
bool cancelled(){return !apsw_remaining&&!apsw_pending&&!apsw_pci_lease&&!apai_active&&!apai_recoil_active&&!apmg_pending&&!apfi_remaining&&!appt_active;}
int main(){
 for(int from=1;from<=5;++from)for(int to=1;to<=5;++to)if(from!=to){
   neutral(from);active(from);neutral(to);check(cancelled(),"mode change clears every old pending output");tick(500);check(output==physical&&cancelled(),"old action cannot fire after mode switch");
 }
 // A live action cannot select a mode, even if that session was previously used.
 neutral(1);active(1);physical.fill(0);packet(5,5,++actions[5]);tick();check(!apu_mode&&cancelled()&&output==physical,"nonneutral cross-mode packet cancels without executing");
 neutral(5);active(5);auto replay=bytes;neutral(1);bytes=replay;ready=true;tick();check(!apu_mode&&cancelled()&&output==physical,"old live pitch replay rejected across modes");
 neutral(5);auto staleNeutral=bytes;neutral(1);bytes=staleNeutral;ready=true;tick();check(!apu_mode,"stale neutral cannot change mode");
 // Keep each receiver's replay high-water marks when coming back.
 neutral(1);active(1);const auto retired=actions[1];neutral(4);neutral(1);packet(1,3,retired);tick();check(output==physical,"retired swing ID cannot replay after mode return");
 for(int mode=1;mode<=5;++mode){neutral(mode);active(mode);bytes[0]^=1;ready=true;tick();check(!apu_mode&&cancelled()&&output==physical,"malformed packet fails closed for every mode");}
 for(int mode=1;mode<=5;++mode){neutral(mode);active(mode);tick(1000);check(output==physical&&cancelled(),"lost feedback expires all unfinished actions");}
 // Once released, physically held Square must stay released through every mode
 // and invalid packet until the user lets go, avoiding an accidental second shot.
 neutral(3);active(3);tick(25);check(apmg_latched&&output[PS4_SQUARE]==0,"green deadline releases physical hold");
 for(int mode:{1,2,4,5}){packet(mode);tick();check(output[PS4_SQUARE]==0&&apmg_latched,"mode switch preserves completed release latch");}
 bytes.fill(0);ready=true;tick();check(output[PS4_SQUARE]==0,"corruption cannot repress completed release");physical[PS4_SQUARE]=0;tick();physical[PS4_SQUARE]=100;tick();check(output==physical&&!apmg_latched,"physical release restores ordinary passthrough");
 neutral(5);packet(5,16);tick();physical[PS4_R1]=100;tick(1);check(output[PS4_R1]==0,"R1 suppressed only for ready assisted mode");neutral(1);physical[PS4_R1]=100;tick();check(output[PS4_R1]==100,"R1 returns to manual after pitching mode ends");
 neutral(1);active(1);physical[PS4_CIRCLE]=100;tick();check(cancelled()&&output==physical,"manual Circle stops swing");neutral(5);active(5);physical[PS4_RX]=50;tick();check(cancelled()&&output==physical,"manual right stick stops pitching");
 std::cout<<"Universal receiver: "<<checks<<" checks passed\n";
}
