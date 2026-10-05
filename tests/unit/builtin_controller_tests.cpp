#include "titan/builtin_controller.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QJsonDocument>
#include <QProcess>
#include <QTemporaryDir>
#include <cstdlib>
#include <iostream>
#ifdef _WIN32
#include <windows.h>
#endif
using namespace apollo::titan;
namespace {
int checks{};
void check(bool condition,const char* message){++checks;if(!condition){std::cerr<<message<<'\n';std::exit(1);}}
}
int main(int argc,char** argv) {
    QCoreApplication app(argc,argv);qputenv("APOLLO_TEST_NO_HARDWARE","1");
    QTemporaryDir temp;check(temp.isValid(),"isolated test directory");
    const auto tool=QCoreApplication::applicationDirPath()+"/apollo_titan_program.exe";
    const auto toolHash=unredirectedFileHash(tool);check(toolHash.size()==64,"real native installer required");
    int sequence{};
    const auto invoke=[&](QStringList args,bool success) {
        const auto output=temp.filePath(QString("receipt-%1.json").arg(++sequence));
        args<<"--result"<<output;
        QProcess process;process.setWorkingDirectory(temp.path());process.start(tool,args);
        check(process.waitForStarted(3000)&&process.waitForFinished(10000),"offline native command completes");
        QFile receipt(output);check(receipt.open(QIODevice::ReadOnly),"native receipt exists");
        const auto result=QJsonDocument::fromJson(receipt.readAll()).object();
        check(result["success"].toBool()==success && (process.exitCode()==0)==success,"native status agrees");
        check(!process.readAllStandardOutput().contains("programming_started"),"no controller programming occurred");
        check(!result.contains("bytecode")&&!result.contains("bytecodePath"),"receipt cannot export bytecode");
        return result;
    };
    check(builtinControllerIds().size()==4,"exact bundled allowlist");
    for(const auto& id:builtinControllerIds()) {
        const auto image=builtinController(id);check(image.has_value(),"valid embedded image");
        check(image->bytecode.size()>=13&&image->bytecode.size()<=8192,"bounded original image");
        check(controllerFromReference(image->reference())->sha256()==image->sha256(),"opaque identity resolves exact image");
        for(const auto& stage:{QString("Prepare"),QString("Compile")}) {
            const auto result=invoke({"--describe-builtin",id,"--prepare-action",stage},true);
            const auto expected=image->receipt(stage);
            for(auto it=expected.begin();it!=expected.end();++it)check(result[it.key()]==it.value(),"desktop and installer agree on every receipt field");
            check(result["compilerHash"]==toolHash,"tool identity is pinned");
        }
        auto result=invoke({"--builtin",id,"--slot","1","--expected-slot",QString(64,'a'),"--expected-image",QString(64,'0')},false);
        check(result["message"].toString().contains("Bytecode changed"),"altered digest rejected before USB");
        result=invoke({"--builtin",id,"--slot","1","--expected-slot",QString(64,'a'),"--expected-image",image->sha256()},false);
        check(result["message"].toString().contains("Hardware access is disabled"),"valid install reaches test hardware guard, not USB");
        result=invoke({"--builtin",id,"--slot","4","--expected-slot",QString(64,'a'),"--expected-image",image->sha256()},false);
        check(result["message"].toString().contains("reviewed internal slot"),"unsupported slot rejected before USB");
    }
    for(const auto& id:{"../aim","aim.gpc","AIM","auto-swing-copy","aim?file=other",""}) {
        check(!builtinController(id)&&!controllerFromReference(QString("apollo-controller:")+id),"unknown or modified identity rejected");
        const auto result=invoke({"--describe-builtin",id,"--prepare-action","Prepare"},false);
        check(result["message"].toString().contains("Unknown embedded"),"CLI cannot resolve modified identity");
    }
    invoke({"--describe-builtin","aim","--inspect","--prepare-action","Prepare"},false);
    invoke({"--describe-builtin","aim","--prepare-action","ProgramSlot"},false);
    const auto fixture=temp.filePath("normal-file.bin");QFile file(fixture);check(file.open(QIODevice::WriteOnly),"identity fixture");file.write("fixture");file.close();
    const auto hash=unredirectedFileHash(fixture);check(hash.size()==64,"regular file hashed");
    check(unredirectedFileHash(temp.path()+"/../"+QFileInfo(temp.path()).fileName()+"/normal-file.bin").isEmpty(),"traversal rejected");
#ifdef _WIN32
    wchar_t shortPath[32768]{};
    const auto size=GetShortPathNameW(reinterpret_cast<LPCWSTR>(fixture.utf16()),shortPath,32768);
    check(size>0&&unredirectedFileHash(QString::fromWCharArray(shortPath))==hash,"Windows short alias keeps same identity");
    check(unredirectedFileHash(fixture.toUpper())==hash,"Windows case alias keeps same identity");
    // Junction creation needs no elevation. Keep both ends inside this test root.
    const auto actual=temp.filePath("actual"),redirect=temp.filePath("redirect");QDir().mkdir(actual);
    QProcess junction;junction.start("cmd.exe",{"/c","mklink","/J",QDir::toNativeSeparators(redirect),QDir::toNativeSeparators(actual)});
    check(junction.waitForFinished(5000)&&junction.exitCode()==0,"isolated junction fixture created");
    QFile redirected(actual+"/image.bin");check(redirected.open(QIODevice::WriteOnly),"junction payload");redirected.write("fixture");redirected.close();
    check(unredirectedFileHash(redirect+"/image.bin").isEmpty(),"junction installer redirection rejected");
    check(RemoveDirectoryW(reinterpret_cast<LPCWSTR>(redirect.utf16())),"remove only test-owned junction, never its target");
#endif
    QDirIterator files(temp.path(),QDir::Files,QDirIterator::Subdirectories);
    while(files.hasNext()) {
        files.next();const auto suffix=files.fileInfo().suffix().toLower();
        check(!QStringList{"gpc","gph","gps","gbc"}.contains(suffix),"no source/listing/bytecode extracted to disk");
    }
    std::cout<<"PASS: "<<checks<<" embedded controller checks; no hardware.\n";
}
