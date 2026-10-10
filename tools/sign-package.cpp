#include "licensing/protected_package.h"
#include <QCoreApplication>
#include <QCommandLineParser>
#include <QCryptographicHash>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>
#include <QtEndian>
#include <iostream>
using namespace apollo::licensing;
int main(int argc,char** argv){
    QCoreApplication app(argc,argv);QCommandLineParser p;p.addHelpOption();
    for(const auto& name:{"key","version","out","product","verify","publisher"})p.addOption({name,name,"value"});
    p.addOption({"public-key","Print public SPKI only; create the named nonexportable Windows publisher key if absent."});
    p.addOption({"descriptor","Print this build's public native engine descriptor."});
    p.addOption({"delete-test-key","Delete an explicitly named automated-test key."});p.process(app);
    const auto fail=[](const QString& why){std::cerr<<why.toStdString()<<'\n';return 1;};
    const auto product=p.isSet("product")?p.value("product"):QString("auto-swing");
    if(!paidProduct(product))return fail("Choose auto-swing, aim-engine or auto-green.");
    if(p.isSet("descriptor")){std::cout<<ProtectedExecution::nativeDescriptor(product).constData()<<'\n';return 0;}
    if(p.isSet("verify")){
        const auto pin=QByteArray::fromBase64(p.value("publisher").toLatin1(),QByteArray::AbortOnBase64DecodingErrors);
        const auto checked=ProtectedPackage::inspect(p.value("verify"),pin,product);
        if(!checked.package)return fail(checked.error);
        std::cout<<QJsonDocument(QJsonObject{{"product",checked.package->product()},{"sha256",checked.package->sha256()},{"version",checked.package->version()}}).toJson(QJsonDocument::Compact).constData()<<'\n';return 0;
    }
    const auto name=p.value("key");const bool test=name.startsWith("Apollo.AutomatedTest.");
    if(!name.startsWith("Apollo.Package.") && !test)return fail("Use an explicit Apollo.Package.* publisher key name.");
    DeviceKey key;if(!key.open(name,test))return fail("Could not open the nonexportable Windows publisher key.");
    if(p.isSet("delete-test-key"))return test && key.deleteTestKey()?0:fail("Only automated-test keys can be deleted.");
    if(p.isSet("public-key")){std::cout<<key.publicSpki().toBase64().constData()<<'\n';return 0;}
    const auto payload=ProtectedExecution::nativeDescriptor(product);
    const auto manifest=QJsonDocument(QJsonObject{{"schema",1},{"product",product},{"packageId",product+".native"},{"version",p.value("version")},
        {"runtime","apollo-native-v1"},{"payloadSha256",QString::fromLatin1(QCryptographicHash::hash(payload,QCryptographicHash::Sha256).toHex())},{"payloadBytes",payload.size()}}).toJson(QJsonDocument::Compact);
    QByteArray bytes=QByteArray::fromHex("41504b473100");char length[4];qToBigEndian<quint32>(manifest.size(),reinterpret_cast<uchar*>(length));bytes.append(length,4);
    bytes+=manifest;bytes+=key.sign(QByteArray("apollo-package-v1\n")+manifest);bytes+=payload;
    const auto check=ProtectedPackage::verify(bytes,key.publicSpki(),product);if(!check.package)return fail(check.error);
    if(p.value("out").isEmpty() || QFileInfo::exists(p.value("out")))return fail("Use a new output path; signed packages are never overwritten.");
    QSaveFile output(p.value("out"));if(!output.open(QIODevice::WriteOnly) || output.write(bytes)!=bytes.size() || !output.commit())return fail("Could not save the signed package.");
    std::cout<<QJsonDocument(QJsonObject{{"sha256",check.package->sha256()},{"version",check.package->version()},{"publicSpki",QString::fromLatin1(key.publicSpki().toBase64())},{"bytes",bytes.size()}}).toJson(QJsonDocument::Compact).constData()<<'\n';
    return 0;
}
