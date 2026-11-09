#pragma once
#include "http_response.h"
#include <QHostAddress>
#include <QString>
#include <atomic>
#include <optional>

namespace apollo::remote {
struct PairingInput {
    QHostAddress console;
    QByteArray accountId; // Eight bytes, supplied by the owner; not a PSN password.
    QString pin;         // Eight decimal digits from PS5 -> Pair Device.
};
struct PairingCredentials {
    QHostAddress console;
    QByteArray accountId, consoleMac, registrationKey, sessionKey;
    quint32 keyType{};
    QString nickname;
};
struct RegistrationMessage {
    QByteArray body, cipherKey, iv;
};
bool registrationDiscoveryReply(QByteArrayView bytes, const QHostAddress& sender,
    quint16 senderPort, const QHostAddress& requested);
// Deterministic codec inputs permit synthetic known-answer tests. The live
// client always obtains nonce and padding from the platform cryptographic RNG.
std::optional<RegistrationMessage> encodeRegistration(const PairingInput& input,
    QByteArrayView nonce, QByteArray padding);
std::optional<PairingCredentials> decodeRegistration(const PairingInput& input,
    const RegistrationMessage& message, const HttpResponse& response);
QByteArray encodeCredentials(const PairingCredentials& credentials);
std::optional<PairingCredentials> decodeCredentials(const QByteArray& record);
// Runs on a worker thread. One deliberate local registration, no retries,
// wakeups, credential imports, sign-in, video or controller output.
std::optional<PairingCredentials> registerConsole(const PairingInput& input,
    const std::atomic_bool& cancel, QString& error);
}
