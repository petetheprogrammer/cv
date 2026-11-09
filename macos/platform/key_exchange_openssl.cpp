#include "remote/key_exchange.h"
#include "remote/crypto.h"
#include <openssl/evp.h>
#include <openssl/core_names.h>
#include <openssl/params.h>
#include <openssl/crypto.h>

namespace apollo::remote {
namespace {
using Context = std::unique_ptr<EVP_PKEY_CTX, decltype(&EVP_PKEY_CTX_free)>;
using Key = std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)>;
}
struct StreamKeyExchange::Impl {
    QByteArray publicKey;
    Key key{nullptr, EVP_PKEY_free};
};
StreamKeyExchange::StreamKeyExchange(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
StreamKeyExchange::StreamKeyExchange(StreamKeyExchange&&) noexcept = default;
StreamKeyExchange& StreamKeyExchange::operator=(StreamKeyExchange&&) noexcept = default;
StreamKeyExchange::~StreamKeyExchange() = default;
std::optional<StreamKeyExchange> StreamKeyExchange::create() {
    Context ctx(EVP_PKEY_CTX_new_from_name(nullptr, "EC", nullptr), EVP_PKEY_CTX_free);
    EVP_PKEY* raw = nullptr;
    if (!ctx || EVP_PKEY_keygen_init(ctx.get()) != 1 ||
        EVP_PKEY_CTX_set_group_name(ctx.get(), "secp256k1") != 1 ||
        EVP_PKEY_generate(ctx.get(), &raw) != 1) return {};
    auto impl = std::make_unique<Impl>(); impl->key.reset(raw);
    impl->publicKey.resize(65); size_t length = 0;
    if (EVP_PKEY_get_octet_string_param(raw, OSSL_PKEY_PARAM_PUB_KEY,
            reinterpret_cast<unsigned char*>(impl->publicKey.data()), 65, &length) != 1 ||
        length != 65 || impl->publicKey[0] != 4) return {};
    return StreamKeyExchange(std::move(impl));
}
QByteArray StreamKeyExchange::publicKey() const { return impl_ ? impl_->publicKey : QByteArray{}; }
std::optional<QByteArray> StreamKeyExchange::signature(QByteArrayView handshake) const {
    if (!impl_ || handshake.size() != 16) return {};
    return crypto::hmacSha256(handshake, impl_->publicKey);
}
std::optional<QByteArray> StreamKeyExchange::sharedSecret(QByteArrayView pub, QByteArrayView sig,
    QByteArrayView handshake) const {
    if (!impl_ || pub.size() != 65 || pub[0] != 4 || sig.size() != 32 || handshake.size() != 16) return {};
    const auto expected = crypto::hmacSha256(handshake, pub);
    if (CRYPTO_memcmp(expected.constData(), sig.data(), 32) != 0) return {};
    char group[] = "secp256k1";
    OSSL_PARAM params[] = {
        OSSL_PARAM_construct_utf8_string(OSSL_PKEY_PARAM_GROUP_NAME, group, 0),
        OSSL_PARAM_construct_octet_string(OSSL_PKEY_PARAM_PUB_KEY, const_cast<char*>(pub.data()), size_t(pub.size())),
        OSSL_PARAM_construct_end()
    };
    Context import(EVP_PKEY_CTX_new_from_name(nullptr, "EC", nullptr), EVP_PKEY_CTX_free);
    EVP_PKEY* raw = nullptr;
    if (!import || EVP_PKEY_fromdata_init(import.get()) != 1 ||
        EVP_PKEY_fromdata(import.get(), &raw, EVP_PKEY_PUBLIC_KEY, params) != 1) return {};
    Key peer(raw, EVP_PKEY_free);
    Context check(EVP_PKEY_CTX_new(peer.get(), nullptr), EVP_PKEY_CTX_free);
    Context derive(EVP_PKEY_CTX_new(impl_->key.get(), nullptr), EVP_PKEY_CTX_free);
    if (!check || EVP_PKEY_public_check(check.get()) != 1 || !derive ||
        EVP_PKEY_derive_init(derive.get()) != 1 || EVP_PKEY_derive_set_peer(derive.get(), peer.get()) != 1) return {};
    QByteArray result(32, '\0'); size_t length = 32;
    if (EVP_PKEY_derive(derive.get(), reinterpret_cast<unsigned char*>(result.data()), &length) != 1 || length != 32) {
        OPENSSL_cleanse(result.data(), size_t(result.size())); return {};
    }
    return result;
}
}
