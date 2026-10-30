#include "../../src/mlb/assisted_session.h"
#include <QCoreApplication>
#include <iostream>
#include <cstdlib>
int checks{};void check(bool v,const char* why){++checks;if(!v){std::cerr<<why<<'\n';std::exit(1);}}
QJsonObject route(){QJsonArray points;for(int i=0;i<=60;++i)points.append(QJsonArray{i*20,0.,i<10?i/10.:i<25?1.-2.*(i-10)/15.:-1.});for(int ms:{5,10,20,120})points.append(QJsonArray{1200+ms,0.,-1.+2.*std::min(1.,ms/20.)});return {{"schema",1},{"loops",1},{"source","observed-preview"},{"preparation","single-pass-route"},{"holdStartMs",500},{"releaseStartMs",1200},{"observedTarget",QJsonArray{0.,1.}},{"flickDurationMs",20},{"points",points}};}
struct Fixture{
    apollo::mlb::AssistedSession session;quint64 now=20'000'000'000,seq{};QString epoch;bool lock=false;double lx=.8,ly=-.4;QJsonObject profile=route();
    Fixture(){QString e;check(session.configure({{"drawingScale",1.2},{"releaseOffsetMs",-50}},e),"tested tuning accepted");}
    QJsonObject observation(){return {{"schema",1},{"capturedNs",qint64(now)},{"sequence",qint64(++seq)},{"valid",true},{"guideVisible",true},{"lockReady",lock},{"epoch",epoch},{"profile",profile},{"point",QJsonArray{0.,0.}},{"target",QJsonArray{0.,1.}}};}
    auto tick(bool r1=false,bool cancel=false){now+=10'000'000;check(session.observe(observation(),now).isEmpty(),"fresh observation");return session.step({now,now,0,0,true,r1,cancel,false,lx,ly,0,0,false});}
    void warm(){for(int i=0;i<15;++i)tick();}
};
int main(int argc,char** argv){QCoreApplication app(argc,argv);
    Fixture f;f.warm();auto locked=f.tick(true);check(locked.step.locked&&locked.readerCommand=="lock:1\n","R1 starts unique fresh lock epoch");
    f.lx=f.ly=0;f.lock=true;auto old=f.tick();check(!old.step.output.active&&old.step.output.packet[5]==4,"old epoch cannot start motion even with lockReady");
    f.epoch="1";auto active=f.tick();check(active.step.output.active&&active.readerCommand=="replay\n","new epoch with validated route starts observed motion");
    check(quint8(active.step.output.packet[24])==180&&quint8(active.step.output.packet[25])==60,"release of left stick retains confirmed aim");
    f.profile={};active=f.tick();check(active.step.output.active,"missing profile during frozen replay cannot rewrite trajectory");
    auto cancelled=f.tick(false,true);check(cancelled.step.finished&&!cancelled.step.completed&&cancelled.readerCommand=="reset\n","Circle cancels and resets reader");
    Fixture held;for(int i=0;i<20;++i)check(!held.tick(true).step.locked,"held startup R1 cannot trigger");
    Fixture invalid;auto bad=invalid.observation();bad["capturedNs"]=qint64(invalid.now-100'000'000);check(!invalid.session.observe(bad,invalid.now).isEmpty(),"stale capture closes session");check(invalid.session.step({}).step.output.packet.isEmpty(),"stale observation cannot leave output alive");
    Fixture malformed;bad=malformed.observation();bad["valid"]="true";check(!malformed.session.observe(bad,malformed.now).isEmpty(),"invalid reader schema denied");
    Fixture replay;auto frame=replay.observation();check(replay.session.observe(frame,replay.now).isEmpty(),"initial sequence");check(!replay.session.observe(frame,replay.now).isEmpty(),"duplicate sequence denied");
    Fixture stopped;stopped.warm();stopped.tick(true);stopped.session.stop();check(stopped.session.step({}).step.output.packet.isEmpty(),"explicit stop cannot produce output");
    QString e;check(!stopped.session.configure({{"drawingScale",2.0},{"releaseOffsetMs",-50}},e),"unbounded tuning denied");
    std::cout<<"Assisted session: "<<checks<<" checks passed.\n";
}
