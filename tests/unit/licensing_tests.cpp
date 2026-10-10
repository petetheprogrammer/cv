#include "licensing/device_key.h"
#include "licensing/lease.h"
#include "licensing/access_policy.h"
#include "licensing/account_client.h"
#include "licensing/protected_package.h"
#include "cv/worker_host.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QTemporaryDir>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QUuid>
#include <QtEndian>
#include <QProcess>
#include <iostream>
#include <cstdlib>
using namespace apollo::licensing;
int checks=0;
void check(bool value,const char* why){++checks;if(!value){std::cerr<<why<<'\n';std::exit(1);}}
int main(int argc,char** argv){
    QCoreApplication app(argc,argv);
    {QTemporaryDir settings;check(settings.isValid(),"isolated account settings");AccountClient account(settings.path());
    account.redeemKey("SV-private-test-not-a-real-key");
    check(account.status().startsWith("Sign in first"),"redemption requires sign-in before any network operation");
    check(!account.executionAllowed(),"redemption cannot become a local execution bypass");
    account.requestSwingMenu();check(!account.swingMenuAllowed(),"signed-out menu access denied before network IO");
    qputenv("APOLLO_DEVELOPMENT","1");account.requestSwingMenu();
    check(!account.swingMenuAllowed(),"environment development flag cannot bypass menu authentication");qunsetenv("APOLLO_DEVELOPMENT");
    QFile ini(settings.path()+"/account.ini");if(ini.open(QIODevice::ReadOnly))check(!ini.readAll().contains("private-test"),"redemption key is not persisted in settings");}
    if(app.arguments().size()==3 && app.arguments()[1]=="--contract"){
        QFile file(app.arguments()[2]);check(file.open(QIODevice::ReadOnly),"open server-generated lease contract");
        const auto fixture=QJsonDocument::fromJson(file.readAll()).object();Lease contract;
        const auto pub=QByteArray::fromBase64(fixture["spki"].toString().toLatin1());
        check(contract.accept(fixture["token"].toString().toLatin1(),pub,fixture["issuer"].toString(),fixture["device"].toString(),fixture["deviceKey"].toString(),fixture["hash"].toString(),fixture["utc"].toInteger(),5000),"ASP.NET signed lease verifies using Windows CNG");
        check(!contract.accept(fixture["token"].toString().toLatin1(),pub,fixture["issuer"].toString(),"copied-device",fixture["deviceKey"].toString(),fixture["hash"].toString(),fixture["utc"].toInteger(),5000),"cross-device server lease rejected");
        QFile menuFile(QFileInfo(file).dir().filePath("menu-contract.json"));
        check(menuFile.open(QIODevice::ReadOnly),"server-generated menu contract is mandatory");
        const auto menu=QJsonDocument::fromJson(menuFile.readAll()).object();MenuLease menuLease;
        const auto token=menu["token"].toString().toLatin1(),menuPub=QByteArray::fromBase64(menu["spki"].toString().toLatin1());
        const auto accept=[&](const QByteArray& value,const QString& device,const QString& nonce){return menuLease.accept(value,menuPub,menu["issuer"].toString(),device,menu["deviceKey"].toString(),nonce,menu["utc"].toInteger(),5000);};
        check(accept(token,menu["device"].toString(),menu["nonce"].toString()),"real ASP.NET menu signature verifies using Windows CNG");
        check(!accept(token,"copied-device",menu["nonce"].toString()),"server menu rejects copied device");
        check(!accept(token,menu["device"].toString(),QUuid::createUuid().toString(QUuid::WithoutBraces)),"server menu rejects replay into another request");
        check(!contract.accept(token,menuPub,menu["issuer"].toString(),menu["device"].toString(),menu["deviceKey"].toString(),fixture["hash"].toString(),menu["utc"].toInteger(),5000),"menu token cannot authorize execution");
        check(!accept(fixture["token"].toString().toLatin1(),menu["device"].toString(),menu["nonce"].toString()),"run token cannot substitute for a menu response");
        std::cout<<"Desktop/backend contract: "<<checks<<" passed.\n";return 0;
    }
    const auto name="Apollo.AutomatedTest."+QUuid::createUuid().toString(QUuid::WithoutBraces);
    DeviceKey key;check(key.open(name,true),"protected software key creation");
    check(!key.exportable(),"private export forbidden");check(key.protection()=="software","fallback reported honestly");
    const auto publicKey=key.publicSpki();const auto id=key.id();check(publicKey.size()==91 && id.size()==64,"SPKI and device ID");
    const auto signature=key.sign("challenge");check(DeviceKey::verify(publicKey,"challenge",signature),"proof signature verifies");
    check(!DeviceKey::verify(publicKey,"tamper",signature),"proof tamper rejected");
    {DeviceKey reopened;check(reopened.open(name,true) && reopened.id()==id,"identity persists independent of RAM/GPU/driver/IP");}
    QString hash(64,'a');
    const auto token=[&](qint64 issued,qint64 expiry,const QString& device){
        auto encode=[](const QByteArray& b){return b.toBase64(QByteArray::Base64UrlEncoding|QByteArray::OmitTrailingEquals);};
        const auto head=encode(QJsonDocument(QJsonObject{{"alg","ES256"},{"typ","apollo-lease+jwt"}}).toJson(QJsonDocument::Compact));
        const auto body=encode(QJsonDocument(QJsonObject{{"iss","https://test/"},{"aud","apollo-worker"},{"device",device},{"device_key",id},
            {"product","auto-swing"},{"package_sha256",hash},{"iat",issued},{"nbf",issued},{"exp",expiry}}).toJson(QJsonDocument::Compact));
        const auto value=head+'.'+body;return value+'.'+encode(key.sign(value));
    };
    Lease lease;
    const auto menuNonce=QUuid::createUuid().toString(QUuid::WithoutBraces);
    const auto menuToken=[&](qint64 exp,QString aud="apollo-settings",QString product="auto-swing"){
        const auto encode=[](const QByteArray& b){return b.toBase64(QByteArray::Base64UrlEncoding|QByteArray::OmitTrailingEquals);};
        const auto head=encode(QJsonDocument(QJsonObject{{"alg","ES256"},{"typ","apollo-menu+jwt"}}).toJson(QJsonDocument::Compact));
        const auto body=encode(QJsonDocument(QJsonObject{{"iss","https://test/"},{"aud",aud},{"device","device"},{"device_key",id},
            {"product",product},{"nonce",menuNonce},{"sub",menuNonce},{"jti",menuNonce},{"iat",1000},{"nbf",1000},{"exp",exp}}).toJson(QJsonDocument::Compact));
        const auto bytes=head+'.'+body;return bytes+'.'+encode(key.sign(bytes));
    };
    MenuLease menu;
    const auto acceptMenu=[&](const QByteArray& value,const QString& nonce=QString{}){return menu.accept(value,publicKey,"https://test/","device",id,nonce.isEmpty()?menuNonce:nonce,1000,5000);};
    check(acceptMenu(menuToken(1300)),"valid menu capability");
    check(menu.valid(1100,105000),"outage retains remaining menu permission");
    check(!menu.valid(1300,6000),"menu UTC expiry");
    check(!menu.valid(900,305000),"clock rollback cannot extend menu access");
    check(!acceptMenu(menuToken(1301)),"menu lifetime is bounded");
    check(!acceptMenu(menuToken(999)),"expired menu rejected");
    check(!acceptMenu(menuToken(1300),QUuid::createUuid().toString(QUuid::WithoutBraces)),"menu request replay rejected");
    check(!acceptMenu(menuToken(1300,"apollo-worker")),"wrong menu audience rejected");
    check(!acceptMenu(menuToken(1300,"apollo-settings","other")),"wrong menu product rejected");
    check(!acceptMenu(menuToken(1300).chopped(10)),"invalid signature rejected");
    check(!acceptMenu(menuToken(1300).split('.')[0]+'.'+menuToken(1300).split('.')[1]+'.'),"missing menu signature rejected");
    menu.clear();check(!menu.valid(1001,5001),"logout clears menu permission");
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
    host.authorizeScript={};config.executionKind=apollo::cv::ExecutionKind::ProtectedPackage;
    check(!host.start(config),"direct protected launch cannot fall back to optional Python authorization");
    check(!host.setVision("renamed.py",{},apollo::cv::ExecutionKind::ProtectedPackage),"live protected selection never enters Python IPC");
    check(!invalidatesLease(403,"profile_acceptance_required"),"withdrawal preserves existing lease deadline");
    check(invalidatesLease(403,"inactive_device") && invalidatesLease(401,""),"other authorization rejection remains fail-closed");
    check(!invalidatesLease(0,"") && !invalidatesLease(503,"") && !invalidatesLease(429,"profile_daily_limit"),"outage/telemetry failures are not withdrawal");
    check(profileSharingAllowed(true,"apollo-profile/2",false),"accepted current policy needs no second consent");
    check(!profileSharingAllowed(true,"apollo-profile/1",false),"old policy cannot enable collection");
    check(!profileSharingAllowed(true,"",false),"missing server policy cannot enable collection");
    check(!profileSharingAllowed(false,"apollo-profile/2",false),"server withdrawal stops collection");
    check(!profileSharingAllowed(true,"apollo-profile/2",true),"sign-in cannot silently undo local withdrawal");
    const QByteArray payload("native-engine-test-fixture-not-executable");
    const auto package=[&](QString runtime="apollo-native-v1",QString product="auto-swing"){
        const auto body=QJsonDocument(QJsonObject{{"schema",1},{"product",product},{"packageId","auto-swing.test"},{"version","test-1"},
            {"runtime",runtime},{"payloadSha256",QString::fromLatin1(QCryptographicHash::hash(payload,QCryptographicHash::Sha256).toHex())},{"payloadBytes",payload.size()}}).toJson(QJsonDocument::Compact);
        QByteArray bytes=QByteArray::fromHex("41504b473100");char length[4];qToBigEndian<quint32>(body.size(),reinterpret_cast<uchar*>(length));bytes.append(length,4);
        return bytes+body+key.sign("apollo-package-v1\n"+body)+payload;
    };
    auto bytes=package();const auto verified=ProtectedPackage::verify(bytes,publicKey,"auto-swing");
    check(verified.package.has_value() && verified.package->product()=="auto-swing" && verified.package->id()=="auto-swing.test","signed explicit product/package identity");
    check(!ProtectedPackage::verify(bytes,{},"auto-swing").package,"missing publisher authority fails");
    auto changed=bytes;changed[20]^=1;check(!ProtectedPackage::verify(changed,publicKey,"auto-swing").package,"modified manifest signature fails");
    changed=bytes;changed[changed.size()-1]^=1;check(ProtectedPackage::verify(changed,publicKey,"auto-swing").error=="package_integrity_failed","modified native payload fails integrity");
    changed=bytes;changed.remove(changed.size()-payload.size()-64,64);check(!ProtectedPackage::verify(changed,publicKey,"auto-swing").package,"missing package signature fails");
    check(ProtectedPackage::verify(package("python"),publicKey,"auto-swing").error=="editable_commercial_runtime_forbidden","even signed editable commercial Python is forbidden");
    check(!ProtectedPackage::verify(package("apollo-native-v1","custom"),publicKey,"auto-swing").package,"signed wrong product fails");
    QTemporaryDir directory;check(directory.isValid(),"isolated commercial package fixture");
    const auto renamed=directory.filePath("renamed-and-custom-looking.py");
    const auto write=[&](const QByteArray& data){QFile f(renamed);check(f.open(QIODevice::WriteOnly|QIODevice::Truncate) && f.write(data)==data.size(),"write package fixture");};write(bytes);
    check(ProtectedPackage::inspect(renamed,publicKey,"auto-swing").package->sha256()==verified.package->sha256(),"renaming package does not change identity or entitlement");
    ProtectedExecution boundary({publicKey,publicKey,"https://test/","device",id});
    check(boundary.start(renamed,{},1000,5000)=="paid_access_required_or_expired" && !boundary.running(),"direct launch without entitlement denied");
    hash=verified.package->sha256();const auto grant=token(1000,1100,"device");
    check(boundary.start(renamed,grant,1100,5000)=="paid_access_required_or_expired","expired access denied at native boundary");
    check(boundary.start(renamed,grant,1000,5000)=="native_engine_package_mismatch" && !boundary.running(),"valid signature and lease cannot authorize a different native implementation");
    check(boundary.switchPackage(renamed,{},1000,5000)=="paid_access_required_or_expired","live switch rechecks entitlement");
    write(changed);check(!boundary.switchPackage(renamed,grant,1000,5000).isEmpty() && !boundary.running(),"modified package cannot fall back to custom execution");write(bytes);
    qputenv("APOLLO_DEVELOPMENT","1");
    check(boundary.start(renamed,{},1000,5000)=="paid_access_required_or_expired","environment cannot bypass release entitlement");
    QProcess direct;direct.start(QCoreApplication::applicationDirPath()+"/apollo_protected_worker.exe",{"--package",renamed});
    check(direct.waitForFinished(10000) && direct.exitCode()!=0,"direct protected executable fails closed without a lease");
    qunsetenv("APOLLO_DEVELOPMENT");qputenv("APOLLO_TEST_NO_HARDWARE","1");
    check(ProtectedExecution::engineAvailable(),"compiled calibrated engine is present; this is not release-readiness proof");
    check(key.deleteTestKey(),"test key cleaned up");std::cout<<"Licensing: "<<checks<<" checks passed; TPM provisioning intentionally not exercised.\n";
}
