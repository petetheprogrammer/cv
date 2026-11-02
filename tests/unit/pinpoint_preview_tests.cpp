#include "../../tools/pinpoint_lab/replay.h"
#include "../../tools/pinpoint_lab/assisted.h"
#include <QCoreApplication>
#include <iostream>
#include <cstdlib>
#include <array>
namespace receiver_fixture {
using uint8=std::uint8_t;using uint16=std::uint16_t;using uint32=std::uint32_t;using int16=std::int16_t;
constexpr bool TRUE=true,FALSE=false;std::array<uint8,255> bytes{};bool ready{};
bool gcv_ready(){const auto value=ready;ready=false;return value;}
uint8 gcv_read(uint8 offset){return bytes.at(offset);}
template<class T>void gcv_read(uint8 offset,T* value){*value=0;for(std::size_t i=0;i<sizeof(T);++i)*value=static_cast<T>((*value<<8)|bytes.at(offset+i));}
#include "../../gpc/include/apollo_assisted_pitch_receiver.gph"
bool receive(const QByteArray& p,uint32 elapsed=0,bool cancel=false){bytes.fill(0);std::copy(p.begin(),p.end(),bytes.begin());ready=true;return appt_tick(cancel,0,0,elapsed);}
}
using apollo::practice::PreviewPitch;
int checks{};void check(bool pass,const char* why){++checks;if(!pass){std::cerr<<why<<'\n';std::exit(1);}}
QJsonObject profile(){QJsonArray points;for(int i=0;i<=100;++i)points.append(QJsonArray{i*20, i<50?i/50.:1.,0.});return {{"schema",1},{"loops",2},{"source","observed-preview"},{"points",points}};}
struct Fixture {
    PreviewPitch pitch;quint64 now=1'000'000'000,seq{};
    Fixture(){QString e;check(pitch.configure(profile(),e),"valid observed profile");}
    auto tick(bool trigger=false,bool valid=true,bool manual=false,int delta=10){now+=delta*1'000'000;pitch.observe(now,++seq,now,valid,true);return pitch.step(now,true,true,trigger,manual);}
    void warm(){for(int i=0;i<4;++i)tick();}
};
struct AssistFixture {
    PreviewPitch engine;apollo::practice::AssistedPitch assist{engine};quint64 now=20'000'000'000,sequence{};
    bool freshProfile=false,guide=true,connected=true,cancel=false;double lx=.8,ly=-.4,rx=0;
    AssistFixture(){assist.enable(true);}
    auto tick(bool r1=false,int delta=10){
        now+=delta*1'000'000;engine.observe(now,++sequence,now,true,true);
        return assist.tick({now,connected?now:0,now,guide?now:0,connected,r1,cancel,freshProfile,lx,ly,rx,0,guide});
    }
    void warm(){for(int i=0;i<15;++i)tick();}
    void read(){QString e;check(engine.configure(profile(),e),"assisted fresh profile configured");freshProfile=true;}
};
int main(int argc,char** argv){QCoreApplication app(argc,argv);QString error;PreviewPitch pitch;
    check(!pitch.configure({},error),"empty profile refused");
    for(const auto field:{"schema","loops","source"}){auto p=profile();p[field]="bad";check(!pitch.configure(p,error),"provenance fields validated");}
    for(int mode=0;mode<6;++mode){auto p=profile();auto a=p["points"].toArray();if(mode==0)a[5]=QJsonArray{0,0,0};if(mode==1)a[5]=QJsonArray{100,2,0};if(mode==2)a[5]=QJsonArray{100,0};if(mode==3)a[0]=QJsonArray{1,0,0};if(mode==4)a[100]=QJsonArray{6000,1,0};if(mode==5)a[100]=QJsonArray{2000,0,0};p["points"]=a;check(!pitch.configure(p,error),"invalid path rejected");}

    QJsonArray singlePoints;
    for(int i=0;i<=60;++i)singlePoints.append(QJsonArray{i*20,0.,i<10?i/10.:i<25?1.-2.*(i-10)/15.:-1.});
    for(int offset:{5,10,20,120})singlePoints.append(QJsonArray{1200+offset,0.,-1.+2.*std::min(1.,offset/20.)});
    QJsonObject single{{"schema",1},{"loops",1},{"source","observed-preview"},{"preparation","single-pass-route"},
        {"holdStartMs",500},{"releaseStartMs",1200},{"observedTarget",QJsonArray{0.,1.}},{"flickDurationMs",20},{"points",singlePoints}};
    check(pitch.configure(single,error),"one observed timed route plus independent flick accepted");
    auto shifted=single;QJsonArray shiftedPoints;
    for(const auto& row:singlePoints){auto a=row.toArray();if(a[0].toInt()<=1200)shiftedPoints.append(a);}
    for(int at=1220;at<=1320;at+=20)shiftedPoints.append(QJsonArray{at,0.,-.82});
    for(int offset:{5,10,20,120})shiftedPoints.append(QJsonArray{1320+offset,0.,-.82+1.82*std::min(1.,offset/20.)});
    shifted["points"]=shiftedPoints;shifted["releaseStartMs"]=1320;shifted["releaseOffsetMs"]=-50;shifted["drawingScale"]=1.2;
    check(pitch.configure(shifted,error),"release correction preserves slight marker drift at end of observed hold");
    for(const auto field:{"preparation","holdStartMs","releaseStartMs","flickDurationMs"}){
        auto broken=single;broken.remove(field);check(!pitch.configure(broken,error),"single pass requires complete provenance and release timing");
    }
    auto distorted=single;auto distortedPoints=singlePoints;distortedPoints[62]=QJsonArray{1210,.7,.3};distorted["points"]=distortedPoints;
    check(!pitch.configure(distorted,error),"generated flick must remain bounded and straight");
    single["observedTarget"]=QJsonArray{.6,.8};
    check(pitch.configure(single,error),"live cyan may rebind without rewriting recorded route");
    quint64 oneNow=40'000'000'000,oneFrame=0;
    pitch.preparedAim();pitch.observeTarget(QJsonArray{.6,.8});
    pitch.observe(oneNow,++oneFrame,oneNow,true,true);pitch.step(oneNow,true,true,true,false,false);
    for(int i=1;i<=130;++i){oneNow+=10'000'000;pitch.observe(oneNow,++oneFrame,oneNow,true,false);auto out=pitch.step(oneNow,true,true,false,false,false);
        if(i==20)check(std::abs(out.x)<.001&&std::abs(out.y-1)<.001,"cyan retargeting preserves initial drawing");
        if(i==126)check(std::abs(out.x-.6)<.001&&std::abs(out.y-.8)<.001,"one-pass final flick reaches confirmed independent cyan target");}

    Fixture held;for(int i=0;i<10;++i)check(!held.tick(true).active,"held trigger at startup cannot start");held.tick();check(held.tick(true).active,"fresh intent after neutral starts");
    Fixture f;f.warm();check(f.tick(true).active,"intent starts pitch");bool xMotion=false;for(int i=0;i<205;++i){auto out=f.tick(true);if(out.active&&out.x>.3){xMotion=true;check(quint8(out.packet[22])>130,"horizontal motion is encoded");}}
    check(xMotion&&!f.pitch.active(),"full observed path completes");for(int i=0;i<5;++i)check(!f.tick(true).active,"held trigger cannot repeat");f.tick();check(f.tick(true).active,"fresh trigger can repeat");
    check(!f.tick(true,true,true).active,"manual input cancels");check(!f.tick(true).active,"held trigger after cancellation cannot resume");
    Fixture missing;missing.warm();missing.tick(true);check(!missing.tick(true,false).active,"missing guide cancels");
    Fixture stale;stale.warm();stale.tick(true);stale.now+=100'000'000;check(!stale.pitch.step(stale.now,true,true,true,false).active,"stale frames cancel");
    Fixture delayed;delayed.warm();delayed.tick(true);check(!delayed.tick(true,true,false,80).active,"timing stall cancels even with fresh image");
    delayed.now+=5'000'000'000;delayed.warm();check(delayed.tick(true).active,"deliberate restart after a pause establishes fresh timing");
    Fixture offline;offline.warm();offline.tick(true);check(!offline.pitch.step(offline.now+1,false,true,true,false).active,"disconnect cancels");
    Fixture geometry;geometry.warm();geometry.pitch.observe(geometry.now+1,++geometry.seq,geometry.now+1,true,false);check(!geometry.pitch.step(geometry.now+2,true,true,true,false).active,"trigger only starts from the preview reset");
    Fixture duplicate;duplicate.warm();duplicate.tick(true);for(int i=0;i<12;++i){duplicate.now+=10'000'000;duplicate.pitch.observe(duplicate.now,duplicate.seq,duplicate.now,true,true);duplicate.pitch.step(duplicate.now,true,true,true,false);}check(!duplicate.pitch.active(),"duplicate sequence cannot keep motion alive");
    PreviewPitch menu;
    check(!receiver_fixture::receive(menu.menuPacket(false).packet),"menu selection requires neutral handshake");
    check(receiver_fixture::receive(menu.menuPacket(true).packet)&&receiver_fixture::appt_mode==2,"explicit menu request sets only the private button mode");
    for(int i=0;i<4;++i)check(receiver_fixture::receive(menu.menuPacket(true).packet,30),"bounded selection pulse remains active");
    check(!receiver_fixture::receive(menu.menuPacket(true).packet,30),"receiver independently ends a menu press at 150ms");
    check(!receiver_fixture::receive(menu.menuPacket(true).packet),"expired selection cannot replay");
    receiver_fixture::receive(menu.menuPacket(false).packet);
    check(receiver_fixture::receive(menu.menuPacket(true).packet),"new explicit action after neutral allowed");
    check(!receiver_fixture::receive(menu.menuPacket(true).packet,0,true),"Circle cancels selection");
    for(int button=1;button<=5;++button){
        receiver_fixture::receive(menu.menuPacket(false,button).packet);
        check(receiver_fixture::receive(menu.menuPacket(true,button).packet)&&receiver_fixture::appt_button==button,"five explicit pitch selection buttons supported");
    }
    receiver_fixture::receive(menu.menuPacket(false).packet);
    check(receiver_fixture::receive(menu.aimPacket(true,.5,-.4).packet)&&receiver_fixture::appt_mode==4&&receiver_fixture::appt_lx==50&&receiver_fixture::appt_ly==-40&&receiver_fixture::appt_rx_x==0,"bounded left-stick aim has a separate mode");
    for(int i=0;i<599;++i)check(receiver_fixture::receive(menu.aimPacket(true,.5,-.4).packet,50),"aim hold alive only with refreshed packets");
    check(!receiver_fixture::receive(menu.aimPacket(true,.5,-.4).packet,50),"receiver cuts aim after 30 seconds");
    check(menu.aimPacket(true,.7,0).packet[5]==8,"out of range aim refused");
    auto corrected=profile();QJsonArray correctionPoints;
    for(int i=0;i<=100;++i){double x=i<25?i/25.:i<80?1.:i<85?(85-i)/5.:0.;double y=i<80?0.:i<85?(i-80)/5.:1.;correctionPoints.append(QJsonArray{i*20,x,y});}
    corrected["points"]=correctionPoints;corrected["releaseOffsetMs"]=-50;
    check(pitch.configure(corrected,error),"bounded release correction with observed hold accepted");
    quint64 at=2'000'000'000,frame=0;for(int i=0;i<4;++i){at+=10'000'000;pitch.observe(at,++frame,at,true,true);pitch.step(at,true,true,false,false);}
    at+=10'000'000;pitch.observe(at,++frame,at,true,true);pitch.step(at,true,true,true,false);const auto begin=at;
    bool shortened=false;for(int i=0;i<200;++i){at+=10'000'000;pitch.observe(at,++frame,at,true,true);auto out=pitch.step(at,true,true,true,false);if(at-begin==400'000'000)check(std::abs(out.x-.8)<.01&&out.y==0,"release correction preserves drawing phase");if(at-begin==1'950'000'000)shortened=!out.active;}
    check(shortened,"50ms advance shortens hold only");corrected["releaseOffsetMs"]=-201;check(!pitch.configure(corrected,error),"unbounded correction rejected");
    corrected["releaseOffsetMs"]=0;corrected["releaseStartMs"]=1580;corrected["observedTarget"]=QJsonArray{.6,.8};
    check(pitch.configure(corrected,error),"off-centre target profile accepted");
    at=5'000'000'000;frame=0;
    for(int i=0;i<4;++i){at+=10'000'000;pitch.observe(at,++frame,at,true,true);pitch.observeTarget(QJsonArray{.6,.8});pitch.step(at,true,true,false,false);}
    at+=10'000'000;pitch.observe(at,++frame,at,true,true);pitch.observeTarget(QJsonArray{.6,.8});pitch.step(at,true,true,true,false);
    for(int i=1;i<=180;++i){at+=10'000'000;pitch.observe(at,++frame,at,true,true);pitch.observeTarget(QJsonArray{.6,.8});auto out=pitch.step(at,true,true,true,false);
        if(i==40)check(std::abs(out.x-.8)<.01&&out.y==0,"off-centre target does not alter drawing");
        if(i==180)check(std::abs(out.x-.6)<.01&&std::abs(out.y-.8)<.01,"final release points at the live cyan ring");}
    pitch.observeTarget(QJsonArray{-.6,.8});
    check(!pitch.step(at+1,true,true,true,false).active,"location change cancels active pitch");
    check(pitch.configure(corrected,error),"reconfigure for missing target");
    pitch.observe(at+2,++frame,at+2,true,true);pitch.observeTarget({});
    check(pitch.step(at+3,true,true,false,false).packet[5]==8,"missing target refuses output");
    Fixture combined;
    receiver_fixture::receive(combined.pitch.aimPacket(false,0,0).packet);
    check(receiver_fixture::receive(combined.pitch.aimPacket(true,.4,.3).packet),"aim hold starts with neutral handshake");
    combined.pitch.preparedAim();auto combo=combined.tick(true);
    check(combo.active&&quint8(combo.packet[5])==5,"aim carries through into the pitch without releasing left stick");
    check(receiver_fixture::receive(combo.packet)&&receiver_fixture::appt_lx==40&&receiver_fixture::appt_ly==30,"receiver accepts combined held aim and gesture");
    check(!receiver_fixture::receive(combined.pitch.stop("test").packet),"explicit stop clears both sticks");
    corrected["holdStartMs"]=500;corrected["drawingScale"]=1.2;
    check(pitch.configure(corrected,error),"slower drawing accepted without shifting release time");
    at=9'000'000'000;frame=0;
    for(int i=0;i<4;++i){at+=10'000'000;pitch.observe(at,++frame,at,true,true);pitch.observeTarget(QJsonArray{.6,.8});pitch.step(at,true,true,false,false);}
    at+=10'000'000;pitch.observe(at,++frame,at,true,true);pitch.step(at,true,true,true,false);
    for(int i=1;i<=200;++i){at+=10'000'000;pitch.observe(at,++frame,at,true,true);auto out=pitch.step(at,true,true,true,false);
        if(i==48)check(std::abs(out.x-.8)<.01,"drawing reaches the same position 20 percent later");
        if(i==190)check(out.active,"drawing speed change keeps original release duration");
        if(i==200)check(!out.active,"pitch completes at original deadline");}
    corrected["drawingScale"]=2;check(!pitch.configure(corrected,error),"unbounded drawing adjustment rejected");
    PreviewPitch armed;
    receiver_fixture::receive(armed.assistReady(true).packet);
    check(!receiver_fixture::appt_suppress_r1(),"R1 passes through outside assisted-ready context");
    receiver_fixture::receive(armed.assistReady(false).packet);
    check(receiver_fixture::appt_suppress_r1(),"R1 is consumed only while assisted mode owns the pitch guide");
    receiver_fixture::appt_tick(false,0,0,80);
    check(!receiver_fixture::appt_suppress_r1(),"stale readiness expires independently on Titan");
    receiver_fixture::receive(armed.assistReady(true).packet);
    check(receiver_fixture::receive(armed.beginLockedAim(1,-1).packet)&&receiver_fixture::appt_lx==100&&receiver_fixture::appt_ly==-100,"full-range user aim is locked without clipping");
    check(receiver_fixture::appt_suppress_r1(),"R1 remains consumed while aim is locked");
    receiver_fixture::receive(armed.stop("cancel").packet);
    check(!receiver_fixture::appt_suppress_r1(),"stop releases R1 ownership and both sticks");
    AssistFixture user;
    for(int i=0;i<20;++i)check(!user.tick(true).locked,"held R1 at enabling cannot lock");
    user.tick(false);auto lock=user.tick(true);
    check(lock.locked&&lock.resetReader&&!lock.output.active,"fresh R1 snapshots aim and requests fresh observations");
    check(quint8(lock.output.packet[24])==180&&quint8(lock.output.packet[25])==60,"locked axes match physical input");
    user.lx=.4;user.ly=-.2;check(!user.tick().finished,"returning stick gradually toward centre keeps lock");
    user.lx=user.ly=0;user.read();user.freshProfile=false;
    for(int i=0;i<10;++i)check(!user.tick().output.active,"pre-lock profile cannot start assisted pitch");
    user.freshProfile=true;auto start=user.tick();
    check(start.freezeReader&&start.output.active,"fresh post-lock route starts exactly one gesture automatically");
    check(quint8(start.output.packet[5])==5&&quint8(start.output.packet[24])==180,"locked aim stays applied after thumb release");
    bool completed=false;for(int i=0;i<205;++i){auto out=user.tick();completed=completed||out.completed;}
    check(completed,"assisted cycle completes and unlocks");
    for(int i=0;i<30;++i)check(!user.tick(true).locked,"no repeated pitch while completion guide remains visible");
    user.guide=false;user.tick();user.guide=true;user.tick(true);for(int i=0;i<20;++i)check(!user.tick(true).locked,"R1 used to select next pitch cannot also lock it");
    user.tick(false);check(user.tick(true).locked,"next deliberate R1 starts a new cycle");
    user.tick(false);check(user.tick(true).finished&&!user.assist.running(),"R1 again cancels locked cycle");
    AssistFixture centre;centre.lx=centre.ly=0;centre.warm();centre.tick(true);centre.read();auto centrePitch=centre.tick();
    check(centrePitch.output.active&&quint8(centrePitch.output.packet[5])==5&&quint8(centrePitch.output.packet[24])==100&&quint8(centrePitch.output.packet[25])==100,"centre lock still overrides physical left-stick output during the gesture");
    AssistFixture prepared;prepared.warm();prepared.tick(true);prepared.lx=prepared.ly=0;prepared.read();prepared.now+=10'000'000;
    prepared.engine.observe(prepared.now,++prepared.sequence,prepared.now,true,false);
    auto immediate=prepared.assist.tick({prepared.now,prepared.now,prepared.now,prepared.now,true,false,false,true,0,0,0,0,true});
    check(immediate.output.active,"validated assisted pitch need not wait for the demonstration animation to reset");
    for(int stale=0;stale<2;++stale){AssistFixture f;f.warm();f.tick(true);f.now+=10'000'000;
        auto out=f.assist.tick({f.now,stale==0?f.now-75'000'000:f.now,stale==1?f.now-100'000'000:f.now,f.now,true,false,false,false,0,0,0,0,true});
        check(out.finished&&!f.assist.running(),"stale controller or video cancels aim lock before pitching");}
    for(int mode=0;mode<4;++mode){AssistFixture f;f.warm();f.tick(true);f.tick(false);
        if(mode==0)f.cancel=true;if(mode==1)f.rx=.5;if(mode==2)f.connected=false;if(mode==3)f.lx=std::numeric_limits<double>::quiet_NaN();
        check(f.tick().finished&&!f.assist.running(),"Circle, right-stick, disconnect and invalid inputs cancel");}
    // A physical release can cross centre between reports or rebound. Both
    // learning and replay must keep exactly the aim captured by R1.
    for(bool whilePitching:{false,true}){
        AssistFixture released;released.lx=.02;released.ly=-.4;released.warm();released.tick(true);
        if(whilePitching){released.read();check(released.tick().output.active,"prepared release test starts gesture");}
        for(const auto xy:{std::array{.01,-.2},std::array{0.,.3},std::array{0.,-.12},std::array{0.,0.},std::array{.9,.8}}){
            released.lx=xy[0];released.ly=xy[1];auto out=released.tick();
            check(!out.finished&&released.assist.running(),"left-stick release/rebound cannot cancel locked aim");
            check(quint8(out.output.packet[24])==102&&quint8(out.output.packet[25])==60,"confirmed output aim remains unchanged through rebound and new left-stick movement");
        }
        check(released.tick(true).finished,"fresh R1 still cancels after the stick is released");
    }
    // An old R2 receiver protocol must not accept the new R1 readiness packet.
    PreviewPitch protocol;auto old=protocol.assistReady(true).packet;old[4]=5;
    int sum=0;for(int i=0;i<30;++i)sum+=quint8(old[i]);old[30]=char(sum>>8);old[31]=char(sum);
    check(!receiver_fixture::receive(old)&&!receiver_fixture::appt_armed,"old protocol rejected even with valid checksum");
    AssistFixture stall;stall.warm();stall.tick(true);check(stall.tick(false,80).finished,"output stall cancels even during learning");
    AssistFixture deadline;deadline.warm();deadline.tick(true);deadline.lx=deadline.ly=0;bool expired=false;
    for(int i=0;i<3000;++i)expired=deadline.tick().finished||expired;
    check(expired&&!deadline.assist.running(),"unreadable preview releases aim at the bounded deadline");
    AssistFixture menuReturn;menuReturn.warm();menuReturn.now+=10'000'000;
    auto oldHud=menuReturn.assist.tick({menuReturn.now,menuReturn.now,menuReturn.now,menuReturn.now-20'000'000,true,true,false,false,.8,-.4,0,0,false});
    check(!oldHud.locked&&oldHud.output.packet[5]==8,"current menu frame releases R1 even if prior HUD is recent");
    std::cout<<checks<<" preview replay checks passed; no controller opened.\n";
}
