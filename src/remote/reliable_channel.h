#pragma once
#include "datagram.h"
#include "stream_crypto.h"
#include <QList>
#include <QMap>

namespace apollo::remote {
struct StreamData { quint16 channel{}; quint8 type{}; QByteArray bytes; bool authenticated{}; };
// One instance per fresh UDP cookie exchange. Caller validates IP/port before
// receive(). Finite queues, retries and reassembly; authentication precedes all
// peer-controlled sequence/ACK/key-position mutations after key installation.
class ReliableChannel final {
public:
    ReliableChannel(quint32 localTag,quint32 remoteTag);
    bool setCrypto(StreamCrypto outgoing,StreamCrypto incoming);
    bool queue(QByteArrayView bytes,quint16 channel,qint64 nowMs);
    std::optional<QByteArray> feedback(quint8 type,quint16 sequence,QByteArrayView payload);
    QList<QByteArray> packets(qint64 nowMs);
    QList<StreamData> receive(QByteArrayView wire,qint64 nowMs);
    bool failed() const {return failed_;}
    bool encrypted() const {return outgoing_.has_value();}
    bool idle() const {return sent_.isEmpty();}
    quint64 authenticatedPackets() const {return authenticated_;}
    quint64 authenticatedAcknowledgments() const {return authenticatedAcks_;}
private:
    struct Sent {quint32 sequence{};QByteArray wire;qint64 due{};int attempts{};};
    struct Part {DatagramFrame frame;bool authenticated{};};
    quint32 localTag_,remoteTag_,nextOut_,nextIn_,lastAck_;
    std::optional<StreamCrypto> outgoing_,incoming_;
    quint64 nextPosition_{},remotePosition_{},authenticated_{},authenticatedAcks_{};
    QList<Sent> sent_;
    QMap<quint32,Part> received_;
    QByteArray assembly_;
    quint16 assemblyChannel_{};quint8 assemblyType_{};
    bool assembling_{},assemblyAuthenticated_{},ackPending_{},failed_{};
    qint64 lastNow_{-1},assemblyStarted_{-1};
    bool clock(qint64 now);
    std::optional<QByteArray> encode(quint8 type,quint8 flags,QByteArray payload);
    std::optional<quint64> expand(quint32 low) const;
};
}
