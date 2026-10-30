#include "app/titan_slots_window.h"
#include "titan/builtin_controller.h"
#include <QApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDragLeaveEvent>
#include <QDropEvent>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QJsonDocument>
#include <QPushButton>
#include <QTableWidget>
#include <QLabel>
#include <QMimeData>
#include <QUrl>
#include <QTemporaryDir>
#include <QThread>
#include <cstdlib>
#include <iostream>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace apollo::app {
struct TitanSlotsWindowTestAccess {
    static void seed(TitanSlotsWindow& window,const QJsonArray& values) {
        window.compiled_=true;window.sourceHash_=QString(64,'a');window.packageHash_=QString(64,'b');window.bytecodeHash_=QString(64,'c');window.compilerHash_=QString(64,'e');
        window.targetSlot_=1;window.renderSlots(values);window.updateActions();
    }
    static bool programEnabled(TitanSlotsWindow& window){return window.program_->isEnabled();}
    static bool refreshEnabled(TitanSlotsWindow& window){return window.refresh_->isEnabled();}
    static bool slotsEmpty(TitanSlotsWindow& window){return window.slots_.isEmpty();}
    static void beginCompletion(TitanSlotsWindow& window,const QString& result,const QString& expectedPath,const QString& action="ProgramSlot") {
        window.resultPath_=result;window.programmerPath_=expectedPath.toCaseFolded();window.action_=action;window.deviceSuspended_=true;window.complete(1);
    }
    static void poll(TitanSlotsWindow& window){window.pollProgrammerRelease();}
    static bool track(TitanSlotsWindow& window,qint64 pid,const QString& path,const QString& created){return window.trackProgrammer(pid,path,created);}
    static QProcess& process(TitanSlotsWindow& window){return window.process_;}
    static void beginTimeout(TitanSlotsWindow& window){window.action_="Compile";++window.generation_;window.completionReceived_=false;window.deadline_.start(1);}
    static void nextGeneration(TitanSlotsWindow& window){++window.generation_;window.completionReceived_=false;}
    static void captureOperations(TitanSlotsWindow& window,QStringList& operations){window.operationOverride_=[&operations](const QString& operation){operations.append(operation);};window.replacementReviewOverride_=[](const QJsonObject&){return false;};}
    static void result(TitanSlotsWindow& window,const QString& path,int code){window.resultPath_=path;window.complete(code);}
    static int target(TitanSlotsWindow& window){return window.targetSlot_;}
    static void timedOut(TitanSlotsWindow& window){window.timedOut_=true;}
    static void replacementReview(TitanSlotsWindow& window,std::function<bool(const QJsonObject&)> review){window.replacementReviewOverride_=std::move(review);}
    static QStringList programmingArguments(TitanSlotsWindow& window){return window.programmingArguments();}
    static void changeTarget(TitanSlotsWindow& window,int slot){window.targetSlot_=slot;}
    static void changeSlots(TitanSlotsWindow& window,const QJsonArray& values){window.renderSlots(values);}
    static void expireSlots(TitanSlotsWindow& window){window.slotsAge_.invalidate();}
    static void invalidateCompiled(TitanSlotsWindow& window){window.compiled_=false;}
    static void changeSourceHash(TitanSlotsWindow& window){window.sourceHash_=QString(64,'f');}
    static void expireReload(TitanSlotsWindow& window){window.reloadDeadline_.setRemainingTime(0);}
    static QString toolHash(TitanSlotsWindow& window){return window.compilerHash_;}
    static QString source(TitanSlotsWindow& window){return window.sourcePath_;}
    static QString title(TitanSlotsWindow& window){return window.preparedTitle();}
    static void tamperTool(TitanSlotsWindow& window){window.compilerHash_=QString(64,'0');}
};
}
using apollo::app::TitanSlotsWindow;
using Access=apollo::app::TitanSlotsWindowTestAccess;
namespace {
int checks{};
void check(bool condition,const char* message){++checks;if(!condition){std::cerr<<"FAIL: "<<message<<'\n';std::exit(1);}}
template<class Predicate>bool waitFor(Predicate predicate,int timeout=2000){QElapsedTimer timer;timer.start();while(!predicate()&&timer.elapsed()<timeout){QCoreApplication::processEvents(QEventLoop::AllEvents,5);QThread::msleep(1);}return predicate();}
QJsonArray fixtureSlots(){
    QJsonArray result;for(int n=1;n<=9;++n)result.append(QJsonObject{{"number",n},{"status",n<=3?"empty":"unavailable"},{"title",n<=3?"Empty":""},{"fingerprint",n<=3?QString(64,'d'):QString{}},{"hasTranslator",n<=3?QJsonValue(false):QJsonValue(QJsonValue::Null)}});return result;
}
apollo::titan::NativeSlotStatus nativeSlots() {
    apollo::titan::NativeSlotStatus state;state.connected=true;state.revision=1;state.directory=apollo::titan::SlotDirectory{};
    for(int row=0;row<9;++row)(*state.directory)[row].number=row+1;
    state.detail="Memory slots read directly from Titan Two.";return state;
}
QString processCreation(qint64 pid){
#ifdef _WIN32
    HANDLE process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,static_cast<DWORD>(pid));
    FILETIME creation{},exit{},kernel{},user{};
    if(!process)return {};
    const bool success=GetProcessTimes(process,&creation,&exit,&kernel,&user);CloseHandle(process);
    if(success)return QString::number((static_cast<quint64>(creation.dwHighDateTime)<<32)|creation.dwLowDateTime);
#endif
    return {};
}
void startFixture(QProcess& process){
    process.setProgram(QCoreApplication::applicationFilePath());process.setArguments({"--test-programmer"});
#ifdef _WIN32
    process.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* args){args->flags|=CREATE_NO_WINDOW;});
#endif
    process.start();check(process.waitForStarted(2000),"Local test process starts without Gtuner or hardware");
}
void workflow(const QString& root,bool drop,const QString& state,bool compileGood=true,bool validMetadata=true,bool gesture=false,const QString& timeoutStage={}) {
    static int index{};const auto directory=root+"/workflow-"+QString::number(++index);
    QDir().mkpath(directory+"/prepared/stage/compiled/build");
    const auto source=directory+"/source.gpc",prepared=directory+"/prepared/stage/source.gpc",bytecode=directory+"/prepared/stage/compiled/build/source.gbc",resultPath=directory+"/result.json";
    for(const auto& path:{source,prepared}){QFile file(path);check(file.open(QIODevice::WriteOnly),"Workflow source fixture exists");file.write("main { }\n");}
    const QByteArray bytes="test bytecode fixture, never executed";QFile artifact(bytecode);check(artifact.open(QIODevice::WriteOnly),"Workflow artifact fixture exists");artifact.write(bytes);artifact.close();
    const auto hash=QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex());
    TitanSlotsWindow window(directory);QStringList operations;Access::captureOperations(window,operations);
    const int targetRow=gesture?2:0;
    int suspends{},resumes{};window.onSuspendTitan=[&]{++suspends;};window.onResumeTitan=[&]{++resumes;};
    const auto deliver=[&](const QJsonObject& value){QFile file(resultPath);check(file.open(QIODevice::WriteOnly|QIODevice::Truncate),"Workflow result fixture can be delivered");file.write(QJsonDocument(value).toJson());file.close();Access::result(window,resultPath,value.value("success").toBool()?0:1);};
    if(gesture){
        window.setNativeSlotStatus(nativeSlots());window.resize(500,700);window.show();QApplication::processEvents();
        auto* table=window.findChild<QTableWidget*>("titanSlotsTable");QMimeData mime;mime.setUrls({QUrl::fromLocalFile(source)});
        QDragEnterEvent enter(table->visualItemRect(table->item(1,0)).center(),Qt::CopyAction,&mime,Qt::LeftButton,Qt::NoModifier);QApplication::sendEvent(table->viewport(),&enter);
        check(enter.isAccepted()&&table->currentRow()==1&&Access::target(window)==1,"Drag enter highlights an empty row without committing its target");
        const auto point=table->visualItemRect(table->item(targetRow,2)).center();QDragMoveEvent move(point,Qt::CopyAction,&mime,Qt::LeftButton,Qt::NoModifier);QApplication::sendEvent(table->viewport(),&move);
        check(move.isAccepted()&&table->currentRow()==targetRow&&Access::target(window)==1,"Drag move follows viewport row coordinates without changing the installation target");
        QDropEvent event(QPointF(point),Qt::CopyAction,&mime,Qt::LeftButton,Qt::NoModifier);QApplication::sendEvent(table->viewport(),&event);
        check(event.isAccepted()&&event.dropAction()==Qt::CopyAction&&Access::target(window)==3&&!table->isEnabled(),"Dropping commits and locks exactly the hovered slot as a copy operation");
        table->selectRow(0);check(Access::target(window)==3,"Selection changes cannot redirect a compiling targeted drop");
    }else window.importSource(source,1,drop);
    check(operations==QStringList{"Prepare"},"Explicit source selection begins with preparation");
    if(timeoutStage=="Prepare")Access::timedOut(window);
    deliver({{"action","Prepare"},{"success",true},{"preparedSourcePath",prepared},{"sourceHash",QString(64,'a')},{"packageHash",QString(64,'b')}});
    if(timeoutStage=="Prepare"){check(operations==QStringList{"Prepare"}&&!window.busy()&&suspends==0,"A preparation timeout cannot continue from a late successful helper result");return;}
    check(operations==QStringList{"Prepare","Compile"},"Prepared package is compiled before any device operation");
    if(timeoutStage=="Compile")Access::timedOut(window);
    deliver({{"action","Compile"},{"success",compileGood},{"compileConfirmed",compileGood},{"sourceHash",QString(64,'a')},{"packageHash",QString(64,'b')},
        {"bytecodePath",bytecode},{"bytecodeHash",hash},{"compilerHash",QString(64,'e')}});
    if(!compileGood||timeoutStage=="Compile"){check(!operations.contains("InspectSlots")&&!operations.contains("ProgramSlot")&&!window.busy()&&suspends==0,"Failed or timed-out compilation never enters the device workflow");return;}
    check(operations.last()=="InspectSlots"&&suspends==1&&resumes==0,"Successful compilation reads fresh slots under one native suspension");
    auto values=fixtureSlots();auto first=values[targetRow].toObject();first["status"]=state;first["title"]=state=="occupied"?"Existing user script":state=="empty"?"Empty":"";values[targetRow]=first;
    deliver({{"action","InspectSlots"},{"success",true},{"slotVerification",validMetadata?"reported":"unverified"},{"slots",values}});
    const bool shouldInstall=drop&&state=="empty"&&validMetadata;
    check(operations.contains("ProgramSlot")==shouldInstall,"Only a targeted drop with a freshly verified empty slot proceeds to programming");
    if(shouldInstall){
        check(window.busy()&&suspends==1&&resumes==0,"Inspection-to-programming keeps the target locked and PROG continuously suspended");
        check(Access::target(window)==targetRow+1,"Fresh inspection preserves the exact dropped target through programming");
        first["status"]="occupied";first["title"]="Installed test title";values[targetRow]=first;
        deliver({{"action","ProgramSlot"},{"success",true},{"programmerReleased",true},{"slotVerification","reported-title-after-install"},{"slots",values}});
        check(!window.busy()&&resumes==1&&!Access::programEnabled(window),"Completed drop releases PROG once and protects the now occupied target");
    }else check(!window.busy()&&resumes==1,"Browse review or rejected target releases PROG without programming");
}
void activeProgramming(const QString& root,const QString& scenario,bool startup=false) {
    const int target=startup?1:3;
    const auto directory=root+"/active-"+(startup?QString("startup-"):QString{})+scenario;
    QDir().mkpath(directory+"/prepared/stage/compiled/build");
    const auto source=directory+"/new.gpc",prepared=directory+"/prepared/stage/new.gpc",bytecode=directory+"/prepared/stage/compiled/build/new.gbc",resultPath=directory+"/result.json";
    const auto sourceText=scenario=="same_title"?QByteArray("#pragma METAINFO(\"Old Script\", 1, 0, \"Apollo\")\nmain { }\n"):QByteArray("#pragma METAINFO(\"New Script\", 1, 0, \"Apollo\")\nmain { }\n");
    for(const auto& path:{source,prepared}){QFile file(path);check(file.open(QIODevice::WriteOnly),"Active-slot fixture source created");file.write(sourceText);}
    const QByteArray bytes="offline fixture bytecode";QFile artifact(bytecode);check(artifact.open(QIODevice::WriteOnly),"Active-slot fixture artifact created");artifact.write(bytes);artifact.close();
    const auto hash=QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex());
    TitanSlotsWindow window(directory);QStringList operations;Access::captureOperations(window,operations);
    auto native=nativeSlots();native.receivedNs=100;auto& entry=(*native.directory)[target-1];entry.hasScript=scenario!="empty";entry.title="Old Script";entry.majorVersion=1;
    window.setNativeSlotStatus(native);window.setActiveSlot(startup?3:scenario=="no_active"?0:3);
    int suspends{},resumes{},reviews{},activations{};window.onSuspendTitan=[&]{++suspends;};window.onResumeTitan=[&]{++resumes;};
    window.onActivateSlot=[&](int number){check(number==3&&resumes==1&&!window.busy(),"New script activates only after the programmer releases PROG");++activations;return scenario!="reload_rejected";};
    Access::replacementReview(window,[&](const QJsonObject& token){++reviews;check(token.value("slot").toInt()==3&&token.value("existingTitle").toString()=="Old Script v1.00","Drag review identifies exact replacement");if(scenario=="drag_changed")Access::changeSourceHash(window);return scenario!="drag_cancel";});
    auto* table=window.findChild<QTableWidget*>("titanSlotsTable");table->selectRow(startup?2:0);
    const auto deliver=[&](const QJsonObject& value){QFile file(resultPath);check(file.open(QIODevice::WriteOnly|QIODevice::Truncate),"Active-slot fixture result written");file.write(QJsonDocument(value).toJson());file.close();Access::result(window,resultPath,value.value("success").toBool()?0:1);};
    const auto expected=scenario=="empty"?QString{}:scenario=="stale_title"?QString("Different title"):QString("Old Script v1.00");
    if(startup)window.programStartupSource(source,expected);
    else if(scenario.startsWith("drag_"))window.importSource(source,3,true);else window.programActiveSource(source,3,expected);
    if(scenario=="no_active"||scenario=="stale_title"){check(operations.isEmpty()&&!window.busy(),"Unknown active slot or stale click title starts no importer");return;}
    check(operations==QStringList{"Prepare"}&&Access::target(window)==target&&window.busy(),"One click locks the active slot rather than the selected table row");
    if(startup && scenario=="cancel_prepare")window.cancelStartupProgram();
    if(scenario=="switch_back"){window.setActiveSlot(2);window.setActiveSlot(3);}
    deliver({{"action","Prepare"},{"success",true},{"preparedSourcePath",prepared},{"sourceHash",QString(64,'a')},{"packageHash",QString(64,'b')}});
    if(startup && scenario=="cancel_prepare") {check(operations==QStringList{"Prepare"} && window.startupProgramResult()==false && !window.busy(),"cancelled startup never compiles or writes");return;}
    if(scenario=="switch_back"){check(operations==QStringList{"Prepare"}&&!window.busy()&&suspends==0,"Switching away and back cancels the original click without a device lease");return;}
    check(operations.last()=="Compile","Active-slot click prepares and compiles automatically");
    if(startup && scenario=="cancel_compile")window.cancelStartupProgram();
    if(scenario=="compile_switch")window.setActiveSlot(2);
    deliver({{"action","Compile"},{"success",true},{"compileConfirmed",true},{"sourceHash",QString(64,'a')},{"packageHash",QString(64,'b')},
        {"bytecodePath",bytecode},{"bytecodeHash",hash},{"compilerHash",QString(64,'e')}});
    if(startup && scenario=="cancel_compile") {check(!operations.contains("InspectSlots") && window.startupProgramResult()==false && !window.busy(),"cancelling compilation prevents later USB work");return;}
    if(scenario=="compile_switch"){check(!operations.contains("InspectSlots")&&!window.busy()&&suspends==0,"A changed active slot during compilation cancels before device access");return;}
    check(operations.last()=="InspectSlots"&&suspends==1,"Compiled click inspects actual device slots before any write");
    auto snapshot=fixtureSlots();auto slot=snapshot[target-1].toObject();slot["status"]=scenario=="empty"?"empty":"occupied";
    slot["title"]=scenario=="empty"?"Empty":scenario=="changed_title"?"Other Script v1.00":"Old Script v1.00";
    if(scenario=="translator")slot["hasTranslator"]=true;
    snapshot[target-1]=slot;
    if(startup && scenario=="cancel_inspect")window.cancelStartupProgram();
    deliver({{"action","InspectSlots"},{"success",true},{"slotVerification","reported"},{"slots",snapshot}});
    const bool expectedWrite=scenario=="success"||scenario=="empty"||scenario=="drag_confirm"||scenario.startsWith("reload_")||scenario=="cancel_write";
    check(operations.contains("ProgramSlot")==expectedWrite,"Only unchanged verified targets with the correct authorization reach programming");
    check(reviews==(scenario.startsWith("drag_")?1:0),"Active-slot button needs no second confirmation; occupied drag retains its review");
    if(!expectedWrite){check(!window.busy()&&resumes==1,"Rejected target or cancelled review releases device ownership without writing");if(startup)check(window.startupProgramResult()==false,"failed startup install is reported to the coordinator");return;}
    const auto args=Access::programmingArguments(window);
    check(args.contains("-AllowReplace")== (scenario!="empty"),"Only an occupied approved target sends explicit replacement permission");
    if(scenario!="empty")check(args.value(args.indexOf("-ExpectedExistingTitle")+1)=="Old Script v1.00","Replacement command binds the exact old title");
    check(args.value(args.indexOf("-ExpectedSlotFingerprint")+1)==QString(64,'d')&&Access::target(window)==target,"Program stage keeps the inspected fingerprint and clicked slot");
    slot["status"]="occupied";slot["title"]="New Script v1.00";snapshot[target-1]=slot;
    if(startup && scenario=="cancel_write") {window.cancelStartupProgram();check(window.busy() && resumes==0,"cancellation retains an in-flight writer and its USB lease");}
    deliver({{"action","ProgramSlot"},{"success",scenario!="reload_failed"},{"programmerReleased",true},{"slotVerification",scenario=="reload_unverified"?"unverified":"reported-title-after-install"},{"slots",snapshot}});
    check(!window.busy()&&resumes==1,"Verified active-slot programming completes and releases ownership once");
    if(startup) {
        const bool expectedSuccess=scenario!="reload_failed" && scenario!="reload_unverified" && scenario!="cancel_write";
        check(window.startupProgramResult()==expectedSuccess,"only verified uncancelled slot-1 installation reports startup success");
        native.receivedNs=200;entry.hasScript=true;entry.title="New Script";++native.revision;window.setNativeSlotStatus(native);
        check(activations==0,"fixed-slot startup leaves activation to the startup coordinator");return;
    }
    window.setNativeSlotStatus(native);
    check(activations==0,"Cached pre-install directory cannot activate the new script");
    window.setActiveSlot(0);native.connected=false;++native.revision;window.setNativeSlotStatus(native);
    check(activations==0,"No activation while reconnecting");
    native.connected=true;native.pending=true;native.receivedNs=200;entry.hasScript=true;entry.title="New Script";++native.revision;
    window.setNativeSlotStatus(native);window.setActiveSlot(3);
    check(activations==0,"Wait for the new directory read to finish");
    if(scenario=="reload_other_slot")window.setActiveSlot(2);
    if(scenario=="reload_changed")entry.title="Unexpected Script";
    if(scenario=="reload_timeout")Access::expireReload(window);
    native.pending=false;++native.revision;window.setNativeSlotStatus(native);
    const bool shouldActivate=scenario=="success"||scenario=="empty"||scenario=="drag_confirm"||scenario=="reload_rejected";
    if(activations!=(shouldActivate?1:0))std::cerr<<"Scenario "<<scenario.toStdString()<<": "<<window.findChild<QLabel*>("titanImportStatus")->text().toStdString()<<'\n';
    check(activations==(shouldActivate?1:0),"Only fresh verified unchanged active installations request activation");
    window.setActiveSlot(3);entry.title="New Script";native.receivedNs=300;++native.revision;window.setNativeSlotStatus(native);
    check(activations==(shouldActivate?1:0),"Activation attempts and cancellations never replay on later refreshes");
}
}
int main(int argc,char** argv){
    if(argc>1&&QString::fromLocal8Bit(argv[1])=="--test-programmer"){QThread::sleep(30);return 0;}
    qputenv("QT_QPA_PLATFORM","offscreen");QApplication app(argc,argv);QTemporaryDir directory;
    check(directory.isValid(),"Temporary test directory exists");
    {
        TitanSlotsWindow window(directory.path());QStringList operations;Access::captureOperations(window,operations);
        int reads{},suspends{};window.onReadSlots=[&]{++reads;};window.onSuspendTitan=[&]{++suspends;};
        window.findChild<QPushButton*>("refreshTitanSlots")->click();
        check(reads==1 && operations.isEmpty() && suspends==0,"Refresh uses the native callback without Gtuner or a USB ownership handoff");
        apollo::titan::NativeSlotStatus state;state.revision=1;state.connected=true;state.pending=true;
        window.setNativeSlotStatus(state);
        check(!Access::refreshEnabled(window) && !window.busy(),"Pending native reads coalesce refreshes without taking a programming lease");
        state.revision=2;state.pending=false;state.directory=apollo::titan::SlotDirectory{};
        for(int i=0;i<9;++i)(*state.directory)[i].number=i+1;
        auto& script=(*state.directory)[2];script.hasScript=true;script.title="Apollo Green Meter";script.author="Apollo";script.majorVersion=1;
        window.setActiveSlot(3);window.setNativeSlotStatus(state);
        auto* table=window.findChild<QTableWidget*>("titanSlotsTable");
        check(table->item(2,2)->text()=="Apollo Green Meter v1.00" && table->item(2,1)->text()=="Active","Native script metadata and active slot appear in the table");
        check(table->item(3,1)->text()=="No script","Absent SD entry does not invent available storage");
        check(Access::refreshEnabled(window) && !Access::programEnabled(window) && Access::slotsEmpty(window),"Native listing cannot create a programming fingerprint or authorize a write");
        state.pending=true;++state.revision;state.detail="Updating memory slots from Titan Two...";
        window.setNativeSlotStatus(state);
        check(table->item(2,2)->text()=="Apollo Green Meter v1.00" && table->item(2,1)->text()=="Active",
              "Background refresh retains verified titles and the live active marker");
        check(!Access::refreshEnabled(window) && !window.busy() && !Access::programEnabled(window),
              "Background metadata read coalesces refreshes and never grants programming access");
        int duringRefresh{};window.onActivateSlot=[&](int){++duringRefresh;return true;};
        window.setActiveSlot(1);table->cellDoubleClicked(2,2);
        check(duringRefresh==0,"Visible cached rows cannot activate while refresh is pending");
        state.pending=false;++state.revision;state.detail="Memory slots read directly from Titan Two.";
        (*state.directory)[2].minorVersion=1;window.setNativeSlotStatus(state);
        check(table->item(2,2)->text()=="Apollo Green Meter v1.01" && Access::refreshEnabled(window),
              "Completed refresh replaces displayed metadata without losing the selected script row");
        window.setActiveSlot(1);check(table->item(2,1)->text()=="Installed","Passive active-slot updates remove the previous active marker");
        int activated{},calls{};window.onActivateSlot=[&](int slot){activated=slot;++calls;return true;};
        table->selectRow(2);check(calls==0,"Single selection does not activate a slot");
        table->cellDoubleClicked(2,2);
        check(activated==3 && calls==1 && table->item(2,1)->text()=="Installed","Double-click requests activation without inventing device confirmation");
        table->cellDoubleClicked(3,0);check(calls==1,"Empty slots never issue activation");
        state.activationPending=true;++state.revision;window.setNativeSlotStatus(state);
        table->cellDoubleClicked(2,0);check(calls==1,"Pending activation rejects duplicate requests");
        state.activationPending=false;++state.revision;window.setNativeSlotStatus(state);
        window.setActiveSlot(3);table->cellDoubleClicked(2,0);
        check(calls==2 && table->item(2,1)->text()=="Active","Double-clicking the active slot reloads its installed script");
        ++state.revision;state.directory.reset();state.detail="Slot list expired. Refresh slots.";window.setNativeSlotStatus(state);
        check(table->item(2,2)->text()=="—" && window.findChild<QLabel*>("nativeSlotStatus")->text()==state.detail,"Expired native data clears displayed metadata");
        table->cellDoubleClicked(2,0);check(calls==2,"Expired directory cannot activate a script");
        state.revision=4;state.connected=false;window.setNativeSlotStatus(state);
        check(!Access::programEnabled(window) && operations.isEmpty() && suspends==0,"Disconnect never falls back to Gtuner or grants write access");
        Access::seed(window,fixtureSlots());
        state.revision=5;state.connected=true;state.directory=apollo::titan::SlotDirectory{};
        for(int i=0;i<9;++i)(*state.directory)[i].number=i+1;
        (*state.directory)[0].hasScript=true;(*state.directory)[0].title="Newly occupied";
        window.setNativeSlotStatus(state);
        check(!Access::programEnabled(window),"A native occupied result vetoes an older empty-slot programming inspection");
    }
    {
        QWidget dockContentParent;
        TitanSlotsWindow embedded(directory.path(),&dockContentParent);
        check(!embedded.isWindow(),"Slot content remains an embedded widget when owned by a dock");
        check(embedded.requestClose(),"Idle slot content accepts a dock close request");
    }
    {
        TitanSlotsWindow window(directory.path());
        check(!Access::programEnabled(window),"Initial unknown slots cannot be programmed");
        const auto valid=fixtureSlots();Access::seed(window,valid);check(Access::programEnabled(window),"Explicitly empty, translator-free slot with reviewed hashes can be programmed");
        auto occupied=valid;auto entry=occupied[0].toObject();entry["status"]="occupied";entry["title"]="Existing user script";occupied[0]=entry;
        Access::seed(window,occupied);check(!Access::programEnabled(window),"Occupied slot never offers unsupported replacement");
        auto falseEmpty=valid;entry=falseEmpty[0].toObject();entry.remove("hasTranslator");falseEmpty[0]=entry;
        Access::seed(window,falseEmpty);check(!Access::programEnabled(window)&&Access::slotsEmpty(window),"Missing translator metadata cannot masquerade as empty");
        auto duplicate=valid;duplicate[1]=duplicate[0];Access::seed(window,duplicate);check(!Access::programEnabled(window)&&Access::slotsEmpty(window),"Duplicate slot numbers invalidate the entire snapshot");
        auto unknown=valid;entry=unknown[0].toObject();entry["status"]="unknown";unknown[0]=entry;
        Access::seed(window,unknown);check(!Access::programEnabled(window),"Unknown slot cannot be programmed");
        auto wrongTitle=valid;entry=wrongTitle[0].toObject();entry["title"]="Existing user script";wrongTitle[0]=entry;
        Access::seed(window,wrongTitle);check(!Access::programEnabled(window),"An occupied title cannot be relabeled empty by a malformed status");
    }
    {
        const auto source=directory.filePath("drag-source.gpc");QFile file(source);check(file.open(QIODevice::WriteOnly),"A real local GPC drop fixture exists");file.write("main { }\n");file.close();
        TitanSlotsWindow window(directory.path());QStringList operations;Access::captureOperations(window,operations);
        auto state=nativeSlots();(*state.directory)[2].hasScript=true;(*state.directory)[2].title="Protected script";window.setNativeSlotStatus(state);
        window.resize(500,700);window.show();QApplication::processEvents();auto* table=window.findChild<QTableWidget*>("titanSlotsTable");table->selectRow(1);
        QMimeData mime;mime.setUrls({QUrl::fromLocalFile(source)});
        const auto point=[&](int row){return table->visualItemRect(table->item(row,2)).center();};
        const auto enter=[&](const QMimeData& data,int row,Qt::DropActions actions=Qt::CopyAction){QDragEnterEvent event(point(row),actions,&data,Qt::LeftButton,Qt::NoModifier);QApplication::sendEvent(table->viewport(),&event);return event.isAccepted();};
        const auto dropAt=[&](const QPoint& position,const QMimeData& data){QDropEvent event(QPointF(position),Qt::CopyAction,&data,Qt::LeftButton,Qt::NoModifier);QApplication::sendEvent(table->viewport(),&event);return event.isAccepted();};
        const auto leave=[&]{QDragLeaveEvent event;QApplication::sendEvent(table->viewport(),&event);};
        check(enter(mime,4)&&table->currentRow()==4,"Dragging over an empty SD slot previews it pending actual storage inspection");
        leave();check(table->currentRow()==1&&Access::target(window)==2&&operations.isEmpty(),"Leaving or cancelling a drag restores the original selection and starts no import");
        check(enter(mime,2)&&window.findChild<QLabel*>("nativeSlotStatus")->text().contains("Protected script")&&window.findChild<QLabel*>("nativeSlotStatus")->text().contains("without confirmation")&&operations.isEmpty(),"Occupied slots preview the named replacement and promise an explicit review");leave();
        check(enter(mime,0),"Valid row accepts a new drag after a rejected row");
        QDragMoveEvent occupied(point(2),Qt::CopyAction,&mime,Qt::LeftButton,Qt::NoModifier);QApplication::sendEvent(table->viewport(),&occupied);
        check(occupied.isAccepted()&&table->currentRow()==2&&Access::target(window)==2,"Moving onto an occupied row highlights its review destination without committing a target");
        leave();check(operations.isEmpty()&&table->currentRow()==1,"Cancelling occupied-row drag never prepares or programs a source");
        check(enter(mime,0),"Valid row accepts an outside-drop test");
        check(!dropAt(QPoint(table->viewport()->width()+3,20),mime)&&operations.isEmpty()&&table->currentRow()==1,"A drop outside the table rows does not silently choose or install a script");leave();
        QMimeData multiple;multiple.setUrls({QUrl::fromLocalFile(source),QUrl::fromLocalFile(source)});check(!enter(multiple,0),"Multiple files cannot masquerade as a single source drop");leave();
        QMimeData remote;remote.setUrls({QUrl("https://example.test/source.gpc")});check(!enter(remote,0),"Remote resource URLs are rejected");leave();
        QMimeData missing;missing.setUrls({QUrl::fromLocalFile(directory.filePath("missing.gpc"))});check(!enter(missing,0),"A missing file is rejected before preparation");leave();
        check(!enter(mime,0,Qt::MoveAction),"A move-only drag cannot transfer or delete the source file");leave();
        state.pending=true;++state.revision;window.setNativeSlotStatus(state);check(!enter(mime,0),"Pending slot refresh prevents accepting an ambiguous destination");leave();
        state.pending=false;state.directory.reset();++state.revision;window.setNativeSlotStatus(state);check(!enter(mime,0)&&window.findChild<QLabel*>("nativeSlotStatus")->text().contains("Refresh slots"),"Unknown slots guide the user to refresh instead of starting a programmer");leave();
        state=nativeSlots();state.revision=10;state.connected=false;window.setNativeSlotStatus(state);check(!enter(mime,0),"Disconnected Titan rejects source drops");leave();
        state.connected=true;++state.revision;window.setNativeSlotStatus(state);check(enter(mime,0),"Reconnected known-empty destination accepts preview");
        state.directory.reset();++state.revision;window.setNativeSlotStatus(state);
        check(!dropAt(point(0),mime)&&operations.isEmpty(),"Destination identity is checked again at the actual drop");leave();
        state=nativeSlots();state.revision=20;window.setNativeSlotStatus(state);
        window.importSource(source,1,true);check(window.busy()&&operations==QStringList{"Prepare"},"Fixture enters a source-preparation operation without hardware");
        check(!enter(mime,4)&&!dropAt(point(4),mime)&&operations==QStringList{"Prepare"}&&Access::target(window)==1,"An active import rejects competing drops and retains its target");
    }
    workflow(directory.path(),true,"empty",true,true,true);
    // Embedded controllers follow the same reviewed slot state machine, but
    // carry only IDs and receipts. Never launch the native programmer here.
    for(const auto* scenario:{"success","wrong_id","wrong_hash","wrong_version","tool_changed","stale_slot","cancel","receipt_path"}) {
        const auto controller=apollo::titan::builtinController("universal");check(controller.has_value(),"embedded fixture available");
        TitanSlotsWindow window(directory.path());QStringList operations;Access::captureOperations(window,operations);
        window.setNativeSlotStatus(nativeSlots());window.resize(500,700);window.show();QApplication::processEvents();
        auto* table=window.findChild<QTableWidget*>("titanSlotsTable");
        QMimeData mime;mime.setData(apollo::titan::builtinControllerMime,controller->id.toUtf8());
        const auto point=table->visualItemRect(table->item(0,2)).center();
        QDragEnterEvent enter(point,Qt::CopyAction,&mime,Qt::LeftButton,Qt::NoModifier);QApplication::sendEvent(table->viewport(),&enter);
        check(enter.isAccepted(),"embedded ID drag accepted without any source file");
        QDropEvent drop(QPointF(point),Qt::CopyAction,&mime,Qt::LeftButton,Qt::NoModifier);QApplication::sendEvent(table->viewport(),&drop);
        check(drop.isAccepted()&&operations==QStringList{"Prepare"}&&Access::source(window)==controller->reference(),"drop resolves exact embedded identity");
        const auto path=directory.filePath(QString("embedded-%1.json").arg(scenario));
        const auto deliver=[&](QJsonObject result){QFile file(path);check(file.open(QIODevice::WriteOnly|QIODevice::Truncate),"receipt fixture");file.write(QJsonDocument(result).toJson());file.close();Access::result(window,path,0);};
        auto prepared=controller->receipt("Prepare");prepared["action"]="Prepare";prepared["success"]=true;prepared["compilerHash"]=Access::toolHash(window);
        if(QString(scenario)=="wrong_id")prepared["controllerId"]="aim";
        deliver(prepared);
        if(QString(scenario)=="wrong_id") {check(operations==QStringList{"Prepare"}&&!window.busy(),"mismatched embedded ID stops preparation");continue;}
        check(operations==QStringList({"Prepare","Compile"})&&Access::title(window)==controller->displayTitle(),"compiled title comes from embedded bytecode, not GPC text");
        auto compiled=controller->receipt("Compile");compiled["action"]="Compile";compiled["success"]=true;compiled["compilerHash"]=Access::toolHash(window);
        if(QString(scenario)=="wrong_hash")compiled["bytecodeHash"]=QString(64,'a');
        if(QString(scenario)=="wrong_version")compiled["controllerTitle"]="Apollo Auto Swing v99.99";
        if(QString(scenario)=="receipt_path")compiled["bytecodePath"]=directory.filePath("unexpected.gbc");
        deliver(compiled);
        if(QStringList{"wrong_hash","wrong_version","receipt_path"}.contains(scenario)) {
            check(operations==QStringList({"Prepare","Compile"})&&!window.busy(),"tampered bytecode/metadata/export receipt stops before USB inspection");continue;
        }
        check(operations.back()=="InspectSlots","verified bytecode proceeds to fresh slot inspection");
        auto slotValues=fixtureSlots();
        if(QString(scenario)=="stale_slot"){auto slot=slotValues[0].toObject();slot["status"]="unknown";slotValues[0]=slot;}
        if(QString(scenario)=="cancel"){auto slot=slotValues[0].toObject();slot["status"]="occupied";slot["title"]="Existing custom script v1.00";slotValues[0]=slot;}
        if(QString(scenario)=="tool_changed")Access::tamperTool(window);
        deliver({{"action","InspectSlots"},{"success",true},{"slotVerification","reported"},{"slots",slotValues}});
        check((operations.back()=="ProgramSlot")== (QString(scenario)=="success"),"only verified, unchanged, authorized embedded workflow reaches programming seam");
        if(QString(scenario)=="success") {
            deliver({{"action","ProgramSlot"},{"success",false},{"message","simulated installer cancellation"}});
            check(!window.busy()&&Access::slotsEmpty(window),"failed embedded install releases ownership and invalidates slots");
        }
    }
    {
        TitanSlotsWindow window(directory.path());QStringList operations;Access::captureOperations(window,operations);
        window.importSource("apollo-controller:unknown",1,true);
        check(operations.isEmpty(),"unknown controller reference never falls through to custom compilation");
    }
    {
        // Real QProcess desktop/installer contract through offline preparation;
        // the guarded inspect fails before opening USB. No fabricated receipt.
        const auto prior=qgetenv("APOLLO_TEST_NO_HARDWARE");qputenv("APOLLO_TEST_NO_HARDWARE","1");
        TitanSlotsWindow window(directory.filePath("real-embedded"));
        auto& process=Access::process(window);QStringList stages;QStringList programs;
        QObject::connect(&process,&QProcess::started,[&]{stages.append(process.arguments().join('|'));programs.append(process.program());});
        window.importSource("apollo-controller:universal",1);
        check(waitFor([&]{return stages.size()>=3&&!window.busy();},15000),"real embedded preparation reaches hardware-disabled inspection and completes");
        check(stages[0].contains("--describe-builtin|universal|--prepare-action|Prepare")&&stages[1].contains("--prepare-action|Compile")&&stages[2].contains("--inspect"),"actual native command arguments use ID-only workflow");
        for(const auto& program:programs)check(QFileInfo(program).fileName()=="apollo_titan_program.exe","embedded workflow needs no Python process");
        check(Access::slotsEmpty(window),"hardware-disabled inspection cannot authorize programming");
        QDirIterator files(directory.filePath("real-embedded"),QDir::Files,QDirIterator::Subdirectories);
        while(files.hasNext()){files.next();check(files.fileInfo().suffix()=="json","real desktop workflow writes only JSON receipts, never script bytes");}
        if(prior.isNull())qunsetenv("APOLLO_TEST_NO_HARDWARE");else qputenv("APOLLO_TEST_NO_HARDWARE",prior);
    }
    workflow(directory.path(),true,"empty",true,true,false,"Prepare");
    workflow(directory.path(),true,"empty",true,true,false,"Compile");
    workflow(directory.path(),true,"empty");
    workflow(directory.path(),false,"empty");
    workflow(directory.path(),true,"occupied");
    workflow(directory.path(),true,"unknown");
    workflow(directory.path(),true,"empty",false);
    workflow(directory.path(),true,"empty",true,false);
    for(const auto* scenario:{"success","empty","no_active","stale_title","switch_back","compile_switch","changed_title","same_title","translator","drag_confirm","drag_cancel","drag_changed",
            "reload_failed","reload_unverified","reload_other_slot","reload_changed","reload_timeout","reload_rejected"})activeProgramming(directory.path(),scenario);
    for(const auto* scenario:{"success","empty","stale_title","changed_title","translator","reload_failed","reload_unverified",
            "cancel_prepare","cancel_compile","cancel_inspect","cancel_write"})activeProgramming(directory.path(),scenario,true);
#ifdef _WIN32
    {
        QProcess programmer;startFixture(programmer);
        const auto executable=QCoreApplication::applicationFilePath();const auto creation=processCreation(programmer.processId());
        check(!creation.isEmpty(),"Test process identity is available");
        const auto resultPath=directory.filePath("uncertain.json");QFile result(resultPath);check(result.open(QIODevice::WriteOnly),"Completion fixture can be written");
        result.write(QJsonDocument(QJsonObject{{"action","ProgramSlot"},{"success",false},{"programmingUncertain",true},{"programmerReleased",false},
            {"programmerPid",programmer.processId()},{"programmerPath",executable},{"programmerCreationFileTime",creation},{"slots",fixtureSlots()}}).toJson());result.close();
        TitanSlotsWindow window(directory.path());int resumes=0;window.onResumeTitan=[&]{++resumes;};
        Access::seed(window,fixtureSlots());Access::beginCompletion(window,resultPath,executable);
        check(resumes==0&&window.busy(),"Uncertain completion retains device ownership while the exact programmer process lives");
        check(!Access::programEnabled(window)&&!Access::refreshEnabled(window)&&Access::slotsEmpty(window),"Uncertain completion clears slots and disables competing actions");
        check(!Access::track(window,programmer.processId(),executable,QString::number(creation.toULongLong()+1)),"A reused PID with different creation time is rejected");
        window.show();check(!window.requestClose(),"Dock close request rejects a retained programmer workflow");
        window.close();check(window.isVisible()&&window.busy(),"Content close cannot hide the retained programmer workflow");
        programmer.kill();check(programmer.waitForFinished(2000),"Only the owned test process is terminated");
        Access::poll(window);check(!window.busy()&&resumes==1&&Access::slotsEmpty(window),"Actual process exit releases native ownership once and requires a fresh slot read");
        Access::poll(window);check(resumes==1,"Repeated release polling cannot repeat the handoff callback");window.close();
    }
#endif
    {
        TitanSlotsWindow window(directory.path());int resumes=0;window.onResumeTitan=[&]{++resumes;};
        Access::beginCompletion(window,directory.filePath("missing-result.json"),{},"InspectSlots");
        check(resumes==1&&!window.busy()&&Access::slotsEmpty(window),"Failed inspection without any programmer leaves unknown slots and releases ownership");
    }
    {
        TitanSlotsWindow window(directory.path());auto& process=Access::process(window);startFixture(process);Access::beginTimeout(window);
        QElapsedTimer tick;tick.start();check(waitFor([&]{return tick.elapsed()>40;}),"Timeout handler was given an event-loop turn");
        process.kill();check(waitFor([&]{return process.state()==QProcess::NotRunning;}),"First timed-out test task exited");
        Access::nextGeneration(window);startFixture(process);tick.restart();
        check(waitFor([&]{return tick.elapsed()>2200;},2600),"Old delayed timeout has elapsed");
        check(process.state()==QProcess::Running,"An old timeout cannot kill a newer task generation");
        process.kill();check(waitFor([&]{return process.state()==QProcess::NotRunning;}),"Second test task was cleaned up");
    }
    std::cout<<"PASS: "<<checks<<" Titan slot UI/lifecycle checks (fixtures only).\n";
}
