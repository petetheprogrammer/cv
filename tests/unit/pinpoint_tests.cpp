#include "mlb/pinpoint.h"
#include "pinpoint_fixture.h"
#include <QCoreApplication>
#include <array>
#include <iostream>
#include <limits>
#include <cstdlib>
using uint8=std::uint8_t;using uint16=std::uint16_t;using uint32=std::uint32_t;using int16=std::int16_t;
constexpr bool TRUE=true,FALSE=false;std::array<uint8,255> feedback{};bool ready=false;
bool gcv_ready(){const bool r=ready;ready=false;return r;}
uint8 gcv_read(uint8 offset){return feedback.at(offset);}
template<class T>void gcv_read(uint8 offset,T* value){*value=0;for(std::size_t i=0;i<sizeof(T);++i)*value=static_cast<T>((*value<<8)|feedback.at(offset+i));}
#include "../../gpc/include/apollo_pinpoint_receiver.gph"
using namespace apollo::mlb;
int checks{};void check(bool result,const char* why){++checks;if(!result){std::cerr<<"FAIL: "<<why<<'\n';std::exit(1);}}
bool receive(const QByteArray& bytes,uint32 elapsed=0,bool cancel=false,int16 x=0){feedback.fill(0);std::copy(bytes.begin(),bytes.end(),feedback.begin());ready=true;return appt_tick(cancel,x,0,elapsed);}
void put(QByteArray& bytes,int offset,int count,uint32 value){while(count--){bytes[offset+count]=char(value);value>>=8;}}
void seal(QByteArray& p){uint32 sum=0;for(int i=0;i<26;++i)sum+=static_cast<unsigned char>(p[i]);put(p,26,2,sum);}
QByteArray packet(uint32 seq,int flags,uint32 action=0,uint32 session=500){QByteArray p(28,0);put(p,0,4,0x41505054);p[4]=1;p[5]=char(flags);put(p,6,2,28);put(p,8,4,session);put(p,12,4,seq);put(p,16,4,action);put(p,20,2,80);if(flags==1){p[22]=100;p[23]=0;}seal(p);return p;}
struct Fixture {PinpointEngine engine;std::uint64_t now=1'000'000'000,seq=0;Fixture(){QString error;check(engine.configure(pinpointSettings(),error),"valid practice fixture");}PinpointOutput tick(bool trigger=false,bool match=false,int elapsed=16){now+=elapsed*1'000'000ULL;engine.observe(pinpointFrame(match),now,++seq,now);return engine.step({now,true,true,trigger,false,0,0});}};
int main(int argc,char** argv){QCoreApplication app(argc,argv);
    PinpointProfile profile;QString error;auto settings=pinpointSettings();check(PinpointProfile::read(settings,profile,error),"bounded calibrated profile accepted");
    for(const auto field:{"game","pitch","transport"}){auto bad=settings;auto p=bad["pinpoint_profile"].toObject();p[field]="unsupported";bad["pinpoint_profile"]=p;check(!PinpointProfile::read(bad,profile,error),"unsupported game/gesture/transport rejected");}
    for(const auto field:{"gestureMs","releaseMs","timeoutMs","captureWidth"}){auto bad=settings;auto p=bad["pinpoint_profile"].toObject();p[field]=0;bad["pinpoint_profile"]=p;check(!PinpointProfile::read(bad,profile,error),"unbounded timing/dimensions rejected");}
    auto blank=settings["pinpoint_profile"].toObject();blank["cueRgb"]=QString::fromLatin1(QByteArray(3072,'a').toBase64());check(!PinpointProfile::read({{"pinpoint_profile",blank}},profile,error),"flat cue cannot arm");
    check(PinpointEngine::cueDifference(pinpointCue(),pinpointCue())==0,"exact visual cue matches");
    Fixture f;auto out=f.tick(true);check(!out.active&&!receive(out.packet),"held trigger at arm cannot start gesture; neutral handshake");
    out=f.tick();check(!out.active&&!receive(out.packet),"released trigger establishes readiness");out=f.tick(true);check(out.active&&receive(out.packet)&&appt_y==0,"fresh R3 starts one bounded motion");
    bool up=false,down=false;int downFrames=0;
    for(int i=0;i<65;++i){out=f.tick(true,i>=29);const bool active=receive(out.packet,16);up|=active&&appt_y<0;down|=active&&appt_y==100;if(active&&appt_y==100)++downFrames;check(!active||appt_x==0,"gesture never moves aim stick horizontally");}
    check(up&&down&&downFrames>=5&&downFrames<=7,"gesture goes up then bounded downward release after two fresh matches");check(!out.active,"held R3 cannot repeat pitch after cooldown");
    for(int i=0;i<20;++i)check(!f.tick(true,false).active,"holding R3 never queues another pitch");f.tick(false,false);check(f.tick(true,false).active,"release and fresh press starts next pitch");
    out=f.engine.step({f.now+1,true,true,true,true,0,0});check(!out.active&&out.packet[5]==8&&!receive(out.packet),"manual cancel immediately disarms engine and receiver");
    check(!f.tick(true).active,"held trigger after cancel cannot retrigger");f.tick();check(f.tick(true).active,"new intent after cancel allowed");
    out=f.engine.step({f.now+1,true,true,false,false,.6f,0});check(out.packet[5]==8,"physical right stick cancels");
    Fixture lost;lost.tick();lost.tick(true);out=lost.engine.step({lost.now+150'000'000,true,true,true});check(out.packet[5]==8,"stale video cancels rather than releasing on a timer");
    Fixture delayed;delayed.tick();delayed.tick(true);out=delayed.tick(true,false,100);check(out.packet[5]==8,"scheduler stall cancels even with new video");
    Fixture timeout;timeout.tick();timeout.tick(true);bool cancelled=false;for(int i=0;i<120;++i){out=timeout.tick(true);check(out.y<=0,"no cue cannot cause downward release");cancelled|=out.packet[5]==8;}check(cancelled,"missing cue has bounded timeout");
    Fixture falseCue;falseCue.tick(false,true);check(!falseCue.tick(true,true).active,"cue already visible cannot start a pitch");
    Fixture dimensions;dimensions.tick();dimensions.engine.observe(QImage(320,320,QImage::Format_RGB888),dimensions.now+1,++dimensions.seq,dimensions.now+1);check(dimensions.engine.step({dimensions.now+2,true,true,true}).packet[5]==8,"changed capture resolution invalidates freshness");
    Fixture duplicate;duplicate.tick();duplicate.tick(true);for(int i=0;i<29;++i)duplicate.tick(true);out=duplicate.tick(true,true);for(int i=0;i<4;++i){duplicate.now+=8'000'000;duplicate.engine.observe(pinpointFrame(true),duplicate.now,duplicate.seq,duplicate.now);out=duplicate.engine.step({duplicate.now,true,true,true});check(out.y==-1,"duplicate preview sequence cannot satisfy second cue frame");}
    check(!receive(packet(1,1,1,700)),"receiver refuses active first packet");check(!receive(packet(2,0,0,700)),"new receiver session requires neutral");check(receive(packet(3,1,1,700)),"receiver accepts new action after neutral");
    check(!appt_tick(false,0,0,80)&&!appt_armed,"80 ms TTL cancels without a host stop packet");receive(packet(4,0,0,700));check(!receive(packet(5,1,1,700)),"expired action cannot replay after neutral");receive(packet(6,0,0,700));check(receive(packet(7,1,2,700)),"new action after neutral accepted");check(!receive(packet(7,1,2,700)),"duplicate sequence cancels");
    receive(packet(8,0,0,700));auto corrupt=packet(9,1,3,700);corrupt[23]=201;seal(corrupt);check(!receive(corrupt),"out of range analog rejected");
    receive(packet(10,0,0,700));corrupt=packet(11,1,4,700);corrupt[26]^=1;check(!receive(corrupt),"checksum corruption cancels");
    receive(packet(12,0,0,700));check(receive(packet(13,1,5,700)),"receiver rearmed for local manual cancel");check(!appt_tick(true,0,0,1),"receiver independently cancels on Circle/B");
    receive(packet(14,0,0,700));receive(packet(15,1,6,700));check(!appt_tick(false,30,0,1),"receiver independently cancels on manual stick");
    receive(packet(16,0,0,700));receive(packet(17,1,7,700));check(!appt_tick(false,0,0,UINT32_MAX),"huge elapsed value cannot overflow watchdog");
    std::cout<<"Pinpoint engine and actual GPC receiver: "<<checks<<" checks passed; no hardware output.\n";
}
