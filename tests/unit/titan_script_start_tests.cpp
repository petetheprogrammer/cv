#include "app/titan_script_start.h"
#include "titan/builtin_controller.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <cstdlib>
#include <iostream>

using apollo::app::TitanScriptStart;
using apollo::app::VisionPreparation;
namespace {
int checks{};
void check(bool ok,const char* message) {++checks;if(!ok){std::cerr<<message<<'\n';std::exit(1);}}
void write(const QString& path) {QFile f(path);check(f.open(QIODevice::WriteOnly),"fixture file opens");f.write("fixture only");}
struct Fixture {
    QTemporaryDir directory;
    QString python=directory.filePath("mlb_auto_swing.py"),gpc;
    TitanScriptStart::Snapshot state;
    int connections{},reads{},programs{},activations{},cancels{};
    bool acceptProgram{true},acceptActivation{true};
    QString observedTitle;
    TitanScriptStart coordinator;
    Fixture(QString receiver=apollo::titan::builtinController("universal").value().reference()) : gpc(std::move(receiver)), coordinator({{python,gpc,"Apollo Universal",1,0},
        {directory.filePath("aim_engine.py"),gpc,"Apollo Universal",1,0},
        {directory.filePath("green_meter.py"),gpc,"Apollo Universal",1,0},
        {directory.filePath("minecraft_fishing.py"),gpc,"Apollo Universal",1,0},
        {directory.filePath("pitching.exe"),gpc,"Apollo Universal",1,0}}, {
        [this]{return state;},[this]{++connections;state.connecting=true;},[this]{++reads;},[this]{++cancels;},
        [this](int slot){check(slot==1,"only slot 1 activates");++activations;return acceptActivation;},
        [this](const QString& path,const QString& title){check(path==gpc,"only mapped GPC is programmed");observedTitle=title;++programs;
            state.programmerBusy=acceptProgram;state.programSucceeded.reset();return acceptProgram;}}) {
        for(const auto name:{"aim_engine.py","green_meter.py","minecraft_fishing.py","pitching.exe"})write(directory.filePath(name));
        write(python);state.nativeSlots.connected=true;state.nativeSlots.receivedNs=100;
        state.nativeSlots.directory=apollo::titan::SlotDirectory{};
        for(int i=0;i<9;++i)(*state.nativeSlots.directory)[i].number=i+1;
    }
    void installed(const std::string& title="Apollo Universal",int minor=0) {
        auto& slot=(*state.nativeSlots.directory)[0];slot.hasScript=true;slot.title=title;slot.majorVersion=1;slot.minorVersion=minor;slot.author="Apollo";
    }
    void running(int slot=1,const std::string& title="Apollo Universal",int minor=0) {state.active=apollo::titan::ActiveScriptMetadata{std::uint8_t(slot),title,1,std::uint8_t(minor),"Apollo"};}
    VisionPreparation start() {return coordinator.prepare(python,0);}
    VisionPreparation fresh(qint64 time=1) {++state.nativeSlots.receivedNs;return coordinator.prepare(python,time);}
    void embed() {
        check(QFile::remove(python),"embedded script has no loose source file");
        check(QDir().mkpath(directory.filePath("python-runtime")),"embedded runtime directory");
        write(directory.filePath("python-runtime/apollo_python.exe"));
        QFile index(directory.filePath("compiled-python.json"));
        check(index.open(QIODevice::WriteOnly),"embedded manifest opens");
        index.write(QJsonDocument(QJsonObject{{"schema",2},
            {"executable",QJsonObject{{"file","python-runtime/apollo_python.exe"}}},
            {"modules",QJsonArray{QJsonObject{{"file","mlb_auto_swing.py"}}}}}).toJson());
    }
};
}
int main(int argc,char** argv) {
    QCoreApplication app(argc,argv);
    {
        Fixture f;f.embed();f.running(2);
        check(f.start().state==VisionPreparation::Pending&&f.reads==1,"embedded customer script must prepare Titan despite absent source");
        check(f.fresh().state==VisionPreparation::Pending&&f.programs==1,"embedded customer script installs slot 1");
        f.state.programmerBusy=false;f.state.programSucceeded=true;
        f.coordinator.prepare(f.python,2);f.installed();f.fresh(3);
        check(f.activations==1&&f.coordinator.prepare(f.python,4).state==VisionPreparation::Pending,"embedded startup waits for confirmed slot-1 execution");
        f.running();check(f.coordinator.prepare(f.python,5).state==VisionPreparation::Ready,"embedded startup completes after receiver verification");
    }
    {
        Fixture f;f.embed();f.installed();f.running();
        const auto alias=f.directory.filePath("mlb_auto_swing.pyd");
        check(f.coordinator.prepare(alias,0).state==VisionPreparation::Pending,"compiled alias resolves the same embedded module");
        ++f.state.nativeSlots.receivedNs;
        check(f.coordinator.prepare(alias,1).state==VisionPreparation::Ready&&!f.programs&&!f.activations,"matching embedded receiver avoids redundant flash writes");
    }
    {
        Fixture f;f.embed();Fixture other;other.embed();
        check(f.coordinator.prepare(other.python,0).state==VisionPreparation::Ready&&!f.reads&&!f.programs,"another runtime with the same module name cannot trigger installation");
        QDir().mkpath(f.directory.filePath("custom"));
        const auto custom=f.directory.filePath("custom/mlb_auto_swing.py");write(custom);
        check(f.coordinator.prepare(custom,1).state==VisionPreparation::Ready&&!f.reads&&!f.programs,"unlisted custom module cannot borrow embedded receiver identity");
        check(QFile::remove(f.directory.filePath("python-runtime/apollo_python.exe")),"remove isolated fixture runtime");
        check(f.start().state==VisionPreparation::Ready&&!f.reads&&!f.programs,"missing runtime is not inferred from a logical filename");
    }
    {
        apollo::app::RemoteVisionStart remote;
        int connects=0;const auto connect=[&]{++connects;};
        check(remote.prepare(false,false,false,{},0,connect).state==VisionPreparation::Failed&&!connects,"Unpaired Remote Play never attempts a connection");
        check(remote.prepare(true,true,true,{},0,connect).state==VisionPreparation::Ready&&!connects,"An existing Remote Play connection is reused");
        check(remote.prepare(true,false,false,{},10,connect).state==VisionPreparation::Pending&&connects==1,"Start connects a paired PS5 once");
        check(remote.prepare(true,false,true,{},20,connect).state==VisionPreparation::Pending&&connects==1,"Polling does not duplicate a Remote Play connection");
        check(remote.cancel()&&!remote.cancel(),"Stop releases only the connection this startup requested");
        remote.prepare(true,false,true,{},30,connect);
        check(!remote.cancel()&&connects==1,"A pre-existing connection attempt is not owned by startup");
        remote.prepare(true,false,false,{},40,connect);
        check(remote.prepare(true,false,false,"PS5 unavailable",50,connect).state==VisionPreparation::Failed&&connects==2,"Remote failure does not automatically reconnect");
        check(remote.cancel(),"A failed startup retains connection cleanup ownership");
        remote.prepare(true,false,false,{},60,connect);
        check(remote.prepare(true,false,true,{},30061,connect).state==VisionPreparation::Failed,"Remote startup has a bounded wait");remote.cancel();
        remote.prepare(true,false,false,{},70,connect);
        check(remote.prepare(true,true,true,{},80,connect).state==VisionPreparation::Ready&&!remote.cancel(),"Successful Remote Play remains connected after startup");
    }
    {
        Fixture f;
        // A previous Apollo release used slot 3. Its presence must not satisfy
        // the new startup request or make the installer target that old slot.
        auto& old=(*f.state.nativeSlots.directory)[2];old.hasScript=true;old.title="Apollo Auto Swing";old.author="Apollo";old.majorVersion=1;old.minorVersion=4;
        f.running(3);f.state.nativeSlots.connected=false;
        check(f.start().state==VisionPreparation::Pending&&f.connections==1&&!f.programs,"Start connects before inspecting or programming");
        f.state.nativeSlots.connected=true;f.coordinator.prepare(f.python,1);
        check(f.reads==1&&!f.programs,"Connection is followed by a fresh directory read");
        check(f.fresh(2).state==VisionPreparation::Pending&&f.programs==1&&f.observedTitle.isEmpty(),"A matching old slot-3 receiver does not substitute for empty slot 1");
        f.state.programmerBusy=false;f.state.programSucceeded=true;f.coordinator.prepare(f.python,3);
        f.installed();f.fresh(4);
        check(f.activations==1&&f.coordinator.prepare(f.python,5).state==VisionPreparation::Pending,"Installing slot 1 selects it and waits while slot 3 is still running");
        f.running(1);
        check(f.coordinator.prepare(f.python,6).state==VisionPreparation::Ready,"Only confirmed slot-1 runtime starts vision");
        check(old.title=="Apollo Auto Swing"&&old.number==3,"Existing slot-3 metadata remains unchanged");
    }
    {
        Fixture f;f.installed();f.running();
        check(f.start().state==VisionPreparation::Pending && f.reads==1,"startup requests fresh slot data");
        check(f.coordinator.prepare(f.python,1).state==VisionPreparation::Pending,"old directory cannot satisfy a new start");
        check(f.fresh(2).state==VisionPreparation::Ready && f.programs==0 && f.activations==0,"matching active receiver skips programming and reload");
    }
    {
        Fixture f;f.installed();f.running();
        for(const auto name:{"mlb_auto_swing.py","pitching.exe","aim_engine.py","green_meter.py","minecraft_fishing.py","mlb_auto_swing.py"}){
            const auto path=f.directory.filePath(name);f.coordinator.prepare(path,0);++f.state.nativeSlots.receivedNs;
            check(f.coordinator.prepare(path,1).state==VisionPreparation::Ready,"different feature paths reuse same universal slot");
        }
        check(f.programs==0&&f.activations==0,"switching modes never rewrites or reloads an already active universal slot");
    }
    {
        Fixture f;f.installed();f.running(2);f.start();
        check(f.fresh().state==VisionPreparation::Pending && f.activations==1 && f.programs==0,"installed receiver is selected without rewriting flash");
        f.state.nativeSlots.activationPending=true;f.running();
        check(f.coordinator.prepare(f.python,2).state==VisionPreparation::Pending,"activation must finish before vision");
        f.state.nativeSlots.activationPending=false;
        check(f.coordinator.prepare(f.python,3).state==VisionPreparation::Ready,"runtime identity confirms slot 1");
    }
    {
        Fixture f;f.installed();f.running();(*f.state.nativeSlots.directory)[0].author="Other";
        f.start();f.fresh();
        check(f.programs==1,"matching title and version from another author never skips the verified receiver install");
    }
    for(bool occupied:{false,true}) {
        Fixture f;if(occupied)f.installed("Apollo Fishing",0);f.running(1,"Other",0);f.start();
        check(f.fresh().state==VisionPreparation::Pending && f.programs==1,"empty or different slot 1 starts one install");
        check(f.observedTitle==(occupied?"Apollo Fishing v1.00":""),"installation binds replacement to observed old contents");
        f.coordinator.prepare(f.python,2);check(f.programs==1,"polling cannot duplicate a flash operation");
        f.state.programmerBusy=false;f.state.programSucceeded=true;f.state.nativeSlots.connected=false;
        check(f.coordinator.prepare(f.python,3).state==VisionPreparation::Pending,"program success alone does not start vision");
        f.installed();f.running();f.state.nativeSlots.connected=true;
        check(f.coordinator.prepare(f.python,4).state==VisionPreparation::Pending && f.activations==0,"pre-install directory is never accepted after programming");
        check(f.fresh(5).state==VisionPreparation::Pending && f.activations==1,"verified replacement reloads even the previously active slot");
        check(f.coordinator.prepare(f.python,6).state==VisionPreparation::Ready,"verified installation and runtime permit vision");
    }
    {
        Fixture f;f.installed("Apollo Auto Swing",3);f.start();f.fresh();
        check(f.programs==1,"outdated receiver version is replaced");
        f.state.programmerBusy=false;f.state.programSucceeded=false;f.state.programDetail="Compile failed";
        const auto result=f.coordinator.prepare(f.python,2);
        check(result.state==VisionPreparation::Failed && result.detail.contains("Compile failed") && f.activations==0,"compiler failure remains visible and never activates");
    }
    {
        Fixture f;f.start();f.fresh();f.coordinator.cancel();
        check(f.cancels==1 && f.activations==0,"Stop cancels pending installation startup without activating anything");
        check(f.start().state==VisionPreparation::Failed && f.programs==1,"a retained programmer blocks another startup");
    }
    {
        Fixture f;f.state.nativeSlots.connected=false;f.start();f.coordinator.prepare(f.python,1);
        check(f.connections==1,"disconnected startup connects once");
        check(f.coordinator.prepare(f.python,10001).state==VisionPreparation::Failed,"missing Titan times out without programming");
    }
    {
        Fixture f;f.start();f.state.nativeSlots.connected=false;
        check(f.coordinator.prepare(f.python,2).state==VisionPreparation::Failed && !f.programs,"disconnect aborts directory preparation");
    }
    {
        Fixture f;f.installed();f.running(2);f.start();f.fresh();
        check(f.coordinator.prepare(f.python,10002).state==VisionPreparation::Failed,"unconfirmed activation cannot silently start vision");
    }
    {
        Fixture f;f.start();f.fresh();
        check(f.coordinator.prepare(f.python,120002).state==VisionPreparation::Failed && f.cancels==1,"program timeout cancels future stages without retrying a write");
    }
    {
        Fixture f;f.acceptProgram=false;f.start();
        check(f.fresh().state==VisionPreparation::Failed,"installer rejection stops startup");
    }
    {
        Fixture f;f.installed();f.acceptActivation=false;f.start();
        check(f.fresh().state==VisionPreparation::Failed,"slot selection rejection stops startup");
    }
    {
        Fixture f;QDir().mkpath(f.directory.filePath("custom"));
        const auto custom=f.directory.filePath("custom/mlb_auto_swing.py");write(custom);
        check(f.coordinator.prepare(custom,0).state==VisionPreparation::Ready && f.reads==0 && f.programs==0,"same-named custom Python cannot trigger a bundled receiver write");
    }
    {
        Fixture f;f.start();f.fresh();const auto custom=f.directory.filePath("custom.py");write(custom);
        check(f.coordinator.prepare(custom,2).state==VisionPreparation::Ready && f.cancels==1,"script selection cancels the previous pending installation intent");
    }
    {
        Fixture f("apollo-controller:missing");
        check(f.start().state==VisionPreparation::Failed && f.programs==0,"missing bundled receiver is reported before USB work");
    }
    std::cout<<"PASS: "<<checks<<" slot-1 startup checks without hardware\n";
}
