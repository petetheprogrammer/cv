#pragma once
#include "control.h"
#include <QList>

namespace apollo::remote::stream {
// Small bounded protobuf wire reader. No recursive or generated-code parser;
// each supported nested message is inspected explicitly at its own boundary.
constexpr qsizetype MessageLimit = 8192;
struct Field { quint32 number{}; quint8 wire{}; quint64 integer{}; QByteArray bytes; };
using Fields = QList<Field>;
std::optional<Fields> fields(QByteArrayView bytes);
const Field* one(const Fields& fields,quint32 number,quint8 wire);
QByteArray integer(quint32 field,quint64 value);
QByteArray bytes(quint32 field,QByteArrayView value);
struct Message { quint32 type{}; Fields fields; };
std::optional<Message> decode(QByteArrayView bytes);
std::optional<QByteArray> launchSpec(const SessionSecrets& secrets,QByteArrayView handshakeKey,bool playback=false);
std::optional<QByteArray> big(QByteArrayView sessionId,QByteArrayView launch,
    QByteArrayView publicKey,QByteArrayView signature);
struct Bang { QByteArray publicKey,signature; };
std::optional<Bang> bang(const Message& message);
bool validStreamInfo(const Message& message);
std::optional<MediaDescription> mediaDescription(const Message& message);
QByteArray heartbeat();
QByteArray streamInfoAck();
QByteArray controllerConnection(bool connected);
QByteArray disconnect();
}
