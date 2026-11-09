#pragma once
#include "registration.h"
#include "core/controller_state.h"
#include "playback.h"
#include <QTcpSocket>
#include <functional>
#include <limits>

namespace apollo::remote {
struct SessionSecrets {
    QByteArray cipherKey, ivSeed;
    static std::optional<SessionSecrets> derive(QByteArrayView nonce, QByteArrayView pairingKey);
    std::optional<QByteArray> transform(QByteArrayView bytes, quint64 counter, bool encrypt) const;
};
struct ControlMessage { quint16 type{}; QByteArray payload; };

// TCP delivers bytes in order. Directional message counters advance for
// nonempty encrypted bodies only. CFB does not provide a per-frame MAC.
// Framing errors poison the stream; reconnect must start with a new nonce.
class ControlCodec final {
public:
    static constexpr qsizetype PayloadLimit = 4096;
    explicit ControlCodec(SessionSecrets secrets, quint64 outgoing = 5, quint64 incoming = 1);
    std::optional<QByteArray> encode(quint16 type, QByteArrayView payload);
    std::optional<QList<ControlMessage>> feed(QByteArrayView bytes);
    bool finish();
    bool failed() const { return failed_; }
private:
    SessionSecrets secrets_;
    quint64 outgoing_, incoming_;
    QByteArray buffer_;
    bool failed_{};
    void fail();
};

QByteArray sessionInitRequest(const PairingCredentials& credentials);
std::optional<QByteArray> sessionNonce(const HttpResponse& response);
// Sanitized reason text: no nonce, key, raw headers or remote free-form text.
QString sessionResponseError(const HttpResponse& response);
std::optional<QByteArray> controlRequest(const PairingCredentials& credentials,
    const SessionSecrets& secrets, QByteArrayView deviceRandom);
bool controlResponseAccepted(const HttpResponse& response, const SessionSecrets& secrets);
bool validSessionId(QByteArrayView payload);
enum class SessionIdResult { First, Duplicate, Rejected };
// Exact repeats are idempotent. A changed/invalid ID never replaces the first.
SessionIdResult acceptSessionId(QByteArray& stored, QByteArrayView payload);

// Original LAN-only control channel. Call on a worker thread. The default is
// an input-free test; optional output/playback starts a cancellable session.
// No wakeups, microphone or console login-passcode submission.
struct ControlProbeResult {
    bool accepted{};
    bool datagramCookieExchanged{};
    bool streamKeysVerified{},streamInfoAccepted{},streamAccepted{};
    quint64 authenticatedDatagrams{},authenticatedAcknowledgments{};
    quint64 usbReports{};
    bool manualControllerSession{};
    int heartbeats{}, messages{};
    QString error;
};
using ControlProgress = std::function<void(const QString&)>;
using ControllerSend = std::function<bool(const core::ControllerState&)>;
// Application output owner may hold its cancellation lock through send(). The
// physical snapshot is unmodified, and ageNs belongs to that physical report.
using ControllerOutput = std::function<bool(const core::ControllerState&,quint64 ageNs,const ControllerSend& send)>;
ControlProbeResult probeControl(const PairingCredentials& credentials,
    const std::atomic_bool& cancel, const ControlProgress& progress = {}, bool checkDatagram = false,bool checkStream = false,bool manual = false,
    const ControllerOutput& output = {}, const PlaybackHooks* playback = nullptr);
}
