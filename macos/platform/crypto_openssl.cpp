#include "remote/crypto.h"
#include <QCryptographicHash>
#include <QMessageAuthenticationCode>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <openssl/crypto.h>
#include <memory>

namespace apollo::remote::crypto {
namespace {
using Context = std::unique_ptr<EVP_CIPHER_CTX, decltype(&EVP_CIPHER_CTX_free)>;
std::optional<QByteArray> cipher(const EVP_CIPHER* algorithm, QByteArrayView key,
    QByteArrayView iv, QByteArrayView input, bool encrypt) {
    Context ctx(EVP_CIPHER_CTX_new(), EVP_CIPHER_CTX_free);
    if (!ctx || EVP_CipherInit_ex(ctx.get(), algorithm, nullptr,
        reinterpret_cast<const unsigned char*>(key.data()),
        iv.empty() ? nullptr : reinterpret_cast<const unsigned char*>(iv.data()), encrypt) != 1 ||
        EVP_CIPHER_CTX_set_padding(ctx.get(), 0) != 1) return {};
    QByteArray result(input.size() + EVP_MAX_BLOCK_LENGTH, '\0');
    int written = 0, tail = 0;
    if (EVP_CipherUpdate(ctx.get(), reinterpret_cast<unsigned char*>(result.data()), &written,
            reinterpret_cast<const unsigned char*>(input.data()), int(input.size())) != 1 ||
        EVP_CipherFinal_ex(ctx.get(), reinterpret_cast<unsigned char*>(result.data()) + written, &tail) != 1 ||
        written + tail != input.size()) {
        OPENSSL_cleanse(result.data(), size_t(result.size())); return {};
    }
    result.resize(written + tail); return result;
}
}
std::optional<QByteArray> randomBytes(qsizetype size) {
    if (size < 1 || size > 65536) return {};
    QByteArray result(size, '\0');
    if (RAND_bytes(reinterpret_cast<unsigned char*>(result.data()), int(size)) != 1) return {};
    return result;
}
std::optional<QByteArray> aesEcbBlocks(QByteArrayView key, QByteArrayView input) {
    if (key.size() != 16 || input.size() > 65536 || input.size() % 16) return {};
    return cipher(EVP_aes_128_ecb(), key, {}, input, true);
}
std::optional<QByteArray> aesCfb128(QByteArrayView key, QByteArrayView iv, QByteArrayView input, bool encrypt) {
    if (key.size() != 16 || iv.size() != 16 || input.size() > 65536) return {};
    return cipher(EVP_aes_128_cfb128(), key, iv, input, encrypt);
}
std::optional<QByteArray> aesGmac(QByteArrayView key, QByteArrayView nonce, QByteArrayView data) {
    if (key.size() != 16 || (nonce.size() != 12 && nonce.size() != 16) || data.size() > 65536) return {};
    Context ctx(EVP_CIPHER_CTX_new(), EVP_CIPHER_CTX_free);
    if (!ctx || EVP_EncryptInit_ex(ctx.get(), EVP_aes_128_gcm(), nullptr, nullptr, nullptr) != 1 ||
        EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_SET_IVLEN, int(nonce.size()), nullptr) != 1 ||
        EVP_EncryptInit_ex(ctx.get(), nullptr, nullptr,
            reinterpret_cast<const unsigned char*>(key.data()),
            reinterpret_cast<const unsigned char*>(nonce.data())) != 1) return {};
    int written = 0;
    unsigned char unused[EVP_MAX_BLOCK_LENGTH]{};
    QByteArray tag(16, '\0');
    if (EVP_EncryptUpdate(ctx.get(), nullptr, &written,
            reinterpret_cast<const unsigned char*>(data.data()), int(data.size())) != 1 ||
        EVP_EncryptFinal_ex(ctx.get(), unused, &written) != 1 ||
        EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_GET_TAG, 16, tag.data()) != 1) return {};
    return tag;
}
QByteArray hmacSha256(QByteArrayView key, QByteArrayView data) {
    return QMessageAuthenticationCode::hash(data.toByteArray(), key.toByteArray(), QCryptographicHash::Sha256);
}
}
