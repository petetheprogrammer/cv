#include "crypto.h"
#include <QMessageAuthenticationCode>
#include <QtEndian>
#include <algorithm>
#include <array>
#ifdef _WIN32
#include <windows.h>
#include <bcrypt.h>
#endif

namespace apollo::remote::crypto {
namespace {
#ifdef _WIN32
struct AesKey {
    BCRYPT_ALG_HANDLE algorithm{}; BCRYPT_KEY_HANDLE key{};
    ~AesKey() { if(key) BCryptDestroyKey(key);if(algorithm) BCryptCloseAlgorithmProvider(algorithm,0); }
    bool init(QByteArrayView bytes,const wchar_t* mode,ULONG modeSize) {
        return BCryptOpenAlgorithmProvider(&algorithm,BCRYPT_AES_ALGORITHM,nullptr,0)==0 &&
            BCryptSetProperty(algorithm,BCRYPT_CHAINING_MODE,reinterpret_cast<PUCHAR>(const_cast<wchar_t*>(mode)),modeSize,0)==0 &&
            BCryptGenerateSymmetricKey(algorithm,&key,nullptr,0,reinterpret_cast<PUCHAR>(const_cast<char*>(bytes.data())),bytes.size(),0)==0;
    }
};
struct GhashBlock {quint64 high{},low{};};
GhashBlock loadBlock(const char* bytes) {
    return {qFromBigEndian<quint64>(bytes),qFromBigEndian<quint64>(bytes+8)};
}
void storeBlock(GhashBlock value,char* bytes) {
    qToBigEndian(value.high,bytes);qToBigEndian(value.low,bytes+8);
}
GhashBlock multiply(GhashBlock x,GhashBlock v) {
    // SP 800-38D, Algorithm 1. Fixed iteration counts and masks, without
    // secret-indexed tables or branches on field values.
    GhashBlock result;
    for(auto word:{x.high,x.low})for(int bit=63;bit>=0;--bit) {
        const quint64 selected=0-((word>>bit)&1);
        result.high^=v.high&selected;result.low^=v.low&selected;
        const quint64 reduction=0-(v.low&1);
        v.low=(v.low>>1)|(v.high<<63);
        v.high=(v.high>>1)^(quint64(0xe100000000000000ULL)&reduction);
    }
    return result;
}
std::optional<QByteArray> gmac128Nonce(QByteArrayView key,QByteArrayView nonce,QByteArrayView data) {
    // Older Windows CNG GCM providers accept only 96-bit nonces. The PS5
    // protocol uses 128 bits: implement the standardized GHASH/J0 construction
    // (SP 800-38D sections 6.3, 6.4 and 7.1), retaining Windows for AES itself.
    // https://nvlpubs.nist.gov/nistpubs/Legacy/SP/nistspecialpublication800-38d.pdf
    auto hBytes=aesEcbBlocks(key,QByteArray(16,'\0'));
    if(!hBytes)return {};
    struct State {
        GhashBlock h,j0,s;
        ~State(){SecureZeroMemory(this,sizeof(*this));}
    } state{loadBlock(hBytes->constData()),{}, {}};
    hBytes->fill('\0');
    state.j0=multiply(loadBlock(nonce.data()),state.h);
    state.j0.low^=128; // zero padding followed by the 64-bit IV length in bits
    state.j0=multiply(state.j0,state.h);
    QByteArray counter(16,'\0');storeBlock(state.j0,counter.data());
    auto tag=aesEcbBlocks(key,counter);counter.fill('\0');
    if(!tag)return {};
    for(qsizetype offset=0;offset<data.size();offset+=16) {
        std::array<char,16> block{};
        std::copy_n(data.data()+offset,std::min<qsizetype>(16,data.size()-offset),block.data());
        const auto value=loadBlock(block.data());
        state.s=multiply({state.s.high^value.high,state.s.low^value.low},state.h);
    }
    // GMAC has no ciphertext. The final block is len(AAD) || 0, in bits.
    state.s=multiply({state.s.high^(quint64(data.size())*8),state.s.low},state.h);
    storeBlock(state.s,counter.data());
    for(int i=0;i<16;++i)(*tag)[i]^=counter[i];
    counter.fill('\0');return tag;
}
#endif
}
std::optional<QByteArray> aesEcbBlocks(QByteArrayView key,QByteArrayView input) {
    if(key.size()!=16 || input.size()>65536 || input.size()%16) return {};
#ifdef _WIN32
    AesKey aes;
    if(!aes.init(key,BCRYPT_CHAIN_MODE_ECB,sizeof(BCRYPT_CHAIN_MODE_ECB))) return {};
    QByteArray result(input.size(),'\0'); ULONG written{};
    if(!input.empty() && (BCryptEncrypt(aes.key,reinterpret_cast<PUCHAR>(const_cast<char*>(input.data())),input.size(),
        nullptr,nullptr,0,reinterpret_cast<PUCHAR>(result.data()),result.size(),&written,0)!=0 || written!=input.size())) {
        SecureZeroMemory(result.data(),result.size()); return {};
    }
    return result;
#else
    return {};
#endif
}
std::optional<QByteArray> aesGmac(QByteArrayView key,QByteArrayView nonce,QByteArrayView data) {
    if(key.size()!=16 || (nonce.size()!=12 && nonce.size()!=16) || data.size()>65536) return {};
#ifdef _WIN32
    if(nonce.size()==16)return gmac128Nonce(key,nonce,data);
    AesKey aes;
    if(!aes.init(key,BCRYPT_CHAIN_MODE_GCM,sizeof(BCRYPT_CHAIN_MODE_GCM))) return {};
    QByteArray tag(16,'\0');
    BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO info;
    BCRYPT_INIT_AUTH_MODE_INFO(info);
    info.pbNonce=reinterpret_cast<PUCHAR>(const_cast<char*>(nonce.data())); info.cbNonce=nonce.size();
    info.pbAuthData=reinterpret_cast<PUCHAR>(const_cast<char*>(data.data())); info.cbAuthData=data.size();
    info.pbTag=reinterpret_cast<PUCHAR>(tag.data()); info.cbTag=tag.size();
    ULONG written{}; UCHAR unused{};
    if(BCryptEncrypt(aes.key,nullptr,0,&info,nullptr,0,&unused,0,&written,0)!=0 || written!=0) return {};
    return tag;
#else
    return {};
#endif
}
std::optional<QByteArray> randomBytes(qsizetype size) {
    if (size < 1 || size > 65536) return {};
#ifdef _WIN32
    QByteArray result(size, '\0');
    if (BCryptGenRandom(nullptr, reinterpret_cast<PUCHAR>(result.data()),
                        static_cast<ULONG>(size), BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) return {};
    return result;
#else
    return {};
#endif
}

QByteArray hmacSha256(QByteArrayView key, QByteArrayView data) {
    return QMessageAuthenticationCode::hash(data.toByteArray(), key.toByteArray(), QCryptographicHash::Sha256);
}

std::optional<QByteArray> aesCfb128(QByteArrayView key, QByteArrayView iv,
                                  QByteArrayView input, bool encrypt) {
    if (key.size() != 16 || iv.size() != 16 || input.size() > 65536) return {};
#ifdef _WIN32
    struct Handles {
        BCRYPT_ALG_HANDLE algorithm{};
        BCRYPT_KEY_HANDLE key{};
        ~Handles() {
            if (key) BCryptDestroyKey(key);
            if (algorithm) BCryptCloseAlgorithmProvider(algorithm, 0);
        }
    } handles;
    if (BCryptOpenAlgorithmProvider(&handles.algorithm, BCRYPT_AES_ALGORITHM, nullptr, 0) != 0 ||
        BCryptSetProperty(handles.algorithm, BCRYPT_CHAINING_MODE,
            reinterpret_cast<PUCHAR>(const_cast<wchar_t*>(BCRYPT_CHAIN_MODE_ECB)),
            sizeof(BCRYPT_CHAIN_MODE_ECB), 0) != 0 ||
        BCryptGenerateSymmetricKey(handles.algorithm, &handles.key, nullptr, 0,
            reinterpret_cast<PUCHAR>(const_cast<char*>(key.data())), 16, 0) != 0) return {};
    std::array<UCHAR, 16> feedback{}, block{};
    std::copy(iv.begin(), iv.end(), feedback.begin());
    QByteArray result(input.size(), '\0');
    // SP 800-38A CFB128. Windows performs the AES primitive; this loop also
    // handles the final partial segment, which some CNG CFB providers reject.
    for (qsizetype offset = 0; offset < input.size(); offset += 16) {
        ULONG written{};
        if (BCryptEncrypt(handles.key, feedback.data(), 16, nullptr, nullptr, 0,
                          block.data(), 16, &written, 0) != 0 || written != 16) {
            SecureZeroMemory(result.data(), result.size());
            SecureZeroMemory(feedback.data(), feedback.size());
            SecureZeroMemory(block.data(), block.size());
            return {};
        }
        const auto count = std::min<qsizetype>(16, input.size() - offset);
        for (qsizetype i = 0; i < count; ++i) {
            result[offset + i] = static_cast<char>(static_cast<unsigned char>(input[offset + i]) ^ block[i]);
            feedback[i] = static_cast<unsigned char>(encrypt ? result[offset + i] : input[offset + i]);
        }
    }
    SecureZeroMemory(feedback.data(), feedback.size());
    SecureZeroMemory(block.data(), block.size());
    return result;
#else
    return {};
#endif
}
}
