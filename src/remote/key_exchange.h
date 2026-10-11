#pragma once
#include <QByteArray>
#include <QByteArrayView>
#include <memory>
#include <optional>

namespace apollo::remote {
// Ephemeral secp256k1 key agreement performed by Windows CNG. Private keys
// remain in the provider handle; never persisted/exported. Public-key HMACs
// bind the exchange to the fresh secret in the encrypted stream launch spec.
class StreamKeyExchange final {
public:
    static std::optional<StreamKeyExchange> create();
    StreamKeyExchange(StreamKeyExchange&&) noexcept;
    StreamKeyExchange& operator=(StreamKeyExchange&&) noexcept;
    ~StreamKeyExchange();
    StreamKeyExchange(const StreamKeyExchange&) = delete;
    StreamKeyExchange& operator=(const StreamKeyExchange&) = delete;
    QByteArray publicKey() const;
    std::optional<QByteArray> signature(QByteArrayView handshakeKey) const;
    std::optional<QByteArray> sharedSecret(QByteArrayView remotePublicKey,
        QByteArrayView remoteSignature, QByteArrayView handshakeKey) const;
private:
    struct Impl;
    explicit StreamKeyExchange(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};
}
