#include "licensing/protected_package.h"
#include "cv/worker_host.h"
#include "pinpoint_fixture.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QFile>
#include <QJsonArray>
#include <QTemporaryDir>
#include <QUuid>
#include <QtEndian>
#include <cstdlib>
#include <iostream>
#include <cmath>
#include <cstring>
namespace apollo::licensing {
struct ProtectedExecutionTestAccess {
    static void key(ProtectedExecution& r,const QString& name){r.keyName_=name;}
    static mlb::Output process(ProtectedExecution& r,const QByteArray& p,qint64 ns,qint64 utc,qint64 mono){return r.processAt(p,1920,1080,ns,ns+12'000'000,utc,mono);}
};
}
using namespace apollo::licensing;
namespace {
int checks=0;
void check(bool value,const char* why){++checks;if(!value){std::cerr<<why<<'\n';std::exit(1);}}
void write(const QString& path,const QByteArray& bytes){QFile f(path);check(f.open(QIODevice::WriteOnly) && f.write(bytes)==bytes.size(),"write isolated fixture");}
QByteArray signedPackage(DeviceKey& key,const QByteArray& payload){
    const auto manifest=QJsonDocument(QJsonObject{{"schema",1},{"product","auto-swing"},{"packageId","auto-swing.native"},{"version","local-test"},{"runtime","apollo-native-v1"},
        {"payloadSha256",QString::fromLatin1(QCryptographicHash::hash(payload,QCryptographicHash::Sha256).toHex())},{"payloadBytes",payload.size()}}).toJson(QJsonDocument::Compact);
    QByteArray result=QByteArray::fromHex("41504b473100");char size[4];qToBigEndian<quint32>(manifest.size(),reinterpret_cast<uchar*>(size));result.append(size,4);
    return result+manifest+key.sign("apollo-package-v1\n"+manifest)+payload;
}
QByteArray token(DeviceKey& authority,const QString& deviceKey,const QString& hash,qint64 now,qint64 expiry,QString type="apollo-lease+jwt"){
    const auto encode=[](const QByteArray& b){return b.toBase64(QByteArray::Base64UrlEncoding|QByteArray::OmitTrailingEquals);};
    const auto header=encode(QJsonDocument(QJsonObject{{"alg","ES256"},{"typ",type}}).toJson(QJsonDocument::Compact));
    const auto body=encode(QJsonDocument(QJsonObject{{"iss","https://native-test/"},{"aud","apollo-worker"},{"product","auto-swing"},{"device","registered-device"},
        {"device_key",deviceKey},{"package_sha256",hash},{"iat",now},{"nbf",now},{"exp",expiry}}).toJson(QJsonDocument::Compact));
    const auto bytes=header+'.'+body;return bytes+'.'+encode(authority.sign(bytes));
}
}
int main(int argc,char** argv){
    QCoreApplication app(argc,argv);QTemporaryDir temp;check(temp.isValid(),"isolated directory");
    const auto name="Apollo.AutomatedTest.NativeMlb."+QUuid::createUuid().toString(QUuid::WithoutBraces);
    DeviceKey device,authority,other;check(device.open(name,true),"throwaway device key");check(authority.open(name+".authority",true),"throwaway publisher/lease key");check(other.open(name+".other",true),"other device key");
    const auto package=signedPackage(authority,ProtectedExecution::nativeDescriptor());const auto packagePath=temp.filePath("engine.apkg");write(packagePath,package);
    const auto hash=QString::fromLatin1(QCryptographicHash::hash(package,QCryptographicHash::Sha256).toHex());
    const auto utc=QDateTime::currentSecsSinceEpoch(),mono=static_cast<qint64>(apollo::cv::WorkerHost::monotonicMs());
    const auto grant=token(authority,device.id(),hash,utc,utc+120);
    ProtectedExecution runtime({authority.publicSpki(),authority.publicSpki(),"https://native-test/","registered-device",device.id()});
    ProtectedExecutionTestAccess::key(runtime,name);
    check(!runtime.start(packagePath,{},utc,mono).isEmpty() && !runtime.running(),"package alone never authorizes native execution");
    check(!runtime.start(packagePath,token(authority,device.id(),hash,utc,utc+120,"apollo-menu+jwt"),utc,mono).isEmpty(),"menu token cannot run engine");
    ProtectedExecutionTestAccess::key(runtime,name+".other");
    check(runtime.start(packagePath,grant,utc,mono)=="native_device_key_mismatch","copied lease cannot substitute another local device key");
    ProtectedExecutionTestAccess::key(runtime,name);
    check(runtime.start(packagePath,grant,utc,mono).isEmpty() && runtime.running(),"signed matching implementation and local device possession authorize runtime");
    check(!runtime.configured(),"authorization does not configure or arm output");
    const auto modelPath=temp.filePath("ball.json");const QByteArray model("{\"schema\":\"test-only-manifest\"}");write(modelPath,model);
    const auto modelHash=QCryptographicHash::hash(model,QCryptographicHash::Sha256);QJsonArray pitches;
    for(int i=0;i<3;++i)pitches.append(QJsonObject{{"pitch_id",QString::number(i)},{"reviewed",true},{"radius_px",12},{"radius_uncertainty_px",.2},{"command_to_contact_ms",215}});
    QJsonObject cal{{"schema","apollo.swing-contact/1"},{"model_sha256",QString::fromLatin1(modelHash.toHex())},{"resolution",QJsonArray{1920,1080}},{"button",1},{"focus_detection",false},{"camera","test"},{"samples",pitches}};
    const auto calPath=temp.filePath("calibration.json");write(calPath,QJsonDocument(cal).toJson(QJsonDocument::Compact));
    QJsonObject settings{{"swing_model",modelPath},{"swing_contact_profile",calPath},{"swing_enabled",true},{"swing_revision",1},{"swing_pitch_window",false}};
    check(runtime.configure(settings).isEmpty() && runtime.configured(),"native configuration validates reviewed calibration");
    QByteArray packet("APBD",4);packet.append(char(1));packet.append(char(3));packet.append(char(0));packet.append(char(0));packet.append(QByteArray::fromHex("00000001"));packet+=modelHash;packet+=QByteArray(16,0);
    const qint64 ns=1'000'000'000;
    auto result=ProtectedExecutionTestAccess::process(runtime,packet,ns,utc,mono);
    check(result.feedback.size()==36 && result.feedback[5]==0,"valid runtime starts with neutral handshake");
    bool scheduled=false;
    for(int i=1;i<=21;++i){
        const double t=(i*16-450)/300.,depth=1-t,r=12/depth,x=900+20*t/depth,y=650+(-40*t+100*t*t)/depth;
        auto measured=packet;measured[6]=1;
        for(float value:{float(x-r),float(y-r),float(x+r),float(y+r),.9f}){quint32 bits;std::memcpy(&bits,&value,4);char bytes[4];qToBigEndian(bits,reinterpret_cast<uchar*>(bytes));measured.append(bytes,4);}
        result=ProtectedExecutionTestAccess::process(runtime,measured,ns+i*16'000'000,utc,mono+i*16);
        scheduled|=result.feedback.size()==36 && result.feedback[5]==3;
    }
    check(scheduled,"authorized native runtime creates a bounded action from measured calibrated trajectory");
    result=ProtectedExecutionTestAccess::process(runtime,packet,ns+16'000'000,utc+120,mono+1000);
    check(result.feedback.isEmpty() && !runtime.running() && !runtime.configured(),"UTC expiry clears native state and emits no controller command");
    check(!runtime.renew(token(authority,device.id(),hash,utc,utc+240),utc+120,mono+1000).isEmpty(),"renewal cannot resurrect expired session");
    check(runtime.start(packagePath,grant,utc,mono).isEmpty(),"explicit new session accepts valid authorization");
    auto previewSettings=settings;previewSettings.remove("swing_contact_profile");
    check(!runtime.configure(previewSettings).isEmpty() && !runtime.configured(),"missing calibration cannot arm licensed runtime");
    result=ProtectedExecutionTestAccess::process(runtime,packet,ns,utc,mono);
    check(result.feedback.size()==36 && result.feedback[5]==0,"missing calibration still permits neutral tracking preview");
    check(runtime.configure(settings).isEmpty(),"new session requires configuration");
    result=ProtectedExecutionTestAccess::process(runtime,packet,ns,utc-60,mono+120000);
    check(result.feedback.isEmpty() && !runtime.running(),"wall-clock rollback cannot extend monotonic lease");
    check(runtime.start(packagePath,grant,utc,mono).isEmpty() && runtime.configure(settings).isEmpty(),"authorized reset for malformed IPC test");
    result=ProtectedExecutionTestAccess::process(runtime,QByteArray("APSW").append(QByteArray(32,0)),ns,utc,mono);
    check(result.feedback.isEmpty() && !runtime.configured(),"precomputed Python swing packet cannot bypass native decision logic");
    result=ProtectedExecutionTestAccess::process(runtime,packet,ns+16'000'000,utc,mono+16);
    check(runtime.configured() && result.feedback.size()==36 && result.feedback[5]==0,
        "fresh measurements recover saved configuration after rejected IPC without arming output");
    for(int i=1;i<=21;++i){
        const double t=(i*16-450)/300.,depth=1-t,r=12/depth,x=900+20*t/depth,y=650+(-40*t+100*t*t)/depth;
        auto measured=packet;measured[6]=1;
        for(float value:{float(x-r),float(y-r),float(x+r),float(y+r),.9f}){quint32 bits;std::memcpy(&bits,&value,4);char bytes[4];qToBigEndian(bits,reinterpret_cast<uchar*>(bytes));measured.append(bytes,4);}
        result=ProtectedExecutionTestAccess::process(runtime,measured,ns+(i+1)*16'000'000,utc,mono+(i+1)*16);
        check(result.feedback.size()==36 && result.feedback[5]==0,"recovered trajectory never resumes swing or PCI until explicit enablement");
    }
    result=ProtectedExecutionTestAccess::process(runtime,{},ns,utc,mono);
    check(result.feedback.isEmpty() && !runtime.configured(),"empty startup feedback pauses native output");
    auto wrongModel=packet;wrongModel[12]^=1;
    result=ProtectedExecutionTestAccess::process(runtime,wrongModel,ns,utc,mono);
    check(result.feedback.isEmpty() && !runtime.configured(),"another detector model cannot recover saved configuration");
    auto notReady=packet;notReady[5]=1;
    result=ProtectedExecutionTestAccess::process(runtime,notReady,ns,utc,mono);
    check(result.feedback.isEmpty() && !runtime.configured(),"loading detector cannot recover configuration prematurely");
    result=ProtectedExecutionTestAccess::process(runtime,packet,ns,utc+120,mono+1000);
    check(result.feedback.isEmpty() && !runtime.running(),"frame recovery never revives an expired lease");
    check(runtime.start(packagePath,grant,utc,mono).isEmpty(),"explicit authorization after recovery expiry");
    check(!runtime.configure(previewSettings).isEmpty(),"preview remains uncalibrated before frame recovery");
    ProtectedExecutionTestAccess::process(runtime,{},ns,utc,mono);
    result=ProtectedExecutionTestAccess::process(runtime,packet,ns,utc,mono);
    check(!runtime.configured() && result.feedback.size()==36 && result.feedback[5]==0,"frame recovery cannot invent missing calibration");
    check(runtime.configure(settings).isEmpty(),"explicit reconfiguration after invalid packet");
    runtime.stop();check(runtime.process(packet,1920,1080,ns).feedback.isEmpty(),"direct process after stop is denied");
    check(runtime.stepPinpoint({}).packet.isEmpty(),"Pinpoint direct entry denies output without a lease");
    check(runtime.start(packagePath,grant,utc,mono).isEmpty(),"licensed Pinpoint session starts with same MLB identity");
    check(runtime.configure(pinpointSettings()).isEmpty(),"cue-based pitching needs a practice profile, not a ball detector");
    check(runtime.process(packet,1920,1080,ns).feedback.isEmpty(),"pitching and Auto Swing cannot execute together");
    const auto pitchNow=apollo::cv::WorkerHost::monotonicNs();runtime.observePinpoint(pinpointFrame(),pitchNow,1);
    auto pitching=runtime.stepPinpoint({pitchNow,true,true,false});check(pitching.packet.size()==28&&pitching.packet[5]==0,"licensed direct pitching starts neutral");
    runtime.stop();check(runtime.stepPinpoint({pitchNow,true,true,true}).packet.isEmpty(),"revocation/stop denies direct pitching output");
    check(runtime.start(packagePath,grant,utc,mono).isEmpty()&&runtime.configure(pinpointSettings()).isEmpty(),"explicit fresh authorization can configure pitching");
    ProtectedExecutionTestAccess::process(runtime,packet,ns,utc+120,mono+120000);
    check(runtime.stepPinpoint({pitchNow,true,true,true}).packet.isEmpty(),"expired lease cannot be resurrected through pitching entry");
    const QJsonObject assisted{{"assisted_pitch",QJsonObject{{"drawingScale",1.2},{"releaseOffsetMs",-50}}}};
    check(runtime.stepAssistedPitch({}).step.output.packet.isEmpty(),"assisted direct entry denies expired lease");
    check(runtime.start(packagePath,grant,utc,mono).isEmpty()&&runtime.configure(assisted).isEmpty(),"matching Auto Swing lease configures assisted mode without a model");
    check(runtime.process(packet,1920,1080,ns).feedback.isEmpty(),"swing output excluded during assisted pitching");
    runtime.stopAssistedPitch();check(!runtime.configured()&&runtime.stepAssistedPitch({}).step.output.packet.isEmpty(),"stop revokes assisted configuration immediately");
    check(runtime.configure(assisted).isEmpty(),"deliberate fresh configure after stop");
    ProtectedExecutionTestAccess::process(runtime,packet,ns,utc+120,mono+120000);
    check(runtime.stepAssistedPitch({}).step.output.packet.isEmpty()&&!runtime.running(),"expired license cannot issue assisted output");
    check(!runtime.observeAssistedPitch({}).isEmpty(),"reader cannot revive expired license");
    auto wrong=signedPackage(authority,"other implementation");write(packagePath,wrong);
    const auto wrongHash=QString::fromLatin1(QCryptographicHash::hash(wrong,QCryptographicHash::Sha256).toHex());
    check(runtime.start(packagePath,token(authority,device.id(),wrongHash,utc,utc+120),utc,mono)=="native_engine_package_mismatch","valid lease and signature for different implementation still rejected");
    check(device.deleteTestKey() && authority.deleteTestKey() && other.deleteTestKey(),"throwaway keys removed");
    std::cout<<"Native MLB authorization: "<<checks<<" checks passed.\n";
}
