#pragma once
#include "device_key.h"
#include "products.h"
#include <QJsonDocument>
#include <QJsonObject>
#include <QUuid>
namespace apollo::licensing {
// UI-only permission; never a package/run lease or proof of hardware attestation.
class MenuLease {
public:
    bool accept(const QByteArray& token,const QByteArray& authority,const QString& issuer,const QString& device,
                const QString& deviceKey,const QString& nonce,qint64 utc,qint64 mono,const QString& product="auto-swing") {
        const auto parts=token.split('.');if(parts.size()!=3 || token.size()>8192)return false;
        const auto decode=[](const QByteArray& value){return QByteArray::fromBase64(value,QByteArray::Base64UrlEncoding|QByteArray::AbortOnBase64DecodingErrors);};
        const auto header=QJsonDocument::fromJson(decode(parts[0])).object();const auto body=QJsonDocument::fromJson(decode(parts[1])).object();
        const auto exp=body["exp"].toInteger(),iat=body["iat"].toInteger(),nbf=body["nbf"].toInteger();
        if(header["alg"]!="ES256" || header["typ"]!="apollo-menu+jwt" ||
           !DeviceKey::verify(authority,parts[0]+'.'+parts[1],decode(parts[2])) ||
           body["iss"]!=issuer || body["aud"]!="apollo-settings" || !paidProduct(product) || body["product"]!=product ||
           device.isEmpty() || deviceKey.isEmpty() || QUuid(nonce).isNull() || body["nonce"]!=nonce ||
           body["device"]!=device || body["device_key"]!=deviceKey || QUuid(body["sub"].toString()).isNull() ||
           QUuid(body["jti"].toString()).isNull() || iat<=0 || nbf!=iat || exp<=iat || exp-iat>300 ||
           exp<=utc || iat>utc+30)return false;
        expires_=exp;deadline_=mono+qMin<qint64>(300,exp-utc)*1000;return true;
    }
    bool valid(qint64 utc,qint64 mono) const{return deadline_>0 && utc<expires_ && mono<deadline_;}
    void clear(){expires_=deadline_=0;}
private:qint64 expires_{},deadline_{};
};
}
