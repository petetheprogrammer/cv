#include "licensing/protected_package.h"
#include "licensing/menu_lease.h"
#include "cv/worker_host.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QFile>
#include <QTemporaryDir>
#include <QUuid>
#include <QtEndian>
#include <cstdlib>
#include <iostream>
#include <cstring>
#include <limits>
namespace apollo::licensing {
struct ProtectedExecutionTestAccess {
    static void key(ProtectedExecution& r,const QString& name){r.keyName_=name;}
    static mlb::Output process(ProtectedExecution& r,const QByteArray& p,qint64 ns,qint64 utc,qint64 mono,const cv::ControllerInput& input={},qint64 age=12'000'000){return r.processAt(p,1920,1080,ns,ns+age,utc,mono,input);}
};
}
using namespace apollo::licensing;
namespace {
int checks=0;
void check(bool value,const char* why){++checks;if(!value){std::cerr<<why<<'\n';std::exit(1);}}
void write(const QString& path,const QByteArray& bytes){QFile f(path);check(f.open(QIODevice::WriteOnly) && f.write(bytes)==bytes.size(),"write isolated fixture");}
QByteArray digest(const QByteArray& value){return QCryptographicHash::hash(value,QCryptographicHash::Sha256);}
QByteArray package(DeviceKey& key,const QString& product,const QByteArray& payload){
    const auto manifest=QJsonDocument(QJsonObject{{"schema",1},{"product",product},{"packageId",product+".native"},{"version","local-test"},{"runtime","apollo-native-v1"},
        {"payloadSha256",QString::fromLatin1(digest(payload).toHex())},{"payloadBytes",payload.size()}}).toJson(QJsonDocument::Compact);
    QByteArray result=QByteArray::fromHex("41504b473100");char size[4];qToBigEndian<quint32>(manifest.size(),reinterpret_cast<uchar*>(size));result.append(size,4);
    return result+manifest+key.sign("apollo-package-v1\n"+manifest)+payload;
}
QByteArray token(DeviceKey& authority,const QString& product,const QString& deviceKey,const QString& hash,qint64 now,qint64 expiry,bool menu=false,const QString& nonce={}){
    const auto encode=[](const QByteArray& b){return b.toBase64(QByteArray::Base64UrlEncoding|QByteArray::OmitTrailingEquals);};
    const auto header=encode(QJsonDocument(QJsonObject{{"alg","ES256"},{"typ",menu?"apollo-menu+jwt":"apollo-lease+jwt"}}).toJson(QJsonDocument::Compact));
    const auto body=encode(QJsonDocument(QJsonObject{{"iss","https://paid-test/"},{"aud",menu?"apollo-settings":"apollo-worker"},{"product",product},{"device","registered-device"},
        {"device_key",deviceKey},{"package_sha256",hash},{"iat",now},{"nbf",now},{"exp",expiry},{"nonce",nonce},{"sub",nonce},{"jti",nonce}}).toJson(QJsonDocument::Compact));
    const auto bytes=header+'.'+body;return bytes+'.'+encode(authority.sign(bytes));
}
QByteArray raw(const QString& product,const QByteArray& hash,std::initializer_list<float> values){
    QByteArray p(product=="aim-engine"?"APAD":"APGD",4);p.append(char(1));p.append(char(1));p.append(char(0));p.append(char(values.size()?1:0));p+=QByteArray::fromHex("00000001");p+=hash;
    for(auto value:values){quint32 bits;std::memcpy(&bits,&value,4);char bytes[4];qToBigEndian(bits,reinterpret_cast<uchar*>(bytes));p.append(bytes,4);}return p;
}
bool neutral(const QByteArray& p,const QString& product){return p.size()==(product=="aim-engine"?32:24)&&p[5]==0;}
}
int main(int argc,char** argv){
    QCoreApplication app(argc,argv);QTemporaryDir temp;check(temp.isValid(),"isolated directory");
    const auto name="Apollo.AutomatedTest.PaidProducts."+QUuid::createUuid().toString(QUuid::WithoutBraces);
    DeviceKey device,authority,other;check(device.open(name,true),"throwaway device key");check(authority.open(name+".authority",true),"throwaway authority");check(other.open(name+".other",true),"other device key");
    const auto utc=QDateTime::currentSecsSinceEpoch(),mono=static_cast<qint64>(apollo::cv::WorkerHost::monotonicMs());
    const auto modelPath=temp.filePath("fixture-model.json");const QByteArray model("{\"test\":true}");write(modelPath,model);
    for(const QString product:{"aim-engine","auto-green"}){
        const auto bytes=package(authority,product,ProtectedExecution::nativeDescriptor(product));const auto path=temp.filePath(product+".apkg");write(path,bytes);
        const auto hash=QString::fromLatin1(digest(bytes).toHex());const auto grant=token(authority,product,device.id(),hash,utc,utc+120);
        ProtectedExecution runtime({authority.publicSpki(),authority.publicSpki(),"https://paid-test/","registered-device",device.id(),product});
        ProtectedExecutionTestAccess::key(runtime,name);
        check(!runtime.start(path,{},utc,mono).isEmpty(),"package cannot authorize itself");
        for(const QString wrong:{"auto-swing","aim-engine","auto-green"})if(wrong!=product)
            check(!runtime.start(path,token(authority,wrong,device.id(),hash,utc,utc+120),utc,mono).isEmpty(),"other product's signed lease rejected");
        const auto nonce=QUuid::createUuid().toString(QUuid::WithoutBraces);
        const auto menuToken=token(authority,product,device.id(),hash,utc,utc+120,true,nonce);MenuLease menu;
        check(menu.accept(menuToken,authority.publicSpki(),"https://paid-test/","registered-device",device.id(),nonce,utc,mono,product),"own-product menu accepted");
        check(!menu.accept(menuToken,authority.publicSpki(),"https://paid-test/","registered-device",device.id(),nonce,utc,mono,"auto-swing"),"menu cannot cross products");
        check(!runtime.start(path,menuToken,utc,mono).isEmpty(),"menu token cannot execute");
        ProtectedExecutionTestAccess::key(runtime,name+".other");
        check(runtime.start(path,grant,utc,mono)=="native_device_key_mismatch","lease copied to other PC rejected");
        ProtectedExecutionTestAccess::key(runtime,name);
        check(runtime.start(path,grant,utc,mono).isEmpty()&&runtime.running()&&!runtime.configured(),"valid package lease and device start disarmed");
        QJsonObject settings;QByteArray modelHash(32,0);
        if(product=="aim-engine"){settings["aim_model"]=modelPath;modelHash=digest(model);}
        check(runtime.configure(settings).isEmpty()&&runtime.configured(),"native engine configured");
        auto measurement=product=="aim-engine"?raw(product,modelHash,{1000,450,1100,650,.9f,0}):raw(product,modelHash,{200,100,20,250,300,100,350,1});
        qint64 ns=1'000'000'000;
        auto result=ProtectedExecutionTestAccess::process(runtime,measurement,ns,utc,mono);
        check(neutral(result.feedback,product),"first frame always neutral handshake");
        result=ProtectedExecutionTestAccess::process(runtime,measurement,ns+=16'000'000,utc,mono);
        check(product=="aim-engine"?result.feedback[5]!=0:neutral(result.feedback,product),"aim tracks; meter without physical hold stays neutral");
        // Inputs supplied by Python are measurements, never ready-made commands.
        const auto command=result.feedback;
        result=ProtectedExecutionTestAccess::process(runtime,command,ns+=16'000'000,utc,mono);
        check(neutral(result.feedback,product),"precomputed output packet rejected");
        auto wrong=measurement;wrong[12]^=1;
        check(neutral(ProtectedExecutionTestAccess::process(runtime,wrong,ns+=16'000'000,utc,mono).feedback,product),"wrong model hash neutralized");
        wrong=measurement;wrong[11]=2;
        check(neutral(ProtectedExecutionTestAccess::process(runtime,wrong,ns+=16'000'000,utc,mono).feedback,product),"wrong revision neutralized");
        wrong=measurement;wrong[5]=3;
        check(neutral(ProtectedExecutionTestAccess::process(runtime,wrong,ns+=16'000'000,utc,mono).feedback,product),"overflow neutralized");
        wrong=measurement;wrong[44]=char(0x7f);wrong[45]=char(0xc0);wrong[46]=wrong[47]=0;
        check(neutral(ProtectedExecutionTestAccess::process(runtime,wrong,ns+=16'000'000,utc,mono).feedback,product),"NaN measurement neutralized");
        check(neutral(ProtectedExecutionTestAccess::process(runtime,measurement,ns+=16'000'000,utc,mono,{},80'000'000).feedback,product),"stale measurement neutralized");
        if(product=="auto-green"){
            bool scheduled=false;apollo::cv::ControllerInput held{quint64(ns),quint64(ns),1,true,true};
            for(int i=0;i<24;++i){ns+=16'000'000;held.receivedNs=ns;auto p=raw(product,modelHash,{200,100,20,250,float(300-i*10),100,350,1});
                result=ProtectedExecutionTestAccess::process(runtime,p,ns,utc,mono,held);scheduled|=result.feedback.size()==24&&result.feedback[5]==3;}
            check(scheduled,"physical hold and rising meter schedule release");
            held.connected=false;held.receivedNs=ns+16'000'000;
            check(neutral(ProtectedExecutionTestAccess::process(runtime,measurement,ns+=16'000'000,utc,mono,held).feedback,product),"disconnect cancels meter decision");
            QJsonObject capSettings{{"target","green_cap"},{"release_percent",40},{"delay_ms",0}};
            check(runtime.configure(capSettings).isEmpty(),"same matching license configures measured cap progress");
            check(neutral(ProtectedExecutionTestAccess::process(runtime,measurement,ns+=16'000'000,utc,mono).feedback,product),
                "cap progress cannot release without a physical hold");
            held={quint64(ns),quint64(ns),2,true,true};scheduled=false;
            for(int i=0;i<12;++i){ns+=16'000'000;held.receivedNs=ns;
                const auto p=raw(product,modelHash,{200,100,20,250,float(330-i*10),100,350,1});
                result=ProtectedExecutionTestAccess::process(runtime,p,ns,utc,mono,held);
                scheduled|=result.feedback.size()==24&&result.feedback[5]==3;
            }
            check(scheduled,"licensed cap progress schedules through the existing native physical-hold boundary");
        }
        result=ProtectedExecutionTestAccess::process(runtime,measurement,ns+16'000'000,utc+120,mono+1000);
        check(result.feedback.isEmpty()&&!runtime.running()&&!runtime.configured(),"expiry stops all output and clears state");
        check(!runtime.renew(token(authority,product,device.id(),hash,utc,utc+240),utc+120,mono+1000).isEmpty(),"renew cannot resurrect expired session");
        check(runtime.start(path,grant,utc,mono).isEmpty()&&runtime.configure(settings).isEmpty(),"new authorization explicitly starts a new session");
        check(ProtectedExecutionTestAccess::process(runtime,measurement,ns,utc-60,mono+120000).feedback.isEmpty(),"clock rollback cannot prolong paid output");
        check(runtime.start(path,grant,utc,mono).isEmpty()&&runtime.configure(settings).isEmpty(),"new session before revocation");
        check(!runtime.renew(token(authority,"auto-swing",device.id(),hash,utc,utc+240),utc,mono).isEmpty()&&!runtime.running(),"wrong-product renewal terminates execution");
        runtime.stop();check(runtime.process(measurement,1920,1080,ns).feedback.isEmpty(),"direct process after stop denied");
        auto tampered=bytes;tampered[tampered.size()-1]^=1;write(path,tampered);
        check(!runtime.start(path,grant,utc,mono).isEmpty(),"tampered native package rejected");
    }
    check(device.deleteTestKey()&&authority.deleteTestKey()&&other.deleteTestKey(),"throwaway keys removed");
    std::cout<<"Paid product runtime: "<<checks<<" checks passed.\n";
}
