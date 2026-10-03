#include "protected_package.h"
#include <QCryptographicHash>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QtEndian>
namespace apollo::licensing {
namespace {
constexpr qsizetype maximumPackage=32*1024*1024;
const QByteArray magic=QByteArray::fromHex("41504b473100"); // APKG1 + NUL; not executable Python
QString hash(const QByteArray& data){return QString::fromLatin1(QCryptographicHash::hash(data,QCryptographicHash::Sha256).toHex());}
PackageCheck reject(const char* reason){return {{},QString::fromLatin1(reason)};}
}
PackageCheck ProtectedPackage::inspect(const QString& path,const QByteArray& publisher,const QString& product){
    QFile file(path);
    if(!file.open(QIODevice::ReadOnly) || file.size()>maximumPackage)return reject("package_missing_or_oversized");
    return verify(file.read(maximumPackage+1),publisher,product);
}
PackageCheck ProtectedPackage::verify(const QByteArray& bytes,const QByteArray& publisher,const QString& product){
    if(bytes.size()>maximumPackage || bytes.size()<74 || !bytes.startsWith(magic))return reject("invalid_package_container");
    const auto length=qFromBigEndian<quint32>(reinterpret_cast<const uchar*>(bytes.constData()+6));
    if(length<2 || length>8192 || bytes.size()<10+static_cast<qsizetype>(length)+64)return reject("invalid_package_manifest");
    const auto manifest=bytes.mid(10,length);
    if(publisher.size()!=91 || !DeviceKey::verify(publisher,QByteArray("apollo-package-v1\n")+manifest,bytes.mid(10+length,64)))
        return reject("invalid_package_signature");
    QJsonParseError parse;const auto document=QJsonDocument::fromJson(manifest,&parse);
    if(parse.error!=QJsonParseError::NoError || !document.isObject())return reject("invalid_package_manifest");
    const auto object=document.object();
    // Require the sole canonical representation: duplicate keys/noncanonical JSON
    // cannot produce different identities between publisher and consumer.
    if(QJsonDocument(object).toJson(QJsonDocument::Compact)!=manifest)return reject("noncanonical_package_manifest");
    const QSet<QString> expected{"schema","product","packageId","version","runtime","payloadSha256","payloadBytes"};
    const auto keys=object.keys();if(QSet<QString>(keys.begin(),keys.end())!=expected)return reject("invalid_package_fields");
    const auto payload=bytes.mid(10+length+64);
    if(object["schema"]!=1 || object["product"]!=product || product!="auto-swing" ||
       !QRegularExpression("^[a-z0-9][a-z0-9.-]{2,79}$").match(object["packageId"].toString()).hasMatch() ||
       !QRegularExpression("^[A-Za-z0-9][A-Za-z0-9.+_-]{0,63}$").match(object["version"].toString()).hasMatch())return reject("invalid_package_identity");
    if(object["runtime"]!="apollo-native-v1")return reject("editable_commercial_runtime_forbidden");
    if(payload.isEmpty() || object["payloadBytes"].toInteger(-1)!=payload.size() || object["payloadSha256"]!=hash(payload))return reject("package_integrity_failed");
    VerifiedPackage verified;verified.product_=product;verified.id_=object["packageId"].toString();verified.version_=object["version"].toString();
    verified.sha256_=hash(bytes);verified.payload_=payload;return {std::move(verified),{}};
}
QString ProtectedExecution::start(const QString& path,const QByteArray& token,qint64 utc,qint64 monotonic){
    stop();
    const auto checked=ProtectedPackage::inspect(path,identity_.publisher,"auto-swing");
    if(!checked.package)return checked.error;
    if(!lease_.accept(token,identity_.leaseAuthority,identity_.issuer,identity_.device,identity_.deviceKey,checked.package->sha256(),utc,monotonic))
        return "paid_access_required_or_expired";
    // NEVER execute a verified payload as Python (or load an unimplemented DLL
    // ABI). A real engine must own/recheck this lease at its execution boundary,
    // including direct invocation and per-frame expiry/output cancellation.
    stop();return "commercial_native_engine_unavailable";
}
}
