#include "stream_crypto.h"
#include "crypto.h"
#include <QCryptographicHash>
#include <limits>

namespace apollo::remote {
namespace {
QByteArray addCounter(QByteArray base,quint64 value) {
    // Bytewise carry avoids overflow in base[0] + UINT64_MAX.
    unsigned carry=0;
    for(int i=0;i<16;++i) {
        const auto sum=static_cast<unsigned char>(base[i])+static_cast<unsigned>(value&255)+carry;
        base[i]=static_cast<char>(sum); carry=sum>>8; value>>=8;
    }
    return base;
}
QByteArray macKey(QByteArrayView key,const QByteArray& iv,quint64 epoch) {
    const auto digest=QCryptographicHash::hash(key.toByteArray()+addCounter(iv,epoch*44910),QCryptographicHash::Sha256);
    QByteArray result(16,'\0');
    for(int i=0;i<16;++i) result[i]=digest[i]^digest[i+16];
    return result;
}
}
std::optional<StreamCrypto> StreamCrypto::derive(QByteArrayView handshakeKey,QByteArrayView sharedSecret,quint8 direction) {
    if(handshakeKey.size()!=16 || sharedSecret.size()!=32 || (direction!=2 && direction!=3)) return {};
    QByteArray context(3,'\0'); context[0]=1; context[1]=static_cast<char>(direction);
    context+=handshakeKey.toByteArray(); context+=QByteArray::fromHex("0100");
    const auto material=crypto::hmacSha256(sharedSecret,context);
    StreamCrypto result; result.key_=material.first(16); result.iv_=material.sliced(16);
    result.macBase_=macKey(result.key_,result.iv_,0); return result;
}
std::optional<QByteArray> StreamCrypto::transform(QByteArrayView bytes,quint64 position) const {
    if(key_.size()!=16 || bytes.size()>65504 || position>std::numeric_limits<quint64>::max()-65536) return {};
    const qsizetype skip=position%16;
    const qsizetype full=((skip+bytes.size()+15)/16)*16;
    QByteArray blocks; blocks.reserve(full);
    for(qsizetype offset=0;offset<full;offset+=16) blocks+=addCounter(iv_,position/16+offset/16);
    auto stream=crypto::aesEcbBlocks(key_,blocks);
    if(!stream) return {};
    QByteArray result(bytes.size(),'\0');
    for(qsizetype i=0;i<bytes.size();++i) result[i]=bytes[i]^(*stream)[skip+i];
    stream->fill('\0'); return result;
}
std::optional<QByteArray> StreamCrypto::mac(QByteArrayView bytes,quint64 position) const {
    if(key_.size()!=16 || bytes.size()>65536) return {};
    const auto epoch=(position ? position-1 : 0)/45000;
    const auto key=epoch ? macKey(macBase_,iv_,epoch) : macBase_;
    const auto tag=crypto::aesGmac(key,addCounter(iv_,position/16),bytes);
    if(!tag) return {};
    return tag->first(4);
}
bool StreamCrypto::verify(QByteArrayView bytes,quint64 position,QByteArrayView tag) const {
    if(tag.size()!=4) return false;
    const auto expected=mac(bytes,position);
    if(!expected) return false;
    volatile unsigned char difference=0;
    for(int i=0;i<4;++i) difference=static_cast<unsigned char>(difference | (static_cast<unsigned char>((*expected)[i]) ^ static_cast<unsigned char>(tag[i])));
    return difference==0;
}
}
