#include "session_store.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#ifdef Q_OS_WIN
#include <windows.h>
#include <dpapi.h>
#endif

namespace apollo::licensing {
namespace {
constexpr qsizetype maxBytes=65536;
const QByteArray magic="APOLLO-SESSION-1\n";
bool digest(const QString& value){static const QRegularExpression match("\\A[a-f0-9]{64}\\z");return match.match(value).hasMatch();}
bool ordinaryPath(const QString& path){
    if(!QDir::isAbsolutePath(path))return false;
    for(auto at=QFileInfo(path).absoluteFilePath();;){
        const QFileInfo info(at);
        if(info.isSymLink())return false;
#ifdef Q_OS_WIN
        const auto native=QDir::toNativeSeparators(at);
        const auto attributes=GetFileAttributesW(reinterpret_cast<LPCWSTR>(native.utf16()));
        if(attributes!=INVALID_FILE_ATTRIBUTES && (attributes&FILE_ATTRIBUTE_REPARSE_POINT))return false;
#endif
        const auto parent=info.dir().absolutePath();if(parent==at)break;at=parent;
    }
    const QFileInfo file(path);return !file.exists()||file.isFile();
}
QByteArray protect(const QByteArray& input,const QString& issuer,const QString& device,bool encrypt){
#ifdef Q_OS_WIN
    auto entropy=QCryptographicHash::hash("Apollo.SignIn.v1\n"+issuer.toUtf8()+"\n"+device.toUtf8(),QCryptographicHash::Sha256);
    DATA_BLOB data{DWORD(input.size()),reinterpret_cast<BYTE*>(const_cast<char*>(input.constData()))};
    DATA_BLOB binding{DWORD(entropy.size()),reinterpret_cast<BYTE*>(entropy.data())},result{};
    const bool ok=encrypt?CryptProtectData(&data,L"Apollo remembered sign-in",&binding,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&result):
        CryptUnprotectData(&data,nullptr,&binding,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&result);
    QByteArray output;if(ok && result.cbData && result.cbData<=maxBytes)output=QByteArray(reinterpret_cast<char*>(result.pbData),result.cbData);
    if(result.pbData){SecureZeroMemory(result.pbData,result.cbData);LocalFree(result.pbData);}return output;
#else
    Q_UNUSED(input);Q_UNUSED(issuer);Q_UNUSED(device);Q_UNUSED(encrypt);return {};
#endif
}
}
QString sessionProfileDigest(const QJsonObject& profile){
    // Match PC details, never script choice, model paths, calibration or controls.
    QJsonObject stable;
    for(const auto* field:{"windowsVersion","windowsBuild","architecture","cpu","gpu","gpuDriver"}){
        const auto value=profile[field].toString().simplified();
        if(value.isEmpty() || value.compare("unknown",Qt::CaseInsensitive)==0)return {};
        stable[field]=value;
    }
    if(!profile["ramBytes"].isDouble() || profile["ramBytes"].toDouble()<=0)return {};
    stable["ramBytes"]=profile["ramBytes"];
    return QString::fromLatin1(QCryptographicHash::hash("apollo-session-profile-v1\n"+QJsonDocument(stable).toJson(QJsonDocument::Compact),QCryptographicHash::Sha256).toHex());
}
bool validRememberedSession(const RememberedSession& s,const QString& issuer,const QString& device,const QString& profile,qint64 now){
    return s.issuer==issuer && s.deviceKey==device && s.profileDigest==profile && digest(device) && digest(profile) &&
        !s.refreshToken.isEmpty() && s.refreshToken.size()<=32768 && s.authenticatedAt>0 && s.authenticatedAt<=now+30 &&
        s.expiresAt>s.authenticatedAt && s.expiresAt-s.authenticatedAt<=rememberedSessionSeconds &&
        now<s.expiresAt && s.lastSeenAt>=s.authenticatedAt-30 && s.lastSeenAt<=now+30;
}
QString SessionStore::path() const{return QDir(directory_).filePath("sign-in.dpapi");}
bool SessionStore::save(const RememberedSession& s,qint64 now) const{
    if(!validRememberedSession(s,s.issuer,s.deviceKey,s.profileDigest,now) || !ordinaryPath(path()) || !QDir().mkpath(directory_))return false;
    auto json=QJsonDocument(QJsonObject{{"version",1},{"issuer",s.issuer},{"deviceKey",s.deviceKey},{"profileDigest",s.profileDigest},
        {"refreshToken",s.refreshToken},{"authenticatedAt",s.authenticatedAt},{"expiresAt",s.expiresAt},{"lastSeenAt",now}}).toJson(QJsonDocument::Compact);
    auto encrypted=protect(json,s.issuer,s.deviceKey,true);json.fill('\0');
    if(encrypted.isEmpty())return false;
    QSaveFile file(path());file.setDirectWriteFallback(false);
    return file.open(QIODevice::WriteOnly) && file.write(magic)==magic.size() && file.write(encrypted)==encrypted.size() && file.commit();
}
std::optional<RememberedSession> SessionStore::load(const QString& issuer,const QString& device,const QString& profile,qint64 now) const{
    if(!ordinaryPath(path()) || !digest(device) || !digest(profile))return {};
    QFile file(path());if(!file.open(QIODevice::ReadOnly) || file.size()>maxBytes || file.size()<=magic.size())return {};
    const auto bytes=file.read(maxBytes+1);if(!bytes.startsWith(magic) || bytes.size()>maxBytes)return {};
    auto decoded=protect(bytes.sliced(magic.size()),issuer,device,false);if(decoded.isEmpty())return {};
    const auto json=QJsonDocument::fromJson(decoded).object();decoded.fill('\0');if(json["version"].toInt()!=1)return {};
    RememberedSession s{json["issuer"].toString(),json["deviceKey"].toString(),json["profileDigest"].toString(),json["refreshToken"].toString(),
        json["authenticatedAt"].toInteger(),json["expiresAt"].toInteger(),json["lastSeenAt"].toInteger()};
    if(!validRememberedSession(s,issuer,device,profile,now))return {};
    return s;
}
bool SessionStore::clear() const{return ordinaryPath(path()) && (!QFileInfo::exists(path()) || QFile::remove(path()));}
}
