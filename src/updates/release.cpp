#include "release.h"
#include "licensing/device_key.h"
#include <QCryptographicHash>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QVersionNumber>
#include <algorithm>
namespace apollo::updates {
namespace {
bool versionValid(const QString& version) {
    return QRegularExpression("^(0|[1-9][0-9]{0,5})\\.(0|[1-9][0-9]{0,5})\\.(0|[1-9][0-9]{0,5})$").match(version).hasMatch();
}
}
bool newerVersion(const QString& candidate,const QString& current) {
    return versionValid(candidate)&&versionValid(current)&&QVersionNumber::fromString(candidate)>QVersionNumber::fromString(current);
}
bool acceptRelease(const QByteArray& envelope,const Trust& trust,qint64 utc,Release& out,QString& error) {
    auto fail=[&](const char* why){error=QString::fromLatin1(why);return false;};
    if(envelope.size()>16384||trust.spki.size()!=91) return fail("Update trust configuration or manifest is invalid.");
    const auto wrapper=QJsonDocument::fromJson(envelope).object();
    if(wrapper.size()!=2) return fail("Invalid signed update envelope.");
    const auto payload=QByteArray::fromBase64(wrapper["payload"].toString().toLatin1(),QByteArray::AbortOnBase64DecodingErrors);
    const auto signature=QByteArray::fromBase64(wrapper["signature"].toString().toLatin1(),QByteArray::AbortOnBase64DecodingErrors);
    if(!licensing::DeviceKey::verify(trust.spki,QByteArray(domain)+payload,signature)) return fail("The update signature could not be verified.");
    const auto doc=QJsonDocument::fromJson(payload);const auto obj=doc.object();
    if(!doc.isObject()||doc.toJson(QJsonDocument::Compact)!=payload||obj.size()!=10||obj["schema"].toInt()!=1||
       obj["packageId"].toString()!=packageId||obj["platform"].toString()!="win-x64"||obj["channel"].toString()!=trust.channel)
        return fail("This update is not for this Apollo installation.");
    Release r;r.version=obj["version"].toString();r.channel=obj["channel"].toString();
    r.sequence=obj["sequence"].toInteger();r.expires=obj["expires"].toInteger();
    const auto published=obj["published"].toInteger();const auto now=std::max(utc,trust.lastUtc);
    r.digest=QCryptographicHash::hash(payload,QCryptographicHash::Sha256);
    if(!versionValid(r.version)||r.sequence<=0||r.sequence>9007199254740991LL||published<=0||published>now+300||
       r.expires<=now||r.expires<=published||r.expires-published>30*86400LL)
        return fail("Update metadata is expired or invalid. Check the PC clock and try again.");
    if(r.sequence<trust.sequence||(r.sequence==trust.sequence&&!trust.digest.isEmpty()&&r.digest!=trust.digest))
        return fail("An older or conflicting update manifest was rejected.");
    const auto a=obj["artifact"].toObject();r.fileName=a["fileName"].toString();r.url=QUrl(a["url"].toString(),QUrl::StrictMode);
    r.size=a["size"].toInteger();r.sha256=a["sha256"].toString().toLatin1();r.sha1=a["sha1"].toString().toLatin1();
    const QString expected=QString("%1-%2-%3-full.nupkg").arg(packageId,r.version,r.channel);
    if(a.size()!=5||r.fileName!=expected||r.size<=0||r.size>2147483648LL||
       !QRegularExpression("^[a-f0-9]{64}$").match(QString::fromLatin1(r.sha256)).hasMatch()||
       !QRegularExpression("^[a-f0-9]{40}$").match(QString::fromLatin1(r.sha1)).hasMatch()||!r.url.isValid()||
       !r.url.userInfo().isEmpty()||r.url.hasFragment()||
       !(r.url.scheme()=="https"&&!r.url.host().isEmpty() || trust.localTest&&r.url.isLocalFile()&&r.url.host().isEmpty()))
        return fail("The update package address, size or checksum is invalid.");
    const auto notes=obj["notes"].toArray();
    if(notes.isEmpty()||notes.size()>2) return fail("Updates must contain one or two release notes.");
    for(const auto note:notes) {
        const auto s=note.toString();if(s.trimmed().isEmpty()||s.size()>200||s.contains('\n')||s.contains('\r'))return fail("Invalid release notes.");
        r.notes<<s;
    }
    out=r;error.clear();return true;
}
QJsonObject Release::asset() const {
    return {{"PackageId",packageId},{"Version",version},{"Type","Full"},{"FileName",fileName},
            {"SHA1",QString::fromLatin1(sha1)},{"SHA256",QString::fromLatin1(sha256)},
            {"Size",size},{"NotesMarkdown",notes.join("\n")},{"NotesHTML",""}};
}
bool verifyFile(const QString& path,const Release& r,QString& error) {
    QFile f(path);QCryptographicHash hash(QCryptographicHash::Sha256);
    if(!f.open(QIODevice::ReadOnly)||f.size()!=r.size||!hash.addData(&f)||hash.result().toHex()!=r.sha256) {
        error="Downloaded update failed its size or SHA-256 check. Download it again.";return false;
    }
    return true;
}
}
