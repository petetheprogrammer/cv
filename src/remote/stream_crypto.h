#pragma once
#include <QByteArray>
#include <QByteArrayView>
#include <optional>

namespace apollo::remote {
// PS5's stream cipher/MAC derivation and little-endian CTR layout. Each
// direction needs an independent instance and the sender must never reuse a
// key position for different data. MAC verification precedes receive-state
// updates; this codec by itself does not implement replay protection.
class StreamCrypto final {
public:
    static std::optional<StreamCrypto> derive(QByteArrayView handshakeKey,QByteArrayView sharedSecret,quint8 direction);
    std::optional<QByteArray> transform(QByteArrayView bytes,quint64 position) const;
    std::optional<QByteArray> mac(QByteArrayView authenticatedBytes,quint64 position) const;
    bool verify(QByteArrayView bytes,quint64 position,QByteArrayView tag) const;
private:
    QByteArray key_,iv_,macBase_;
};
}
