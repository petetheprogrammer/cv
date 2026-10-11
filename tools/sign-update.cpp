#include "updates/release.h"
#include "licensing/device_key.h"
#include <QCoreApplication>
#include <QCommandLineParser>
#include <QCryptographicHash>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonArray>
#include <QSaveFile>
#include <iostream>
using namespace apollo;
int main(int argc,char** argv){
    QCoreApplication app(argc,argv);QCommandLineParser p;p.addHelpOption();
    for(const auto& name:{"key","package","version","url","sequence","notes","out"})p.addOption({name,name,"value"});
    p.addOption({"channel","Release channel (stable, staging or beta)","value","stable"});
    p.addOption({"verify-manifest","Verify an existing manifest and package without opening a private key.","path"});
    p.addOption({"public-spki","Pinned public verification key for --verify-manifest.","base64"});
    p.addOption({"public-key","Print the public key only (creates the named nonexportable Windows signing key if absent)."});
    p.addOption({"local-test","Allow file:// package URL for an isolated local test only."});
    p.addOption({"delete-test-key","Delete an explicitly named automated-test key."});p.process(app);
    auto fail=[](const QString& why){std::cerr<<why.toStdString()<<'\n';return 1;};
    const auto name=p.value("key");const bool test=name.startsWith("Apollo.AutomatedTest.");
    const auto channel=p.value("channel");
    if(channel!="stable"&&channel!="staging"&&channel!="beta")return fail("Unsupported release channel.");
    if(p.isSet("verify-manifest")){
        if(p.isSet("key")||p.isSet("public-key")||p.isSet("local-test")||p.isSet("delete-test-key"))return fail("Verification cannot create/use a private key or local-test trust.");
        QFile manifest(p.value("verify-manifest"));
        if(!manifest.open(QIODevice::ReadOnly)||manifest.size()>16384)return fail("Cannot read bounded signed manifest.");
        updates::Trust trust;trust.spki=QByteArray::fromBase64(p.value("public-spki").toLatin1(),QByteArray::AbortOnBase64DecodingErrors);trust.channel=channel;
        updates::Release release;QString error;
        if(!updates::acceptRelease(manifest.readAll(),trust,QDateTime::currentSecsSinceEpoch(),release,error))return fail(error);
        if(QFileInfo(p.value("package")).fileName()!=release.fileName||!updates::verifyFile(p.value("package"),release,error))return fail("Package does not match the verified manifest.");
        std::cout<<"Manifest signature and package verified.\n";return 0;
    }
    if(!name.startsWith("Apollo.Update.")&&!test)return fail("Use an explicit Apollo.Update.* signing key name.");
    licensing::DeviceKey key;if(!key.open(name,test))return fail("Cannot open the Windows signing key.");
    if(p.isSet("delete-test-key"))return test&&key.deleteTestKey()?0:fail("Only an automated-test key can be deleted.");
    if(p.isSet("public-key")){std::cout<<key.publicSpki().toBase64().constData()<<'\n';return 0;}
    if(p.isSet("local-test")&&!test)return fail("Local fixtures must use an automated-test key.");
    QFile package(p.value("package"));QCryptographicHash h256(QCryptographicHash::Sha256),h1(QCryptographicHash::Sha1);
    if(!package.open(QIODevice::ReadOnly))return fail("Cannot open package.");
    while(!package.atEnd()){const auto bytes=package.read(1024*1024);if(bytes.isEmpty()&&package.error()!=QFileDevice::NoError)return fail("Package read failed.");h256.addData(bytes);h1.addData(bytes);}
    QFile notesFile(p.value("notes"));if(!notesFile.open(QIODevice::ReadOnly))return fail("Provide a JSON array containing one or two release notes.");
    const auto notes=QJsonDocument::fromJson(notesFile.readAll()).array();
    const auto now=QDateTime::currentSecsSinceEpoch();
    const QJsonObject payload{{"schema",1},{"packageId",updates::packageId},{"platform","win-x64"},{"channel",channel},
        {"version",p.value("version")},{"sequence",p.value("sequence").toLongLong()},{"published",now},{"expires",now+14*86400},
        {"notes",notes},{"artifact",QJsonObject{{"fileName",QFileInfo(package).fileName()},{"url",p.value("url")},{"size",package.size()},
            {"sha256",QString::fromLatin1(h256.result().toHex())},{"sha1",QString::fromLatin1(h1.result().toHex())}}}};
    const auto bytes=QJsonDocument(payload).toJson(QJsonDocument::Compact);
    const auto envelope=QJsonDocument(QJsonObject{{"payload",QString::fromLatin1(bytes.toBase64())},
        {"signature",QString::fromLatin1(key.sign(QByteArray(updates::domain)+bytes).toBase64())}}).toJson(QJsonDocument::Compact);
    updates::Trust trust;trust.spki=key.publicSpki();trust.channel=channel;trust.localTest=p.isSet("local-test");updates::Release verified;QString error;
    if(!updates::acceptRelease(envelope,trust,now,verified,error))return fail(error);
    if(QFileInfo::exists(p.value("out")))return fail("Refusing to overwrite an existing signed manifest. Use a new output path and sequence.");
    QSaveFile out(p.value("out"));if(!out.open(QIODevice::WriteOnly)||out.write(envelope)!=envelope.size()||!out.commit())return fail("Cannot save signed manifest.");
    std::cout<<"Signed manifest saved. Public SPKI: "<<key.publicSpki().toBase64().constData()<<'\n';return 0;
}
