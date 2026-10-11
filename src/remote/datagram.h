#pragma once
#include <QByteArray>
#include <QByteArrayView>
#include <QHostAddress>
#include <optional>

namespace apollo::remote {
// PS5's UDP control framing, not standard SCTP. Decoding alone authenticates
// nothing. Peer/tag checks and a later verified MAC are separate requirements.
struct DatagramFrame {
    quint32 tag{}, keyPosition{};
    quint8 type{}, flags{};
    QByteArray mac, payload;
};
constexpr qsizetype DatagramLimit = 1454;
std::optional<DatagramFrame> decodeDatagram(QByteArrayView wire, quint32 expectedTag);
std::optional<QByteArray> encodeDatagram(const DatagramFrame& frame);
struct DatagramInitAck {
    quint32 remoteTag{}, receiveWindow{}, initialSequence{};
    quint16 outboundStreams{}, inboundStreams{};
    QByteArray cookie;
};
std::optional<DatagramInitAck> decodeInitAck(const DatagramFrame& frame);

// Bounded cookie exchange. It is explicitly unauthenticated and cannot mark
// controller output ready. Caller supplies RNG tag, monotonic ms and datagrams
// from the socket; receives no more than three sends per handshake phase.
class DatagramHandshake final {
public:
    enum class State { AwaitInit, AwaitCookie, CookieExchanged, Failed };
    DatagramHandshake(QHostAddress console, quint16 port, quint32 localTag);
    std::optional<QByteArray> next(qint64 nowMs);
    bool receive(QByteArrayView bytes, const QHostAddress& sender, quint16 port, qint64 nowMs);
    State state() const { return state_; }
    const std::optional<DatagramInitAck>& peer() const { return peer_; }
private:
    bool checkTime(qint64 nowMs);
    QHostAddress console_;
    quint16 port_{};
    quint32 localTag_{};
    State state_{State::AwaitInit};
    std::optional<DatagramInitAck> peer_;
    qint64 lastNow_{-1}, started_{-1}, due_{};
    int attempts_{};
};
}
