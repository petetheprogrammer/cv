#include "datagram.h"
#include "discovery.h"
#include <QtEndian>
#include <limits>

namespace apollo::remote {
namespace {
constexpr quint32 ReceiveWindow = 0x19000;
constexpr quint16 Streams = 100;
bool knownType(quint8 type) { return type == 0 || type == 1 || type == 2 || type == 3 || type == 10 || type == 11; }
}
std::optional<DatagramFrame> decodeDatagram(QByteArrayView wire, quint32 expectedTag) {
    if (wire.size() < 17 || wire.size() > DatagramLimit || wire[0] != 0) return {};
    const auto* bytes = wire.data();
    const auto tag = qFromBigEndian<quint32>(bytes+1);
    const auto size = qFromBigEndian<quint16>(bytes+15);
    const auto type = static_cast<quint8>(bytes[13]);
    if (tag != expectedTag || size < 4 || size + 13 != wire.size() || !knownType(type)) return {};
    return DatagramFrame{tag,qFromBigEndian<quint32>(bytes+9),type,static_cast<quint8>(bytes[14]),
        wire.sliced(5,4).toByteArray(),wire.sliced(17).toByteArray()};
}
std::optional<QByteArray> encodeDatagram(const DatagramFrame& frame) {
    if (!knownType(frame.type) || frame.mac.size() != 4 || frame.payload.size() > DatagramLimit-17) return {};
    QByteArray wire(17,'\0');
    qToBigEndian(frame.tag,wire.data()+1);
    wire.replace(5,4,frame.mac);
    qToBigEndian(frame.keyPosition,wire.data()+9);
    wire[13]=static_cast<char>(frame.type); wire[14]=static_cast<char>(frame.flags);
    qToBigEndian(static_cast<quint16>(frame.payload.size()+4),wire.data()+15);
    wire+=frame.payload;
    return wire;
}
std::optional<DatagramInitAck> decodeInitAck(const DatagramFrame& frame) {
    if (frame.type != 2 || frame.flags || frame.keyPosition || frame.mac != QByteArray(4,'\0') || frame.payload.size() != 48) return {};
    const auto* p=frame.payload.constData();
    DatagramInitAck result{qFromBigEndian<quint32>(p),qFromBigEndian<quint32>(p+4),qFromBigEndian<quint32>(p+12),
        qFromBigEndian<quint16>(p+8),qFromBigEndian<quint16>(p+10),frame.payload.sliced(16,32)};
    if (!result.remoteTag || !result.receiveWindow || !result.outboundStreams || result.outboundStreams > Streams || result.inboundStreams < Streams) return {};
    return result;
}
DatagramHandshake::DatagramHandshake(QHostAddress console, quint16 port, quint32 localTag)
    : console_(std::move(console)), port_(port), localTag_(localTag) {
    if (!privateConsoleAddress(console_) || (port != 9296 && port != 9297) || !localTag) state_=State::Failed;
}
bool DatagramHandshake::checkTime(qint64 nowMs) {
    if (state_==State::Failed || state_==State::CookieExchanged) return false;
    if (nowMs < 0 || nowMs < lastNow_ || nowMs > std::numeric_limits<qint64>::max()-8000) { state_=State::Failed; return false; }
    lastNow_=nowMs;
    if (started_ < 0) started_=nowMs;
    if (nowMs-started_ >= 8000) { state_=State::Failed; return false; }
    return true;
}
std::optional<QByteArray> DatagramHandshake::next(qint64 nowMs) {
    if (!checkTime(nowMs) || nowMs < due_) return {};
    if (attempts_ >= 3) { state_=State::Failed; return {}; }
    ++attempts_; due_=nowMs+1000;
    DatagramFrame frame; frame.mac=QByteArray(4,'\0');
    if (state_==State::AwaitInit) {
        frame.type=1; frame.payload=QByteArray(16,'\0');
        auto* p=frame.payload.data(); qToBigEndian(localTag_,p); qToBigEndian(ReceiveWindow,p+4);
        qToBigEndian(Streams,p+8); qToBigEndian(Streams,p+10); qToBigEndian(localTag_,p+12);
    } else {
        frame.type=10; frame.tag=peer_->remoteTag; frame.payload=peer_->cookie;
    }
    return encodeDatagram(frame);
}
bool DatagramHandshake::receive(QByteArrayView bytes, const QHostAddress& sender, quint16 port, qint64 nowMs) {
    if (!checkTime(nowMs) || sender != console_ || port != port_ || attempts_ == 0) return false;
    const auto frame=decodeDatagram(bytes,localTag_);
    if (!frame) return false;
    if (state_==State::AwaitInit) {
        const auto peer=decodeInitAck(*frame);
        if (!peer) return false;
        peer_=peer; state_=State::AwaitCookie; attempts_=0; due_=nowMs; return true;
    }
    if (frame->type != 11 || frame->flags || frame->keyPosition || !frame->payload.isEmpty() || frame->mac != QByteArray(4,'\0')) return false;
    state_=State::CookieExchanged; return true;
}
}
