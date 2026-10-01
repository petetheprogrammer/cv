#include "titan/program_protocol.h"
#include <QCoreApplication>
#include <QByteArray>
#include <QFile>
#include <cstdlib>
#include <iostream>
using namespace apollo::titan;
namespace {
int checks{};
void check(bool okay,const char* text){++checks;if(!okay){std::cerr<<text<<'\n';std::exit(1);}}
auto bytes(const QByteArray& value){return std::span(reinterpret_cast<const std::uint8_t*>(value.constData()),value.size());}
}
int main(int argc,char** argv){
    QCoreApplication app(argc,argv);if(argc!=2)return 2;
    // Payload observed in the user's authorized slot-3 probe capture. Padding
    // outside the declared 39-byte payload is deliberately not copied.
    // The golden probe has 36 metadata bytes followed by MAIN and DONE.
    QFile tiny(QString::fromLocal8Bit(argv[1])+"/native_probe.gbc");
    check(tiny.open(QIODevice::ReadOnly),"load original pass-through probe");const auto probe=tiny.readAll();
    const auto image=inspectProgramImage(bytes(probe));
    check(image.has_value()&&image->metadata.title=="Apollo Native Probe","decode original probe metadata");
    const auto reports=buildProgramReports(3,bytes(probe));
    check(reports.has_value()&&reports->size()==1,"single report probe");
    const auto& r=reports->front();
    check(r[0]==0&&r[1]==0x30&&r[2]==0&&r[3]==39&&r[4]==0&&r[5]==3,"captured kind/length/fragment/slot");
    check(QByteArray(reinterpret_cast<const char*>(r.data()+6),probe.size())==probe,"bytecode is transmitted verbatim");
    for(int n=6+probe.size();n<65;++n)check(r[n]==0,"untransmitted data is zero padded");
    for(int slot:{0,4,9,-1})check(!buildProgramReports(slot,bytes(probe)),"unvalidated slot writes rejected");
    for(const auto& name:{"apollo_auto_swing","apollo_aim_engine","apollo_fishing","apollo_green_meter"}){
        QFile file(QString::fromLocal8Bit(argv[1])+"/"+name+".gbc");check(file.open(QIODevice::ReadOnly),"open receiver golden");
        const auto data=file.readAll();const auto chunks=buildProgramReports(3,bytes(data));
        check(chunks&&chunks->size()==std::size_t((data.size()+60)/60),"correct fragment count");
        QByteArray rebuilt;
        for(std::size_t n=0;n<chunks->size();++n){
            const auto& part=(*chunks)[n];
            check(part[0]==0&&part[1]==0x30&&((unsigned(part[2])<<8)|part[3])==unsigned(data.size()+1)&&part[4]==n,"each report repeats total size and monotonic index");
            rebuilt.append(reinterpret_cast<const char*>(part.data()+5),60);
        }
        check(rebuilt.first(data.size()+1)==QByteArray(1,char(3))+data,"multi-report reconstructs reviewed image");
        for(auto ch:rebuilt.sliced(data.size()+1))check(ch==0,"last report padded with zeros");
    }
    auto damaged=probe;damaged[0]=0;check(!inspectProgramImage(bytes(damaged)),"non-program rejected");
    damaged=probe;damaged[1]=0x7f;check(!inspectProgramImage(bytes(damaged)),"entry outside image rejected");
    damaged=probe;damaged[7]=char(0xff);check(!inspectProgramImage(bytes(damaged)),"invalid metadata text rejected");
    damaged=probe;damaged.resize(8193);check(!buildProgramReports(3,bytes(damaged)),"oversized write rejected");
    for(int n=0;n<36;++n)check(!inspectProgramImage(bytes(probe.first(n))),"truncated metadata rejected");
    std::cout<<checks<<" independent programming protocol checks passed\n";
}
