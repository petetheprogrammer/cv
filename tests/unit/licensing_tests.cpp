#include "licensing/device_key.h"
#include "licensing/lease.h"
#include "cv/worker_host.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QTemporaryDir>
#include <QFile>
#include <QUuid>
#include <iostream>
#include <cstdlib>
using namespace apollo::licensing;
int checks=0;
void check(bool value,const char* why){++checks;if(!value){std::cerr<<why<<'\n';std::exit(1);}}
int main(int argc,char** argv){
    QCoreApplication app(argc,argv);
    if(app.arguments().size()==3 && app.arguments()[1]=="--contract"){
        QFile file(app.arguments()[2]);check(file.open(QIODevice::ReadOnly),"open server-generated lease contract");
        const auto fixture=QJsonDocument::fromJson(file.readAll()).object();Lease contract;
        const auto pub=QByteArray::fromBase64(fixture["spki"].toString().toLatin1());
        check(contract.accept(fixture["token"].toString().toLatin1(),pub,fixture["issuer"].toString(),fixture["device"].toString(),fixture["deviceKey"].toString(),fixture["hash"].toString(),fixture["utc"].toInteger(),5000),"ASP.NET signed lease verifies using Windows CNG");
        check(!contract.accept(fixture["token"].toString().toLatin1(),pub,fixture["issuer"].toString(),"copied-device",fixture["deviceKey"].toString(),fixture["hash"].toString(),fixture["utc"].toInteger(),5000),"cross-device server lease rejected");
        std::cout<<"Desktop/backend contract: "<<checks<<" passed.\n";return 0;
    }
    const auto name="Apollo.AutomatedTest."+QUuid::createUuid().toString(QUuid::WithoutBraces);
    DeviceKey key;check(key.open(name,true),"protected software key creation");
    check(!key.exportable(),"private export forbidden");check(key.protection()=="software","fallback reported honestly");
    const auto publicKey=key.publicSpki();const auto id=key.id();check(publicKey.size()==91 && id.size()==64,"SPKI and device ID");
    const auto signature=key.sign("challenge");check(DeviceKey::verify(publicKey,"challenge",signature),"proof signature verifies");
    check(!DeviceKey::verify(publicKey,"tamper",signature),"proof tamper rejected");
    {DeviceKey reopened;check(reopened.open(name,true) && reopened.id()==id,"identity persists independent of RAM/GPU/driver/IP");}
    const QString hash(64,'a');
    const auto token=[&](qint64 issued,qint64 expiry,const QString& device){
        auto encode=[](const QByteArray& b){return b.toBase64(QByteArray::Base64UrlEncoding|QByteArray::OmitTrailingEquals);};
        const auto head=encode(QJsonDocument(QJsonObject{{"alg","ES256"},{"typ","apollo-lease+jwt"}}).toJson(QJsonDocument::Compact));
        const auto body=encode(QJsonDocument(QJsonObject{{"iss","https://test/"},{"aud","apollo-worker"},{"device",device},{"device_key",id},
            {"product","auto-swing"},{"package_sha256",hash},{"iat",issued},{"nbf",issued},{"exp",expiry}}).toJson(QJsonDocument::Compact));
        const auto value=head+'.'+body;return value+'.'+encode(key.sign(value));
    };
    Lease lease;
    check(lease.accept(token(1000,1100,"device"),publicKey,"https://test/","device",id,hash,1000,5000),"valid lease");
    check(lease.valid(hash,1050,55000),"outage leaves valid lease intact");
    check(!lease.valid(hash,1100,6000),"UTC expiry");check(!lease.valid(hash,900,105000),"wall clock rollback cannot extend monotonic deadline");
    check(!lease.accept(token(1000,1100,"other"),publicKey,"https://test/","device",id,hash,1000,5000),"copied lease device binding");
    check(!lease.accept(token(1000,2000,"device"),publicKey,"https://test/","device",id,hash,1000,5000),"excessive lease rejected");
    check(!lease.valid(QString(64,'b'),1001,5001),"package binding");lease.clear();check(!lease.valid(hash,1001,5001),"logout revokes local state");
    apollo::cv::WorkerHost host;bool checked=false;
    host.authorizeScript=[&](const QString&){checked=true;return QString("lease expired");};
    apollo::cv::WorkerConfig config;config.scriptPath="paid.py";
    check(!host.start(config)&&checked,"worker start authorization precedes hardware/process startup");
    checked=false;check(!host.setVision("paid.py")&&checked,"live switch authorization precedes command queuing");
    check(key.deleteTestKey(),"test key cleaned up");std::cout<<"Licensing: "<<checks<<" checks passed; TPM provisioning intentionally not exercised.\n";
}
