#include "control.h"
#include "stream_session.h"
#include "usb_controller.h"
#include "receiver.h"
#ifdef _WIN32
#include <windows.h>
#include <mmsystem.h>
#endif
#include "crypto.h"
#include "discovery.h"
#include "session_parameters.h"
#include "datagram.h"
#include <QElapsedTimer>
#include <QNetworkDatagram>
#include <QUdpSocket>
#include <QtEndian>
#include <QThread>
#include <algorithm>

namespace apollo::remote {
namespace {
const auto IvDomain = QByteArray::fromHex("464687b349ca8ce859c5270f5d7a69d6");
constexpr auto CounterEnd = std::numeric_limits<quint64>::max();
bool validKeys(const SessionSecrets& secrets) { return secrets.cipherKey.size() == 16 && secrets.ivSeed.size() == 16; }
bool validCredentials(const PairingCredentials& c) {
    return privateConsoleAddress(c.console) && c.registrationKey.size() == 16 && c.sessionKey.size() == 16;
}
std::optional<QByteArray> base64(const QByteArray& value, qsizetype size) {
    const auto decoded = QByteArray::fromBase64Encoding(value,QByteArray::AbortOnBase64DecodingErrors);
    if (!decoded || decoded.decoded.size() != size || decoded.decoded.toBase64() != value) return {};
    return decoded.decoded;
}
bool supported(const HttpResponse& r) {
    return r.status == 200 && r.body.isEmpty() &&
        (!r.headers.contains("rp-version") || r.headers.value("rp-version") == "1.0");
}
QByteArray requestPrefix(const PairingCredentials& c, const char* path, bool keepAlive) {
    return QByteArray("GET ") + path + " HTTP/1.1\r\nHost: " + c.console.toString().toLatin1() +
        ":9295\r\nUser-Agent: remoteplay Windows\r\nConnection: " + (keepAlive ? "keep-alive" : "close") +
        "\r\nContent-Length: 0\r\nRP-Version: 1.0\r\n";
}
std::optional<HttpResponse> exchange(QTcpSocket& socket, const QHostAddress& console,
    const QByteArray& request, const std::atomic_bool& cancel, QString& error) {
    if (cancel) { error = "Connection canceled."; return {}; }
    socket.setReadBufferSize(65536);
    socket.connectToHost(console,9295);
    if (!socket.waitForConnected(3000)) { error = "Cannot connect to the PS5. Keep it awake and close other Remote Play sessions."; return {}; }
    socket.setSocketOption(QAbstractSocket::LowDelayOption,1);
    if (cancel) { error = "Connection canceled."; return {}; }
    if (socket.write(request) != request.size()) { error = "Could not send the session request."; return {}; }
    QElapsedTimer deadline; deadline.start();
    while (socket.bytesToWrite() && !cancel && deadline.elapsed() < 5000) socket.waitForBytesWritten(50);
    HttpResponseParser parser(HttpResponseParser::BodyMode::SessionHeadersOnly);
    qsizetype receivedBytes=0;
    while (!cancel && deadline.elapsed() < 5000 && parser.state() == ParseState::NeedMore) {
        if (socket.bytesAvailable()) {const auto part=socket.read(8192);receivedBytes+=part.size();parser.feed(part);}
        else if (socket.state() == QAbstractSocket::UnconnectedState) { parser.endOfStream(); break; }
        else socket.waitForReadyRead(50);
    }
    if (cancel) error = "Connection canceled.";
    else if (parser.state() != ParseState::Complete) error = QString("PS5 response failed: %1 (%2 bytes received).").arg(parser.error()).arg(receivedBytes);
    else return *parser.response();
    return {};
}
}

std::optional<SessionSecrets> SessionSecrets::derive(QByteArrayView nonce, QByteArrayView pairingKey) {
    if (nonce.size() != 16 || pairingKey.size() != 16) return {};
    SessionSecrets result{QByteArray(16,'\0'),QByteArray(16,'\0')};
    const auto& ivMask = parameters::IvMasks[static_cast<unsigned char>(nonce[0]) >> 3];
    const auto& keyMask = parameters::KeyMasks[static_cast<unsigned char>(nonce[7]) >> 3];
    for (int i = 0; i < 16; ++i) {
        const auto n = static_cast<unsigned char>(nonce[i]);
        result.ivSeed[i] = static_cast<char>(static_cast<unsigned char>(n - 45 - i) ^ ivMask[i]);
        result.cipherKey[i] = static_cast<char>(static_cast<unsigned char>(static_cast<unsigned char>(pairingKey[i]) + 24 + i) ^ n ^ keyMask[i]);
    }
    return result;
}

std::optional<QByteArray> SessionSecrets::transform(QByteArrayView bytes, quint64 counter, bool encrypt) const {
    if (!validKeys(*this) || bytes.size() > 65536) return {};
    auto context = ivSeed;
    QByteArray number(8,'\0'); qToBigEndian(counter,number.data()); context += number;
    const auto iv = crypto::hmacSha256(IvDomain,context).first(16);
    return crypto::aesCfb128(cipherKey,iv,bytes,encrypt);
}

ControlCodec::ControlCodec(SessionSecrets secrets, quint64 outgoing, quint64 incoming)
    : secrets_(std::move(secrets)), outgoing_(outgoing), incoming_(incoming) {
    if (!validKeys(secrets_)) fail();
}
void ControlCodec::fail() { failed_ = true; buffer_.fill('\0'); buffer_.clear(); }

std::optional<QByteArray> ControlCodec::encode(quint16 type, QByteArrayView payload) {
    if (failed_) return {};
    if (payload.size() > PayloadLimit || (!payload.empty() && outgoing_ == CounterEnd)) { fail(); return {}; }
    QByteArray frame(8,'\0');
    qToBigEndian(static_cast<quint32>(payload.size()),frame.data()); qToBigEndian(type,frame.data()+4);
    if (!payload.empty()) {
        auto encrypted = secrets_.transform(payload,outgoing_,true);
        if (!encrypted) { fail(); return {}; }
        ++outgoing_; frame += *encrypted;
    }
    return frame;
}

std::optional<QList<ControlMessage>> ControlCodec::feed(QByteArrayView bytes) {
    if (failed_) return {};
    if (bytes.size() > 65536 || buffer_.size() + bytes.size() > 65536 + PayloadLimit + 8) { fail(); return {}; }
    buffer_.append(bytes.data(),bytes.size());
    QList<ControlMessage> result;
    qsizetype consumed = 0;
    while (buffer_.size() - consumed >= 8) {
        const auto* p = buffer_.constData() + consumed;
        const auto length = qFromBigEndian<quint32>(p);
        if (length > PayloadLimit || p[6] || p[7]) { fail(); return {}; }
        if (buffer_.size() - consumed < 8 + length) break;
        ControlMessage message{qFromBigEndian<quint16>(p+4),{}};
        if (length) {
            if (incoming_ == CounterEnd) { fail(); return {}; }
            auto decoded = secrets_.transform(QByteArrayView(p+8,length),incoming_,false);
            if (!decoded) { fail(); return {}; }
            message.payload = std::move(*decoded); ++incoming_;
        }
        result.push_back(std::move(message)); consumed += 8 + length;
    }
    if (consumed) buffer_.remove(0,consumed);
    return result;
}
bool ControlCodec::finish() {
    if (!buffer_.isEmpty()) fail();
    return !failed_;
}

QByteArray sessionInitRequest(const PairingCredentials& credentials) {
    if (!validCredentials(credentials)) return {};
    auto key = credentials.registrationKey;
    const auto zero = key.indexOf('\0'); if (zero >= 0) key.truncate(zero);
    if (key.isEmpty()) return {};
    return requestPrefix(credentials,"/sie/ps5/rp/sess/init",false) + "RP-Registkey: " + key.toHex() + "\r\n\r\n";
}
std::optional<QByteArray> sessionNonce(const HttpResponse& response) {
    if (!supported(response) || !response.trailing.isEmpty()) return {};
    return base64(response.headers.value("rp-nonce"),16);
}
QString sessionResponseError(const HttpResponse& response) {
    if (response.status != 200) {
        QString detail;
        const auto value = response.headers.value("rp-application-reason");
        bool parsed = false;
        quint32 reason = 0;
        if (!value.isEmpty() && value.size() <= 10) reason = value.toUInt(&parsed,16);
        if (parsed) {
            switch (reason) {
            case 0x80108b10: detail = "Another Remote Play session is using the PS5. Disconnect that session and retry."; break;
            case 0x80108b15: detail = "The PS5 reports that its Remote Play service failed. Restart the console's Remote Play service and retry."; break;
            case 0x80108b11: detail = "The PS5 reports a Remote Play protocol-version mismatch."; break;
            case 0x80108b02: detail = "The PS5 rejected the PSN account identifier."; break;
            case 0x80108b09: detail = "The PS5 rejected this registration."; break;
            default: detail = QString("PS5 reason 0x%1.").arg(reason,8,16,QChar('0')); break;
            }
        } else detail = "The PS5 did not supply a recognized failure code.";
        return QString("Session setup refused (HTTP %1). %2").arg(response.status).arg(detail);
    }
    if (!response.body.isEmpty() || !response.trailing.isEmpty()) return "Session setup returned unexpected bytes after its headers.";
    if (response.headers.contains("rp-version") && response.headers.value("rp-version") != "1.0")
        return "The PS5 returned an unsupported Remote Play protocol version.";
    if (!response.headers.contains("rp-nonce")) return "The PS5 response is missing its session nonce.";
    if (!base64(response.headers.value("rp-nonce"),16)) return "The PS5 returned a malformed session nonce.";
    return {};
}
std::optional<QByteArray> controlRequest(const PairingCredentials& credentials,
    const SessionSecrets& secrets, QByteArrayView deviceRandom) {
    if (!validCredentials(credentials) || !validKeys(secrets) || deviceRandom.size() != 16) return {};
    const auto device = QByteArray::fromHex("00180000000700400080") + deviceRandom.toByteArray() + QByteArray(6,'\0');
    const QByteArray clear[] = {credentials.registrationKey,device,QByteArray("Win10.0.0\0",10),
        QByteArray(4,'\0'),QByteArray::fromHex("01000000")};
    const QByteArray names[] = {"RP-Auth", "RP-Did", "RP-OSType", "RP-StartBitrate", "RP-StreamingType"};
    auto request = requestPrefix(credentials,"/sie/ps5/rp/sess/ctrl",true);
    for (int i = 0; i < 5; ++i) {
        const auto encoded = secrets.transform(clear[i],i,true);
        if (!encoded) return {};
        request += names[i] + ": " + encoded->toBase64() + "\r\n";
    }
    request += "RP-ControllerType: 3\r\nRP-ClientType: 11\r\nRP-ConPath: 1\r\n\r\n";
    return request;
}
bool controlResponseAccepted(const HttpResponse& response, const SessionSecrets& secrets) {
    if (!supported(response)) return false;
    if (response.headers.contains("rp-prohibit") && response.headers.value("rp-prohibit") != "0") return false;
    const auto encrypted = base64(response.headers.value("rp-server-type"),16);
    if (!encrypted) return false;
    const auto serverType = secrets.transform(*encrypted,0,false);
    return serverType && static_cast<unsigned char>((*serverType)[0]) == 2;
}
bool validSessionId(QByteArrayView payload) {
    // Length-prefixed identifier, not a fixed 0x4a marker. The real PS5's
    // current firmware returns 16 characters; older references use 74.
    if (payload.size() < 17 || payload.size() > 79 ||
        static_cast<unsigned char>(payload[0]) != payload.size()-1) return false;
    return std::all_of(payload.begin()+1,payload.end(),[](unsigned char c) {
        return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
    });
}
SessionIdResult acceptSessionId(QByteArray& stored, QByteArrayView payload) {
    if (!validSessionId(payload)) return SessionIdResult::Rejected;
    if (!stored.isEmpty()) return QByteArrayView(stored) == payload ? SessionIdResult::Duplicate : SessionIdResult::Rejected;
    stored = payload.toByteArray(); return SessionIdResult::First;
}

ControlProbeResult probeControl(const PairingCredentials& credentials,
    const std::atomic_bool& cancel, const ControlProgress& progress, bool checkDatagram,bool checkStream,bool manual,const ControllerOutput& output,const PlaybackHooks* playback) {
    const bool applicationOutput=bool(output) || playback;
    manual=manual || applicationOutput;
    checkStream=checkStream || manual;
    checkDatagram=checkDatagram || checkStream;
    ControlProbeResult result;
    const auto status = [&](const QString& text) { if (progress) progress(text); };
    const auto fail = [&](const QString& error) { result.accepted = false; result.error = error; return result; };
    std::optional<UsbController> usb;
    Receiver manualReceiver;
    if(manual) {if(!playback){usb.emplace();if(!usb->open(result.error)) return result;}manualReceiver.reset(Profile::None);}
#ifdef _WIN32
    struct TimerResolution {bool active;explicit TimerResolution(bool enabled):active(enabled && timeBeginPeriod(1)==TIMERR_NOERROR){} ~TimerResolution(){if(active)timeEndPeriod(1);}} timerResolution(manual);
#endif
    if (cancel) return fail("Connection canceled.");
    const auto init = sessionInitRequest(credentials);
    if (init.isEmpty()) return fail("This pairing record is not valid for a local PS5 connection.");
    status("Requesting a fresh PS5 session...");
    QTcpSocket first;
    const auto initResponse = exchange(first,credentials.console,init,cancel,result.error);
    first.abort();
    if (!initResponse) {result.error.prepend("Session initialization: ");return result;}
    const auto nonce = sessionNonce(*initResponse);
    if (!nonce) return fail(sessionResponseError(*initResponse));
    const auto secrets = SessionSecrets::derive(*nonce,credentials.sessionKey);
    const auto random = crypto::randomBytes(16);
    if (!secrets || !random) return fail("Could not prepare session encryption.");
    const auto request = controlRequest(credentials,*secrets,*random);
    if (!request) return fail("Could not encode the session request.");
    // The console's init response precedes readiness of its control handler.
    // Reference clients also yield between these two separate connections.
    // A bounded worker-thread gap avoids racing that handoff; never blocks UI.
    QThread::msleep(50);
    status("Opening the encrypted PS5 control channel...");
    QTcpSocket control;
    const auto response = exchange(control,credentials.console,*request,cancel,result.error);
    if (!response) {result.error.prepend("Control connection: ");return result;}
    if (!controlResponseAccepted(*response,*secrets)) return fail("The PS5 did not accept the encrypted control connection, or Remote Play is prohibited.");
    ControlCodec codec(*secrets);
    auto pending = response->trailing;
    bool haveId = false;
    QByteArray sessionIdentifier;
    QUdpSocket datagram;
    std::optional<DatagramHandshake> handshake;
    std::optional<StreamSession> stream;
    quint32 localTag=0;
    bool cancellationSent=false;
    qint64 manualStatusAt=0;
    qint64 trafficWindow=0;int windowPackets=0,windowMessages=0;
    int datagramCount=0;
    QElapsedTimer limit, acceptedAt; limit.start();
    while (applicationOutput || limit.elapsed() < (manual?125000:checkStream?35000:15000)) {
        if(!haveId && limit.elapsed()>=15000) return fail("The PS5 did not send a valid session identifier in time.");
        if(limit.elapsed()-trafficWindow>=1000) {trafficWindow=limit.elapsed();windowPackets=windowMessages=0;}
        const bool stopping=cancel || (manual && !applicationOutput && limit.elapsed()>=120000);
        if(stopping && !stream) return fail("Connection canceled.");
        if(stopping && stream && !cancellationSent) {stream->cancel(limit.elapsed());cancellationSent=true;}
        core::ControllerState physical;
        quint64 physicalAt=0;
        if(playback && playback->controller && !cancellationSent) {
            const auto reading=playback->controller();
            const auto nowNs=static_cast<quint64>(limit.nsecsElapsed());
            if(reading.ageNs<100'000'000 && core::validState(reading.state)) {
                physical=reading.state;physicalAt=nowNs>reading.ageNs?nowNs-reading.ageNs:1;
                physical.timestampNs=physicalAt;
            }
        }
        if(usb && !cancellationSent) {
            physical=usb->poll(static_cast<quint64>(limit.nsecsElapsed()));result.usbReports=usb->reportCount();
            physicalAt=usb->receivedAt();
            if(!usb->error().isEmpty()) {
                if(stream) {stream->cancel(limit.elapsed());cancellationSent=true;status(usb->error()+" Releasing inputs and disconnecting...");}
                else return fail(usb->error());
            }
        }
        if (!pending.isEmpty()) {
            const auto messages = codec.feed(pending); pending.clear();
            if (!messages) return fail("The PS5 sent an unsupported control frame.");
            for (const auto& message : *messages) {
                if(result.messages<std::numeric_limits<int>::max()) ++result.messages;
                if (++windowMessages > 64) return fail("The PS5 sent too many control messages.");
                if (message.type == 4) return fail("The PS5 requires its user login passcode. Unlock that account on the console, then try again.");
                if (message.type == 5 && (message.payload.size()!=1 || message.payload[0]!=0))
                    return fail("The PS5 did not confirm successful console-account login.");
                if (message.type == 0x33) {
                    const auto idResult = acceptSessionId(sessionIdentifier,message.payload);
                    if (idResult == SessionIdResult::Duplicate) continue;
                    if (idResult == SessionIdResult::Rejected) return fail(QString("Unsupported or conflicting session identifier (%1 bytes; marker %2). No identifier text was logged.")
                        .arg(message.payload.size()).arg(message.payload.isEmpty() ? -1 : static_cast<unsigned char>(message.payload[0])));
                    haveId = true; acceptedAt.start();
                    if (checkDatagram) {
                        const auto tagBytes=crypto::randomBytes(4);
                        if(!tagBytes || !datagram.bind(QHostAddress(QHostAddress::AnyIPv4),0))
                            return fail("Could not prepare the local controller-transport test.");
                        auto tag=qFromBigEndian<quint32>(tagBytes->constData());
                        if(!tag) tag=1;
                        localTag=tag;
                        datagram.setReadBufferSize(playback?4*1024*1024:512*1024);
                        if(playback) datagram.setSocketOption(QAbstractSocket::ReceiveBufferSizeSocketOption,4*1024*1024);
                        handshake.emplace(credentials.console,9296,tag);
                        status("PS5 accepted Apollo's control session. Checking the UDP controller-transport handshake; no inputs are sent...");
                    } else status("PS5 accepted Apollo's control session. Checking heartbeats; controller output remains off...");
                } else if (message.type == 0xfe) {
                    if (!message.payload.isEmpty()) return fail("The PS5 returned an unsupported heartbeat.");
                    const auto reply = codec.encode(0x1fe,{});
                    if (!reply || control.write(*reply) != reply->size()) return fail("Could not reply to the PS5 heartbeat.");
                    control.flush(); ++result.heartbeats;
                }
            }
        }
        if (handshake) {
            if(const auto packet=handshake->next(limit.elapsed())) {
                if(datagram.writeDatagram(*packet,credentials.console,9296)!=packet->size())
                    return fail("Could not send the controller-transport handshake.");
            }
            for(int batch=0;batch<64 && datagram.hasPendingDatagrams();++batch) {
                if(++windowPackets>20000 || (!applicationOutput && ++datagramCount>(manual?1000000:checkStream?200000:1024))) return fail("Too many UDP packets arrived during the transport test.");
                if(datagram.pendingDatagramSize()>DatagramLimit) {datagram.receiveDatagram(0);continue;}
                const auto packet=datagram.receiveDatagram(DatagramLimit);
                if(packet.senderAddress()!=credentials.console || packet.senderPort()!=9296) continue;
                if(stream) stream->receive(packet.data(),limit.elapsed());
                else {
                    handshake->receive(packet.data(),packet.senderAddress(),packet.senderPort(),limit.elapsed());
                    if(checkStream && handshake->state()==DatagramHandshake::State::CookieExchanged) {
                        result.datagramCookieExchanged=true;
                        stream.emplace(localTag,handshake->peer()->remoteTag,*secrets,QByteArrayView(sessionIdentifier).sliced(1),limit.elapsed(),manual,playback);
                        status("UDP handshake passed. Authenticating the PS5 stream; controller inputs remain off...");
                    }
                }
            }
            if(handshake->state()==DatagramHandshake::State::Failed)
                return fail("The encrypted control connection succeeded, but the UDP controller-transport handshake timed out.");
            if(!checkStream && handshake->state()==DatagramHandshake::State::CookieExchanged) {
                result.accepted=true;result.datagramCookieExchanged=true;
                control.abort(); return result;
            }
        }
        if(stream) {
            if((usb || playback) && stream->manualReady()) {
                const auto nowNs=static_cast<quint64>(limit.nsecsElapsed());
                const auto send=[&](const core::ControllerState& state) {
                    if(!stream->controller(state,limit.elapsed())) return false;
                    // Keep application cancellation/profile changes serialized
                    // through the actual write, not just state calculation.
                    for(const auto& packet:stream->packets(limit.elapsed()))
                        if(datagram.writeDatagram(packet,credentials.console,9296)!=packet.size()) return false;
                    return stream->state()!=StreamSession::State::Failed;
                };
                const auto age=physicalAt && nowNs>=physicalAt?nowNs-physicalAt:std::numeric_limits<quint64>::max();
                if(output ? !output(physical,age,send) : !send(manualReceiver.tick(physical,nowNs,physicalAt)))
                    return fail("Controller feedback could not be prepared or sent.");
                result.manualControllerSession=true;
                if(!applicationOutput && limit.elapsed()>=manualStatusAt) {
                    status(QString("Manual USB controller forwarding is active (%1 reports). Release all controls once, then try D-pad left/right on the PS5 home screen. Scripts are off. Press Stop test to disconnect.").arg(result.usbReports));
                    manualStatusAt=limit.elapsed()+1000;
                }
            }
            for(const auto& packet:stream->packets(limit.elapsed()))
                if(datagram.writeDatagram(packet,credentials.console,9296)!=packet.size()) return fail("Could not send the streaming negotiation.");
            if(!result.streamKeysVerified && stream->keysVerified()) status("PS5 streaming keys verified. Waiting for the authenticated stream description...");
            if(!result.streamInfoAccepted && stream->infoAccepted()) status(playback?"Connected to PS5 — release the controller once to enable input.":"Authenticated PS5 stream accepted. Checking acknowledgments, then disconnecting; no controller inputs are sent...");
            result.streamKeysVerified=stream->keysVerified();result.streamInfoAccepted=stream->infoAccepted();
            result.authenticatedDatagrams=stream->authenticatedPackets();result.authenticatedAcknowledgments=stream->authenticatedAcknowledgments();
            if(stream->state()==StreamSession::State::Failed) return fail(stream->error());
            if(stream->state()==StreamSession::State::Complete) {
                result.accepted=true;result.streamAccepted=true;control.abort();return result;
            }
        }
        if (haveId && !checkDatagram && acceptedAt.elapsed() >= 6000) {
            if (!codec.finish()) return fail("The control test ended with an incomplete message.");
            result.accepted = true; control.abort(); return result;
        }
        if (control.bytesAvailable()) pending = control.read(8192);
        else if (control.state() == QAbstractSocket::UnconnectedState) {
            if(stream && stream->state()==StreamSession::State::Closing) QThread::msleep(2);
            else return fail("The PS5 closed the control session before the test completed.");
        }
        else control.waitForReadyRead(manual ? 2 : checkDatagram ? 10 : 50);
    }
    return fail(cancel ? "Connection canceled." : "The PS5 did not send a valid session identifier in time.");
}
}
