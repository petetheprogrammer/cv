#include "crypto.h"
#include <QMessageAuthenticationCode>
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
