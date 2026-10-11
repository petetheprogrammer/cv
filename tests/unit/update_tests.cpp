#include "updates/controller.h"
#include "licensing/device_key.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QFile>
#include <QUuid>
#include <QTimer>
#include <iostream>
using namespace apollo;
int checks=0;
void check(bool ok,const char* why){++checks;if(!ok){std::cerr<<why<<'\n';std::exit(1);}}
int main(int argc,char** argv){
    QCoreApplication app(argc,argv);QTemporaryDir temp;check(temp.isValid(),"temporary fixture");
    licensing::DeviceKey key;check(key.open("Apollo.AutomatedTest.Updates."+QUuid::createUuid().toString(QUuid::WithoutBraces),true),"create test signer");
    updates::Trust trust;trust.spki=key.publicSpki();const auto now=QDateTime::currentSecsSinceEpoch();
    const QByteArray content="local-package-fixture";
    QJsonObject artifact{{"fileName","ApolloProject.Apollo-1.2.3-stable-full.nupkg"},{"url","https://updates.example.test/app.nupkg"},
        {"size",content.size()},{"sha256",QString::fromLatin1(QCryptographicHash::hash(content,QCryptographicHash::Sha256).toHex())},
        {"sha1",QString::fromLatin1(QCryptographicHash::hash(content,QCryptographicHash::Sha1).toHex())}};
    QJsonObject obj{{"schema",1},{"packageId",updates::packageId},{"platform","win-x64"},{"channel","stable"},{"version","1.2.3"},
        {"sequence",10},{"published",now-30},{"expires",now+3600},{"notes",QJsonArray{"Cleaner controls","Safer updates"}},{"artifact",artifact}};
    const auto signBytes=[&](const QByteArray& bytes){return QJsonDocument(QJsonObject{{"payload",QString::fromLatin1(bytes.toBase64())},
        {"signature",QString::fromLatin1(key.sign(QByteArray(updates::domain)+bytes).toBase64())}}).toJson(QJsonDocument::Compact);};
    const auto sign=[&](const QJsonObject& o){return signBytes(QJsonDocument(o).toJson(QJsonDocument::Compact));};
    updates::Release r;QString error;const auto valid=sign(obj);
    check(updates::acceptRelease(valid,trust,now,r,error),"signed release accepted");
    check(r.notes.size()==2&&r.version=="1.2.3","release notes preserved");
    check(updates::newerVersion("1.10.0","1.9.9")&&!updates::newerVersion("1.0.0","1.0.0")&&!updates::newerVersion("0.9.9","1.0.0"),"numeric versions; no reinstall/downgrade");
    check(!updates::newerVersion("1.0.0-beta","1.0.0")&&!updates::newerVersion("01.0.0","0.9.9"),"ambiguous version rejected");
    auto tamper=QJsonDocument::fromJson(valid).object();tamper["signature"]=QString::fromLatin1(QByteArray(64,'x').toBase64());
    check(!updates::acceptRelease(QJsonDocument(tamper).toJson(),trust,now,r,error),"forged signature rejected");
    const auto reject=[&](const char* field,const QJsonValue& value,const char* why){auto bad=obj;bad[field]=value;check(!updates::acceptRelease(sign(bad),trust,now,r,error),why);};
    reject("packageId","Other.App","cross-product metadata rejected");reject("channel","beta","cross-channel rejected");reject("platform","linux","platform rejected");
    reject("expires",now,"expired metadata rejected");reject("published",now+3600,"future metadata rejected");reject("expires",now+31*86400LL,"long expiry rejected");
    reject("sequence",0,"invalid sequence rejected");reject("notes",QJsonArray{},"missing notes rejected");reject("notes",QJsonArray{"a","b","c"},"excess notes rejected");
    reject("notes",QJsonArray{QString(201,'x')},"oversized note rejected");
    auto a=artifact;a["fileName"]="../update.exe";reject("artifact",a,"package traversal rejected");
    a=artifact;a["url"]="http://example.test/file";reject("artifact",a,"cleartext package rejected");
    a["url"]="https://user:password@example.test/file";reject("artifact",a,"credentials rejected");
    a=artifact;a["size"]=2147483649LL;reject("artifact",a,"oversize package rejected");
    a=artifact;a["sha256"]="no";reject("artifact",a,"invalid hash rejected");
    auto staging=obj;staging["channel"]="staging";a=artifact;a["fileName"]="ApolloProject.Apollo-1.2.3-staging-full.nupkg";staging["artifact"]=a;
    check(!updates::acceptRelease(sign(staging),trust,now,r,error),"staging feed cannot replace stable");
    auto stagingTrust=trust;stagingTrust.channel="staging";
    check(updates::acceptRelease(sign(staging),stagingTrust,now,r,error),"explicit staging trust accepts staging package");
    check(!updates::acceptRelease(valid,stagingTrust,now,r,error),"stable feed cannot replace staging");
    auto beta=obj;beta["channel"]="beta";a=artifact;a["fileName"]="ApolloProject.Apollo-1.2.3-beta-full.nupkg";beta["artifact"]=a;
    auto betaTrust=trust;betaTrust.channel="beta";
    check(updates::acceptRelease(sign(beta),betaTrust,now,r,error),"explicit beta trust accepts beta package");
    check(!updates::acceptRelease(sign(beta),trust,now,r,error),"beta feed cannot replace stable");
    check(!updates::acceptRelease(valid,betaTrust,now,r,error),"stable feed cannot replace beta");
    check(!updates::acceptRelease(sign(staging),betaTrust,now,r,error),"private staging feed cannot replace beta");
    trust.sequence=11;check(!updates::acceptRelease(valid,trust,now,r,error),"replayed sequence rejected");
    trust.sequence=10;trust.digest=QByteArray(32,'x');check(!updates::acceptRelease(valid,trust,now,r,error),"same-sequence substitution rejected");
    trust.sequence=0;trust.digest.clear();trust.lastUtc=now+4000;check(!updates::acceptRelease(valid,trust,now,r,error),"saved clock high-water rejects expired manifest after clock rollback");trust.lastUtc=0;
    check(!updates::acceptRelease(signBytes(QJsonDocument(obj).toJson()),trust,now,r,error),"noncanonical signed payload rejected");
    check(!updates::acceptRelease(QByteArray(16385,' '),trust,now,r,error),"manifest limit enforced");
    check(updates::acceptRelease(valid,trust,now,r,error),"valid release reusable");
    QFile package(temp.filePath(r.fileName));check(package.open(QIODevice::WriteOnly)&&package.write(content)==content.size(),"write package");package.close();
    check(updates::verifyFile(package.fileName(),r,error),"package verified");
    check(package.open(QIODevice::WriteOnly)&&package.write(QByteArray(content.size(),'x'))==content.size(),"tamper package same size");package.close();
    check(!updates::verifyFile(package.fileName(),r,error),"same-size corruption rejected");
    check(package.open(QIODevice::WriteOnly)&&package.write("x")==1,"truncate package");package.close();
    check(!updates::verifyFile(package.fileName(),r,error),"partial package rejected");
    QFile manifest(temp.filePath("manifest.json"));check(manifest.open(QIODevice::WriteOnly)&&manifest.write(valid)==valid.size(),"write manifest");manifest.close();
    updates::Config config{QUrl::fromLocalFile(manifest.fileName()),key.publicSpki(),"1.0.0","stable",temp.path(),temp.path(),false};
    updates::Controller production(config);check(!production.configured(),"production rejects local file feed");
    config.localTest=true;updates::Controller local(config);check(local.configured(),"explicit fixture accepts local feed");
    int phase=0;
    QObject::connect(&local,&updates::Controller::changed,&app,[&]{
        if(phase==0&&local.state()==updates::Controller::State::Available){phase=1;check(local.release().version=="1.2.3","network manifest checked");local.download();}
        else if(phase==1&&local.state()==updates::Controller::State::Error){check(local.message().contains("development/ZIP"),"uninstalled copy not overwritten");phase=2;app.quit();}
    });
    QTimer::singleShot(0,&local,[&]{local.check();});QTimer::singleShot(10000,&app,[&]{check(false,"async check timeout");});app.exec();check(phase==2,"async update flow complete");
    check(key.deleteTestKey(),"delete throwaway key");std::cout<<checks<<" update checks passed.\n";return 0;
}
