#pragma once
#include <QByteArray>
#include <QString>
#include <QJsonDocument>
#include <QJsonObject>
#include "device_key.h"
#include "products.h"
namespace apollo::licensing {
// No IO, networking, hardware enumeration, or wall-clock rollback extension.
class Lease {
public:
    bool accept(const QByteArray& token,const QByteArray& authority,const QString& issuer,const QString& device,
                const QString& deviceKey,const QString& hash,qint64 utcSeconds,qint64 monotonicMs,const QString& product="auto-swing") {
        const auto parts=token.split('.');if(parts.size()!=3 || token.size()>8192)return false;
        const auto decode=[](const QByteArray& b){return QByteArray::fromBase64(b,QByteArray::Base64UrlEncoding|QByteArray::AbortOnBase64DecodingErrors);};
        const auto header=QJsonDocument::fromJson(decode(parts[0])).object();
        const auto body=QJsonDocument::fromJson(decode(parts[1])).object();
        if(header["alg"]!="ES256" || header["typ"]!="apollo-lease+jwt" ||
           !DeviceKey::verify(authority,parts[0]+'.'+parts[1],decode(parts[2])))return false;
        const auto exp=body["exp"].toInteger(),iat=body["iat"].toInteger(),nbf=body["nbf"].toInteger();
        if(body["iss"]!=issuer || body["aud"]!="apollo-worker" || body["device"]!=device || body["device_key"]!=deviceKey ||
           !paidProduct(product) || body["product"]!=product || body["package_sha256"]!=hash || exp<=utcSeconds || nbf>utcSeconds+30 ||
           iat>utcSeconds+30 || exp-iat>900 || exp<=iat)return false;
        expiresUtc_=exp; deadline_=monotonicMs+qMin<qint64>(900,exp-utcSeconds)*1000;hash_=hash;return true;
    }
    bool valid(const QString& hash,qint64 utcSeconds,qint64 monotonicMs) const {
        return !hash.isEmpty() && hash==hash_ && utcSeconds<expiresUtc_ && monotonicMs<deadline_ && deadline_>0;
    }
    void clear(){deadline_=expiresUtc_=0;hash_.clear();}
    qint64 expiry() const{return expiresUtc_;}
private:
    QString hash_;qint64 expiresUtc_{},deadline_{};
};
}
