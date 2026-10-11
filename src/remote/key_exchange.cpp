#include "key_exchange.h"
#include "crypto.h"
#include <algorithm>
#include <cstring>
#ifdef _WIN32
#include <windows.h>
#include <bcrypt.h>
#endif

namespace apollo::remote {
struct StreamKeyExchange::Impl {
    QByteArray publicKey;
#ifdef _WIN32
    BCRYPT_ALG_HANDLE algorithm{};
    BCRYPT_KEY_HANDLE key{};
    ~Impl() { if(key) BCryptDestroyKey(key); if(algorithm) BCryptCloseAlgorithmProvider(algorithm,0); }
#endif
};
StreamKeyExchange::StreamKeyExchange(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
StreamKeyExchange::StreamKeyExchange(StreamKeyExchange&&) noexcept=default;
StreamKeyExchange& StreamKeyExchange::operator=(StreamKeyExchange&&) noexcept=default;
StreamKeyExchange::~StreamKeyExchange()=default;
std::optional<StreamKeyExchange> StreamKeyExchange::create() {
#ifdef _WIN32
    auto impl=std::make_unique<Impl>();
    constexpr wchar_t curve[]=L"secP256k1";
    // Older MinGW headers omit these documented Windows 10 identifiers.
    if(BCryptOpenAlgorithmProvider(&impl->algorithm,L"ECDH",nullptr,0)!=0 ||
       BCryptSetProperty(impl->algorithm,L"ECCCurveName",reinterpret_cast<PUCHAR>(const_cast<wchar_t*>(curve)),sizeof(curve),0)!=0 ||
       BCryptGenerateKeyPair(impl->algorithm,&impl->key,256,0)!=0 || BCryptFinalizeKeyPair(impl->key,0)!=0) return {};
    QByteArray blob(sizeof(BCRYPT_ECCKEY_BLOB)+64,'\0'); ULONG written{};
    if(BCryptExportKey(impl->key,nullptr,BCRYPT_ECCPUBLIC_BLOB,reinterpret_cast<PUCHAR>(blob.data()),blob.size(),&written,0)!=0 || written!=blob.size()) return {};
    BCRYPT_ECCKEY_BLOB header{}; std::memcpy(&header,blob.constData(),sizeof(header));
    if(header.dwMagic!=BCRYPT_ECDH_PUBLIC_GENERIC_MAGIC || header.cbKey!=32) return {};
    impl->publicKey=QByteArray(1,4)+blob.sliced(sizeof(header),64);
    return StreamKeyExchange(std::move(impl));
#else
    return {};
#endif
}
QByteArray StreamKeyExchange::publicKey() const { return impl_ ? impl_->publicKey : QByteArray{}; }
std::optional<QByteArray> StreamKeyExchange::signature(QByteArrayView handshakeKey) const {
    if(!impl_ || handshakeKey.size()!=16) return {};
    return crypto::hmacSha256(handshakeKey,impl_->publicKey);
}
std::optional<QByteArray> StreamKeyExchange::sharedSecret(QByteArrayView remotePublicKey,
    QByteArrayView remoteSignature,QByteArrayView handshakeKey) const {
    if(!impl_ || remotePublicKey.size()!=65 || remotePublicKey[0]!=4 || remoteSignature.size()!=32 || handshakeKey.size()!=16) return {};
    const auto expected=crypto::hmacSha256(handshakeKey,remotePublicKey);
    volatile unsigned char difference=0;
    for(qsizetype i=0;i<32;++i) difference=static_cast<unsigned char>(difference | (static_cast<unsigned char>(expected[i]) ^ static_cast<unsigned char>(remoteSignature[i])));
    if(difference) return {};
#ifdef _WIN32
    struct Handles {
        BCRYPT_KEY_HANDLE peer{}; BCRYPT_SECRET_HANDLE secret{};
        ~Handles() {if(secret) BCryptDestroySecret(secret);if(peer) BCryptDestroyKey(peer);}
    } handles;
    BCRYPT_ECCKEY_BLOB header{BCRYPT_ECDH_PUBLIC_GENERIC_MAGIC,32};
    QByteArray blob(reinterpret_cast<const char*>(&header),sizeof(header));
    blob.append(remotePublicKey.data()+1,64);
    // Default provider validation stays enabled (no NO_KEY_VALIDATION flag).
    if(BCryptImportKeyPair(impl_->algorithm,nullptr,BCRYPT_ECCPUBLIC_BLOB,&handles.peer,
        reinterpret_cast<PUCHAR>(blob.data()),blob.size(),0)!=0 ||
        BCryptSecretAgreement(impl_->key,handles.peer,&handles.secret,0)!=0) return {};
    QByteArray result(32,'\0'); ULONG written{};
    if(BCryptDeriveKey(handles.secret,BCRYPT_KDF_RAW_SECRET,nullptr,reinterpret_cast<PUCHAR>(result.data()),result.size(),&written,0)!=0 || written!=32) {
        SecureZeroMemory(result.data(),result.size()); return {};
    }
    // CNG RAW_SECRET is little endian; the PS5 protocol uses big endian.
    std::reverse(result.begin(),result.end()); return result;
#else
    return {};
#endif
}
}
