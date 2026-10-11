#pragma once
#include <QByteArray>
#include <QByteArrayView>
#include <optional>

namespace apollo::remote::crypto {
std::optional<QByteArray> randomBytes(qsizetype size);
QByteArray hmacSha256(QByteArrayView key, QByteArrayView data);
// AES-128-CFB with 128-bit feedback, no padding, a fresh IV per message.
// Confidentiality only; callers must implement the protocol's authentication.
std::optional<QByteArray> aesCfb128(QByteArrayView key, QByteArrayView iv,
                                  QByteArrayView input, bool encrypt);
std::optional<QByteArray> aesEcbBlocks(QByteArrayView key, QByteArrayView input);
// Full 16-byte GMAC tag; protocol-specific truncation belongs to the caller.
std::optional<QByteArray> aesGmac(QByteArrayView key, QByteArrayView nonce, QByteArrayView data);
}
