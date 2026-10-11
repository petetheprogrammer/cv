#include "registration.h"
#include "crypto.h"
#include "discovery.h"
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkDatagram>
#include <QTcpSocket>
#include <QUdpSocket>
#include <QStringDecoder>
#include <limits>

namespace apollo::remote {
namespace {
// Fixed PS5 protocol parameters, selectors 1 and 8. Public wire-format facts
// referenced from chiaki-ng v1.10.0 rpcrypt.c/regist.c, not private user keys.
// See docs/apollo-native-remote-play.md for provenance and distribution limits.
const auto PinMask = QByteArray::fromHex("d860e146bdb0bd94b460070bb14fe723");
const auto NonceMask = QByteArray::fromHex("a83761b527fc076e62433aa701958a85");
const auto IvDomain = QByteArray::fromHex("464687b349ca8ce859c5270f5d7a69d6");
constexpr QByteArrayView ClientType("dabfa2ec873de5839bee8d3f4c0239c4282c07c25c6077a2931afcf0adc0d34f");

bool validInput(const PairingInput& input) {
    if (!privateConsoleAddress(input.console) || input.accountId.size() != 8 || input.pin.size() != 8) return false;
    for (auto c : input.pin) if (c < u'0' || c > u'9') return false;
    return true;
}
bool hex(const QByteArray& value, qsizetype minimum, qsizetype maximum) {
    if (value.size() < minimum * 2 || value.size() > maximum * 2 || value.size() % 2) return false;
    for (auto c : value) if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F') || (c >= 'a' && c <= 'f'))) return false;
    return true;
}
bool validCredentials(const PairingCredentials& c) {
    if (!privateConsoleAddress(c.console) || c.accountId.size() != 8 || c.consoleMac.size() != 6 ||
        c.registrationKey.size() != 16 || c.sessionKey.size() != 16 || c.nickname.size() > 128) return false;
    for (auto ch : c.nickname) if (ch.isNull() || ch.category() == QChar::Other_Control) return false;
    return true;
}
std::optional<QMap<QByteArray,QByteArray>> fields(const QByteArray& body) {
    if (body.isEmpty() || body.size() > 4096 || body.contains('\0')) return {};
    auto lines = body.split('\n');
    if (lines.size() > 32 || !lines.back().isEmpty()) return {};
    lines.removeLast();
    QMap<QByteArray,QByteArray> result;
    for (auto line : lines) {
        if (!line.endsWith('\r')) return {};
        line.chop(1);
        if (line.isEmpty()) continue;
        const auto colon = line.indexOf(':');
        if (colon < 1 || line.size() > 1024) return {};
        const auto name = line.first(colon).toLower();
        for (auto c : name) if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) return {};
        for (auto c : line.sliced(colon + 1)) if (static_cast<unsigned char>(c) < 32 || c == 127) return {};
        if (result.contains(name)) return {};
        result.insert(name, line.sliced(colon + 1).trimmed());
    }
    return result;
}
}

bool registrationDiscoveryReply(QByteArrayView bytes, const QHostAddress& sender,
    quint16 senderPort, const QHostAddress& requested) {
    // Actual PS5 replies contain additional bytes after RES3. This is an
    // unauthenticated discovery hint; only the later PIN exchange can pair.
    return privateConsoleAddress(requested) && sender == requested && senderPort == 9295 &&
        bytes.size() >= 4 && bytes.size() <= 256 && bytes.first(4) == QByteArrayView("RES3");
}

std::optional<RegistrationMessage> encodeRegistration(const PairingInput& input,
    QByteArrayView nonce, QByteArray padding) {
    if (!validInput(input) || nonce.size() != 16 || padding.size() != 480) return {};
    // Pin-mask selection is explicit; random padding must agree with it.
    padding[0] = static_cast<char>((static_cast<unsigned char>(padding[0]) & 7) | (8 << 3));
    padding[397] = static_cast<char>((static_cast<unsigned char>(padding[397]) & 0xe0) | 1);
    QByteArray key = PinMask;
    const auto pin = input.pin.toUInt();
    for (int i = 0; i < 4; ++i) key[12 + i] ^= static_cast<char>(pin >> (24 - i * 8));
    QByteArray transformed(16, '\0');
    for (int i = 0; i < 16; ++i) {
        transformed[i] = static_cast<char>((static_cast<unsigned char>(nonce[i]) ^
            static_cast<unsigned char>(NonceMask[i])) - 45 + i);
    }
    padding.replace(199, 8, transformed.sliced(8, 8));
    padding.replace(401, 8, transformed.first(8));
    const auto iv = crypto::hmacSha256(IvDomain, nonce.toByteArray() + QByteArray(8, '\0')).first(16);
    const auto inner = QByteArray("Client-Type: ") + ClientType.toByteArray() +
        "\r\nNp-AccountId: " + input.accountId.toBase64() + "\r\n";
    const auto encrypted = crypto::aesCfb128(key, iv, inner, true);
    if (!encrypted) return {};
    return RegistrationMessage{padding + *encrypted, key, iv};
}

std::optional<PairingCredentials> decodeRegistration(const PairingInput& input,
    const RegistrationMessage& message, const HttpResponse& response) {
    if (!validInput(input) || response.status != 200 || !response.trailing.isEmpty() ||
        response.body.isEmpty() || response.body.size() > 4096) return {};
    if (response.headers.contains("rp-version") && response.headers.value("rp-version") != "1.0") return {};
    const auto plaintext = crypto::aesCfb128(message.cipherKey, message.iv, response.body, false);
    if (!plaintext) return {};
    const auto values = fields(*plaintext);
    if (!values) return {};
    const auto mac = values->value("ps5-mac"), registration = values->value("ps5-registkey"), key = values->value("rp-key");
    if (!hex(mac, 6, 6) || !hex(registration, 1, 16) || !hex(key, 16, 16)) return {};
    bool typeOk{};
    const auto type = values->value("rp-keytype").toULongLong(&typeOk, 0);
    if (!typeOk || type > std::numeric_limits<quint32>::max()) return {};
    QStringDecoder decoder(QStringDecoder::Utf8);
    const QString name = decoder(values->value("ps5-nickname"));
    if (decoder.hasError()) return {};
    auto registrationBytes = QByteArray::fromHex(registration);
    registrationBytes.resize(16, '\0');
    PairingCredentials credentials{input.console, input.accountId, QByteArray::fromHex(mac),
        registrationBytes, QByteArray::fromHex(key), static_cast<quint32>(type), name};
    if (!validCredentials(credentials)) return {};
    return credentials;
}

QByteArray encodeCredentials(const PairingCredentials& c) {
    if (!validCredentials(c)) return {};
    return QJsonDocument(QJsonObject{{"schema",1}, {"console",c.console.toString()},
        {"account",QString::fromLatin1(c.accountId.toHex())}, {"mac",QString::fromLatin1(c.consoleMac.toHex())},
        {"registration",QString::fromLatin1(c.registrationKey.toHex())}, {"session",QString::fromLatin1(c.sessionKey.toHex())},
        {"keyType",static_cast<qint64>(c.keyType)}, {"nickname",c.nickname}}).toJson(QJsonDocument::Compact);
}

std::optional<PairingCredentials> decodeCredentials(const QByteArray& record) {
    if (record.size() > 4096) return {};
    const auto document = QJsonDocument::fromJson(record);
    if (!document.isObject()) return {};
    const auto object = document.object();
    if (object.size() != 8 || object.value("schema").toInt(-1) != 1) return {};
    const auto account = object.value("account").toString().toLatin1();
    const auto mac = object.value("mac").toString().toLatin1();
    const auto registration = object.value("registration").toString().toLatin1();
    const auto session = object.value("session").toString().toLatin1();
    const auto type = object.value("keyType").toInteger(-1);
    if (!hex(account,8,8) || !hex(mac,6,6) || !hex(registration,16,16) || !hex(session,16,16) ||
        type < 0 || type > std::numeric_limits<quint32>::max() || !object.value("nickname").isString()) return {};
    PairingCredentials c{QHostAddress(object.value("console").toString()), QByteArray::fromHex(account),
        QByteArray::fromHex(mac), QByteArray::fromHex(registration), QByteArray::fromHex(session),
        static_cast<quint32>(type), object.value("nickname").toString()};
    if (!validCredentials(c)) return {};
    return c;
}

std::optional<PairingCredentials> registerConsole(const PairingInput& input,
    const std::atomic_bool& cancel, QString& error) {
    error.clear();
    if (!validInput(input)) { error = "Enter the console's private IPv4 address, account ID and eight-digit Pair Device code."; return {}; }
    if (cancel) { error = "Pairing canceled."; return {}; }
    const auto nonce = crypto::randomBytes(16), padding = crypto::randomBytes(480);
    if (!nonce || !padding) { error = "Windows could not prepare pairing encryption."; return {}; }
    const auto message = encodeRegistration(input, *nonce, *padding);
    if (!message) { error = "Could not prepare the PS5 pairing request."; return {}; }
    QElapsedTimer timer; timer.start();
    const auto remaining = [&] { return static_cast<int>(std::max<qint64>(0, 10000 - timer.elapsed())); };
    QUdpSocket search;
    if (!search.bind(QHostAddress(QHostAddress::AnyIPv4), 9295, QAbstractSocket::DontShareAddress)) {
        error = "Local pairing port 9295 is busy. Close other Remote Play pairing attempts and retry."; return {};
    }
    if (search.writeDatagram(QByteArray("SRC3\0",5), input.console, 9295) != 5) {
        error = "Could not contact the PS5 pairing service."; return {};
    }
    bool found{};
    while (!cancel && timer.elapsed() < 3000) {
        if (!search.hasPendingDatagrams()) search.waitForReadyRead(50);
        for (int count = 0; count < 64 && !cancel && search.hasPendingDatagrams(); ++count) {
            if (search.pendingDatagramSize() > 256) { search.receiveDatagram(0); continue; }
            const auto datagram = search.receiveDatagram(256);
            if (registrationDiscoveryReply(datagram.data(), datagram.senderAddress(), datagram.senderPort(), input.console)) { found = true; break; }
        }
        if (found) break;
    }
    search.close();
    if (cancel) { error = "Pairing canceled."; return {}; }
    if (!found) { error = "PS5 pairing did not answer. Keep Settings → System → Remote Play → Pair Device open."; return {}; }
    QTcpSocket socket;
    socket.setReadBufferSize(HttpResponseParser::HeaderLimit + HttpResponseParser::BodyLimit);
    socket.connectToHost(input.console, 9295);
    socket.waitForConnected(std::min(3000, remaining()));
    if (cancel || socket.state() != QAbstractSocket::ConnectedState) { error = cancel ? "Pairing canceled." : "PS5 pairing connection failed."; return {}; }
    const auto request = QByteArray("POST /sie/ps5/rp/sess/rgst HTTP/1.1\r\nHost: ") +
        socket.localAddress().toString().toLatin1() + "\r\nUser-Agent: remoteplay Windows\r\nConnection: close\r\nContent-Length: " +
        QByteArray::number(message->body.size()) + "\r\nRP-Version: 1.0\r\n\r\n" + message->body;
    if (socket.write(request) != request.size()) { error = "Could not send the PS5 pairing request."; return {}; }
    HttpResponseParser parser;
    while (!cancel && remaining() > 0 && parser.state() == ParseState::NeedMore) {
        if (socket.bytesToWrite()) socket.waitForBytesWritten(std::min(50, remaining()));
        if (!socket.bytesAvailable()) socket.waitForReadyRead(std::min(50, remaining()));
        if (socket.bytesAvailable()) parser.feed(socket.readAll());
        if (socket.state() == QAbstractSocket::UnconnectedState) { parser.endOfStream(); break; }
    }
    socket.abort();
    if (cancel) { error = "Pairing canceled."; return {}; }
    if (parser.state() != ParseState::Complete) { error = "PS5 pairing reply was incomplete or invalid. Get a fresh Pair Device code and retry."; return {}; }
    const auto& response = *parser.response();
    if (response.status != 200) { error = QString("PS5 declined pairing (HTTP %1). Check the account ID and get a fresh Pair Device code.").arg(response.status); return {}; }
    auto result = decodeRegistration(input, *message, response);
    if (!result) error = "PS5 returned an unsupported pairing response. No credentials were saved.";
    return result;
}
}
