#include "licensing/activity_journal.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <array>
#include <cstdlib>
#include <iostream>
using namespace apollo::licensing;
void check(bool ok,const char* why){if(!ok){std::cerr<<why<<'\n';std::exit(1);}}
std::array<std::uint8_t,36> packet(unsigned session,unsigned action,unsigned flags=3){
    std::array<std::uint8_t,36> p{};p[0]='A';p[1]='P';p[2]='S';p[3]='W';p[4]=3;p[5]=flags;
    for(int i=11;i>=8;--i){p[i]=session;session>>=8;}p[16]=action>>8;p[17]=action;return p;
}
int main(int argc,char** argv){
    QCoreApplication app(argc,argv);QTemporaryDir dir;const auto device=QUuid::createUuid().toString();
    SwingTriggerCounter counter;
    check(!counter.observe(packet(1,0,0)),"neutral cannot count");
    check(counter.observe(packet(1,1)),"first action counts");
    check(!counter.observe(packet(1,1)),"repeated frames do not count");
    check(!counter.observe(packet(1,0,8)) && !counter.observe(packet(1,1)),"stop does not reset action deduplication");
    check(counter.observe(packet(1,2)) && !counter.observe(packet(1,1)) && counter.observe(packet(2,1)),"new action or engine session counts; older action cannot count again");
    check(!counter.observe(packet(0,1)) && !counter.observe({}),"invalid packets cannot count");
    ActivityJournal::Entry sent;
    {
        ActivityJournal a(dir.path());a.bind(device);a.observe(packet(1,1));a.observe(packet(1,1));a.observe(packet(1,2));
        check(a.persist(),"persist pending counters");sent=*a.pending();check(sent.total==2,"two distinct actions");
        a.observe(packet(1,3));a.persist();a.acknowledge(sent,2);
        check(a.pending()->total==3,"ack of earlier snapshot must retain newer count");
    }
    {
        ActivityJournal a(dir.path());a.bind(device);check(a.pending()->total==3,"restart retains unacknowledged total");
        a.acknowledge(*a.pending(),3);check(!a.pending(),"successful retry clears delivered file");
        a.observe(packet(4,1));a.persist();check(a.pending()->id!=sent.id,"new process has independent counter");
        ActivityJournal other(dir.path());other.bind(QUuid::createUuid().toString());check(!other.pending(),"accounts/devices cannot share outbox");
        a.discard();a.bind(device);check(!a.pending(),"withdrawal discards queued data");
        a.observe(packet(5,1));a.persist();auto e=*a.pending();a.acknowledge(e,0);check(a.pending().has_value(),"missing acceptance cannot discard data");
        a.bind({});check(!a.pending(),"signed-out journal cannot report another account");
    }
    std::cout<<"Activity deduplication, persistence, retry and isolation passed.\n";
}
