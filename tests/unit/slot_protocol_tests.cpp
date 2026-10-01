#include "titan/native_bridge.h"
#include "titan/slot_protocol.h"
#include "titan/slot_refresh.h"
#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <cstdlib>
#include <iostream>

using namespace apollo::titan;
namespace {
int checks{};
void check(bool okay, const char* message) { ++checks; if(!okay){std::cerr<<"FAIL: "<<message<<'\n';std::exit(1);} }
std::vector<std::uint8_t> bytes(const QString& hex) {
    const auto value=QByteArray::fromHex(hex.toLatin1());
    return {reinterpret_cast<const std::uint8_t*>(value.constData()),reinterpret_cast<const std::uint8_t*>(value.constData())+value.size()};
}
std::vector<std::vector<std::uint8_t>> fragment(const std::vector<std::uint8_t>& payload) {
    std::vector<std::vector<std::uint8_t>> reports;
    for(std::size_t offset=0;offset<payload.size();offset+=60) {
        std::vector<std::uint8_t> report(64,0xcd); // Deliberately nonzero outside-payload padding.
        report[0]=3;report[1]=payload.size()>>8;report[2]=payload.size();report[3]=offset/60;
        std::copy_n(payload.begin()+offset,std::min<std::size_t>(60,payload.size()-offset),report.begin()+4);
        reports.push_back(report);
    }
    return reports;
}
}
int main(int argc,char** argv) {
    QCoreApplication app(argc,argv);
    check(argc==2,"A hardware-derived directory fixture is supplied");
    QFile file(QString::fromLocal8Bit(argv[1]));check(file.open(QIODevice::ReadOnly),"Directory fixture opens");
    const auto fixture=QJsonDocument::fromJson(file.readAll()).object();
    const auto request=buildSlotDirectoryRequest();
    {
        const SlotMetadata installed{3,true,"Apollo Fishing","Apollo",1,0};
        ActiveScriptMetadata active{3,"Apollo Auto Swing",1,1,"Apollo"};
        check(!matchesInstalledScript(active,installed),"Old running script in the same slot cannot confirm a replacement");
        active={3,"Apollo Fishing",1,0,"Apollo"};
        check(matchesInstalledScript(active,installed),"Matching runtime confirms the newly installed script");
        active.minorVersion=1;check(!matchesInstalledScript(active,installed),"Runtime version must match");
        active.minorVersion=0;active.author="Other";check(!matchesInstalledScript(active,installed),"Runtime author must match");
        active.author="Apollo";active.slot=2;check(!matchesInstalledScript(active,installed),"Runtime slot must match");
        auto empty=installed;empty.hasScript=false;active.slot=3;
        check(!matchesInstalledScript(active,empty),"Empty directory entry cannot confirm activation");
    }
    for(int slot : {1,2,3}) {
        const auto activate=buildSlotActivationRequest(slot);
        check(activate && (*activate)[0]==0 && (*activate)[1]==0xa0 && (*activate)[2]==0 && (*activate)[3]==2 &&
            (*activate)[4]==0 && (*activate)[5]==3 && (*activate)[6]==slot &&
            std::all_of(activate->begin()+7,activate->end(),[](auto byte){return byte==0;}),
            "Activation matches observed Titan reports with zero padding");
    }
    check(!buildSlotActivationRequest(0) && !buildSlotActivationRequest(10) && !buildSlotActivationRequest(-1),"Out-of-range slots cannot construct commands");
    check(request[0]==0 && request[1]==3 && std::all_of(request.begin()+2,request.end(),[](auto b){return b==0;}),
          "Directory query is exactly the observed read-only kind with zero length and padding");
    check(bytes(fixture["requestUsbHex"].toString())==std::vector<std::uint8_t>(request.begin()+1,request.end()),"Request matches captured command");
    std::vector<std::uint8_t> longest;
    for(const auto& value:fixture["cases"].toArray()) {
        const auto entry=value.toObject();const auto payload=bytes(entry["payloadHex"].toString());
        const auto parsed=parseSlotDirectory(payload);check(parsed.has_value(),"Captured complete directory decodes");
        const auto titles=entry["expectedTitles"].toArray();
        for(int i=0;i<9;++i) {
            check((*parsed)[i].number==i+1,"Captured directory contains ordered unique slots");
            check((*parsed)[i].hasScript==(i<titles.size()),"Presence matches recorded script metadata");
            if(i<titles.size()) check(QString::fromStdString((*parsed)[i].title)==titles[i].toString() && (*parsed)[i].majorVersion==1 && (*parsed)[i].minorVersion==0,"Captured title/version matches observation");
        }
        SlotDirectoryDecoder decoder;std::optional<SlotDirectory> decoded;
        std::uint64_t clock=1'000'000'000;
        for(const auto& report:entry["usbReportsHex"].toArray()) decoded=decoder.accept(bytes(report.toString()),clock+=1'000'000);
        check(decoded==parsed,"Captured USB fragments decode the same directory");
        for(std::size_t size=0;size<payload.size();++size)
            check(!parseSlotDirectory(std::span(payload).first(size)),"Truncated metadata never becomes a complete slot list");
        if(payload.size()>longest.size()) longest=payload;
    }
    auto malformed=longest;malformed[0]=2;check(!parseSlotDirectory(malformed),"Duplicate/out-of-order slot number rejected");
    malformed=longest;malformed[1]=2;check(!parseSlotDirectory(malformed),"Unknown presence form rejected");
    malformed=longest;malformed[2]=1;check(!parseSlotDirectory(malformed),"Unverified secondary record form rejected");
    malformed=longest;malformed[7]=0;check(!parseSlotDirectory(malformed),"Empty installed title rejected");
    malformed=longest;malformed[7]=0xff;check(!parseSlotDirectory(malformed),"Malformed UTF-8 rejected");
    malformed=longest;malformed[7]=10;check(!parseSlotDirectory(malformed),"Control characters rejected");
    malformed=longest;malformed.push_back(0);check(!parseSlotDirectory(malformed),"Trailing declared bytes rejected");
    std::vector<std::uint8_t> absent;
    for(int n=1;n<=9;++n) absent.insert(absent.end(),{std::uint8_t(n),0,0});
    const auto empty=parseSlotDirectory(absent);check(empty && std::none_of(empty->begin(),empty->end(),[](const auto& item){return item.hasScript;}),"Absent records mean no script, without asserting storage availability");
    auto unicode=absent;
    unicode.erase(unicode.begin(),unicode.begin()+3);
    const std::string title="Synthetic \xc3\xa9";
    std::vector<std::uint8_t> prefix{1,1,0,0,0,0,0};prefix.insert(prefix.end(),title.begin(),title.end());
    prefix.insert(prefix.end(),{0,2,15,'T','e','s','t',0});prefix.insert(prefix.end(),unicode.begin(),unicode.end());
    const auto text=parseSlotDirectory(prefix);check(text && (*text)[0].title==title && (*text)[0].minorVersion==15,"Valid UTF-8 and version preserved in synthetic metadata");
    auto reports=fragment(longest);check(reports.size()>=2,"Captured list exercises fragmentation");
    SlotDirectoryDecoder decoder;
    check(!decoder.accept(reports[1],1'000'000'000),"Orphan continuation rejected");
    check(!decoder.accept(reports[0],2'000'000'000),"Partial list withheld");
    std::vector<std::uint8_t> input(64);input[0]=0x13;
    check(!decoder.accept(input,2'001'000'000),"Interleaved controller packet ignored");
    check(decoder.accept(reports[1],2'002'000'000).has_value(),"Controller packets do not corrupt slot assembly");
    decoder.accept(reports[0],3'000'000'000);
    check(!decoder.accept(reports[1],3'000'000'000+SlotDirectoryDecoder::maximumAssemblyNs),"Expired fragments rejected at deadline");
    decoder.accept(reports[0],4'000'000'000);malformed=reports[1];++malformed[2];
    check(!decoder.accept(malformed,4'001'000'000),"Changing declared length rejected");
    decoder.accept(reports[0],5'000'000'000);
    check(!decoder.accept(reports[1],4'999'999'999),"Backward clock rejected");
    malformed=reports[0];malformed[1]=0x10;malformed[2]=1;check(!decoder.accept(malformed,6'000'000'000),"Oversized report length rejected");
    {
        SlotRefreshSchedule schedule;
        NativeSlotStatus state;
        constexpr std::uint64_t second=1'000'000'000ULL;
        check(!schedule.takeRequest(state,second),"Disconnected slots never schedule background USB work");
        state.connected=true;
        check(schedule.takeRequest(state,second),"Connected empty directory is read automatically");
        check(!schedule.takeRequest(state,second+1),"Missing directory does not flood reads on every UI tick");
        state.pending=true;
        check(!schedule.takeRequest(state,10*second),"In-flight reads coalesce even after retry interval");
        state.pending=false;
        check(schedule.takeRequest(state,10*second),"A failed read retries without requiring the Refresh button");
        check(!schedule.takeRequest(state,15*second-1),"Read failure has a five-second retry backoff");
        check(schedule.takeRequest(state,15*second),"Read retry becomes eligible at its backoff boundary");
        state.directory=SlotDirectory{}; state.receivedNs=16*second;
        check(!schedule.takeRequest(state,61*second-1),"Verified directory stays visible without needless read requests");
        check(schedule.takeRequest(state,61*second),"Directory renews at45seconds before the60second expiry");
        state.pending=true;
        check(!schedule.takeRequest(state,62*second),"Background renewal cannot queue another read while pending");
        state.pending=false; state.receivedNs=62*second;
        check(!schedule.takeRequest(state,100*second),"Renewal resets age from the actual successful response");
        state.activationPending=true;
        check(!schedule.takeRequest(state,107*second),"Refresh never competes with a pending slot activation");
        state.activationPending=false;
        check(schedule.takeRequest(state,107*second),"Overdue refresh resumes after activation completes");
        state.receivedNs=108*second;
        schedule.requestNow();
        check(schedule.takeRequest(state,108*second),"An explicit Refresh can update a currently fresh list immediately");
        check(!schedule.takeRequest(state,108*second+1),"Explicit Refresh is consumed once");
        schedule.requestNow(); schedule.reset(); state.connected=false;
        check(!schedule.takeRequest(state,109*second),"Disconnect clears outstanding refresh intent");
        state.connected=true; state.directory.reset(); state.receivedNs=0;
        check(schedule.takeRequest(state,110*second),"Reconnect reads the new device session immediately");
        state.directory=SlotDirectory{}; state.receivedNs=111*second;
        check(schedule.takeRequest(state,second),"A clock rollback refreshes rather than extending a stale lease");
        check(!schedule.takeRequest(state,0),"An unavailable clock cannot schedule reads");
    }
    NativeBridge bridge;
    check(!bridge.activateSlot(2) && !bridge.slotStatus().activationPending,"Disconnected activation cannot be queued for reconnect");
    check(!bridge.requestSlots() && !bridge.slotStatus().directory && !bridge.slotStatus().pending,"Disconnected bridge neither fabricates slots nor queues a future hardware request");
    std::cout<<"PASS: "<<checks<<" slot protocol checks (captures and explicit fixtures; no hardware).\n";
}
