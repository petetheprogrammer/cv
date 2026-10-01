#include "bridge.h"

#include <QByteArray>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QPointer>
#include <QThread>
#include <QTimer>
#include <QUuid>
#include <QtEndian>
#include <algorithm>
#include <chrono>
#include <cmath>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace apollo::titan {
namespace {
constexpr qsizetype maximumFrameBytes = 4096;
constexpr qsizetype maximumBufferBytes = 8192;
constexpr std::uint64_t staleAfterMs = 250;
constexpr double maximumInteger = 9'007'199'254'740'991.0;

std::uint64_t nowNs() {
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
}

bool integer(const QJsonValue& value, double maximum, std::uint64_t& result) {
    if (!value.isDouble()) return false;
    const double number = value.toDouble();
    if (!std::isfinite(number) || number < 0 || number > maximum || std::floor(number) != number) return false;
    result = static_cast<std::uint64_t>(number);
    return true;
}

bool controller(const QJsonValue& value, core::ControllerState& result) {
    if (!value.isObject()) return false;
    const auto object = value.toObject();
    if (object.size() != 3 || !object.contains(QStringLiteral("buttons")) ||
        !object.value(QStringLiteral("sticks")).isArray() ||
        !object.value(QStringLiteral("triggers")).isArray()) return false;
    std::uint64_t buttons{};
    if (!integer(object.value(QStringLiteral("buttons")), 65535, buttons)) return false;
    result.buttons = static_cast<std::uint32_t>(buttons);
    const auto sticks = object.value(QStringLiteral("sticks")).toArray();
    const auto triggers = object.value(QStringLiteral("triggers")).toArray();
    if (sticks.size() != 4 || triggers.size() != 2) return false;
    for (qsizetype index = 0; index < sticks.size(); ++index) {
        if (!sticks[index].isDouble()) return false;
        const auto number = sticks[index].toDouble();
        if (!std::isfinite(number) || number < -1.0 || number > 1.0) return false;
        result.sticks[static_cast<std::size_t>(index)] = static_cast<float>(number);
    }
    for (qsizetype index = 0; index < triggers.size(); ++index) {
        if (!triggers[index].isDouble()) return false;
        const auto number = triggers[index].toDouble();
        if (!std::isfinite(number) || number < 0.0 || number > 1.0) return false;
        result.triggers[static_cast<std::size_t>(index)] = static_cast<float>(number);
    }
    return core::validState(result);
}

bool peerMatches(QLocalSocket* socket, qint64 expectedPid) {
    if (expectedPid == 0) return true;
#ifdef Q_OS_WIN
    ULONG peerPid{};
    return expectedPid > 0 &&
        GetNamedPipeClientProcessId(reinterpret_cast<HANDLE>(socket->socketDescriptor()), &peerPid) &&
        static_cast<qint64>(peerPid) == expectedPid;
#else
    Q_UNUSED(socket);
    return false;
#endif
}
} // namespace

std::uint64_t monotonicTimestampMs() noexcept {
#ifdef Q_OS_WIN
    return GetTickCount64();
#else
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
#endif
}

struct Bridge::Impl {
    explicit Impl(Bridge* owner) : owner(owner), server(owner), freshness(owner) {
        server.setSocketOptions(QLocalServer::UserAccessOption);
        server.setMaxPendingConnections(1);
        server.setListenBacklogSize(1);
        QObject::connect(&server, &QLocalServer::newConnection, owner, [this] { accept(); });
        freshness.setInterval(25);
        freshness.setTimerType(Qt::PreciseTimer);
        QObject::connect(&freshness, &QTimer::timeout, owner, [this] { expire(); });
    }
    Bridge* owner;
    QLocalServer server;
    QTimer freshness;
    QPointer<QLocalSocket> client;
    QByteArray buffer;
    Status snapshot;
    std::uint64_t lastSequence{};
    std::uint64_t freshUntilMs{};
    bool haveSequence{};
    qint64 expectedPid{};

    void clearData() {
        snapshot.connected = false;
        snapshot.hasControllerData = false;
        snapshot.input = {};
        snapshot.output = {};
    }
    void releaseClient() {
        if (client) {
            auto* old = client.data();
            client.clear();
            QObject::disconnect(old, nullptr, owner, nullptr);
            old->abort();
            old->deleteLater();
        }
        snapshot.helperConnected = false;
        buffer.clear();
        lastSequence = 0;
        freshUntilMs = 0;
        haveSequence = false;
        clearData();
    }
    void fail(const QString& message) {
        releaseClient();
        snapshot.state = State::Fault;
        snapshot.detail = message;
    }
    void accept() {
        while (server.hasPendingConnections()) {
            auto* incoming = server.nextPendingConnection();
            if (!incoming) break;
            if (client || !peerMatches(incoming, expectedPid)) {
                incoming->abort();
                incoming->deleteLater();
                continue;
            }
            client = incoming;
            client->setReadBufferSize(maximumBufferBytes);
            buffer.clear();
            haveSequence = false;
            lastSequence = 0;
            freshUntilMs = 0;
            snapshot.sequence = 0;
            snapshot.lastFrameTimestampNs = 0;
            clearData();
            snapshot.helperConnected = true;
            snapshot.state = State::Waiting;
            snapshot.detail = QStringLiteral("Gtuner helper connected. Waiting for Titan Two data...");
            const QPointer<QLocalSocket> accepted = incoming;
            QObject::connect(incoming, &QLocalSocket::readyRead, owner, [this, accepted] {
                if (client == accepted) receive();
            });
            QObject::connect(incoming, &QLocalSocket::disconnected, owner, [this, accepted] {
                if (client != accepted) return;
                releaseClient();
                snapshot.state = State::Waiting;
                snapshot.detail = QStringLiteral("Gtuner helper disconnected. Waiting to reconnect...");
            });
            QObject::connect(incoming, &QLocalSocket::errorOccurred, owner,
                [this, accepted](QLocalSocket::LocalSocketError error) {
                    if (client != accepted || error == QLocalSocket::PeerClosedError) return;
                    fail(QStringLiteral("The local Gtuner connection failed. Reconnect to retry."));
                });
            receive();
        }
    }
    bool applyFrame(const QByteArray& payload) {
        QJsonParseError parseError{};
        const auto document = QJsonDocument::fromJson(payload, &parseError);
        if (parseError.error != QJsonParseError::NoError || !document.isObject()) return false;
        const auto object = document.object();
        if (object.size() != 6 || !object.contains(QStringLiteral("version")) ||
            !object.contains(QStringLiteral("sequence")) ||
            !object.value(QStringLiteral("connected")).isBool()) return false;
        std::uint64_t version{}, sequence{}, timestamp{};
        if (!integer(object.value(QStringLiteral("version")), 1, version) || version != 1 ||
            !integer(object.value(QStringLiteral("sequence")), maximumInteger, sequence) ||
            !integer(object.value(QStringLiteral("timestampMs")), maximumInteger, timestamp) ||
            (haveSequence && sequence <= lastSequence)) return false;
        const auto now = monotonicTimestampMs();
        if ((timestamp > now && timestamp - now > 50) ||
            (now >= timestamp && now - timestamp >= staleAfterMs)) return false;
        core::ControllerState input, output;
        if (!controller(object.value(QStringLiteral("input")), input) ||
            !controller(object.value(QStringLiteral("output")), output)) return false;
        haveSequence = true;
        lastSequence = sequence;
        freshUntilMs = std::min(timestamp, now) + staleAfterMs;
        snapshot.sequence = sequence;
        snapshot.lastFrameTimestampNs = nowNs();
        if (!object.value(QStringLiteral("connected")).toBool()) {
            clearData();
            snapshot.state = State::Waiting;
            snapshot.detail = QStringLiteral("Gtuner is connected. Waiting for Titan Two on the PROG USB port...");
            return true;
        }
        input.sequence = output.sequence = sequence;
        input.timestampNs = output.timestampNs = snapshot.lastFrameTimestampNs;
        input.connected = output.connected = true;
        snapshot.input = input;
        snapshot.output = output;
        snapshot.connected = true;
        snapshot.hasControllerData = true;
        snapshot.state = State::Connected;
        snapshot.detail = QStringLiteral("Titan Two connected through Gtuner. Live input and device output.");
        return true;
    }
    bool parseBuffered() {
        while (buffer.size() >= 4) {
            const auto length = qFromLittleEndian<quint32>(buffer.constData());
            if (length == 0 || length > maximumFrameBytes) {
                fail(QStringLiteral("Gtuner sent an invalid frame size. Controller data was cleared."));
                return false;
            }
            if (buffer.size() < static_cast<qsizetype>(length) + 4) return true;
            const auto payload = buffer.mid(4, length);
            buffer.remove(0, static_cast<qsizetype>(length) + 4);
            if (!applyFrame(payload)) {
                fail(QStringLiteral("Gtuner sent invalid or expired controller data. Controller data was cleared."));
                return false;
            }
        }
        return true;
    }
    void receive() {
        if (!client) return;
        qsizetype budget = maximumBufferBytes;
        while (client && client->bytesAvailable() > 0 && budget > 0) {
            const auto count = std::min<qsizetype>({budget, maximumBufferBytes - buffer.size(),
                static_cast<qsizetype>(client->bytesAvailable())});
            if (count <= 0) {
                fail(QStringLiteral("Gtuner receive buffer exceeded its limit. Controller data was cleared."));
                return;
            }
            const auto chunk = client->read(count);
            if (chunk.isEmpty()) break;
            buffer.append(chunk);
            budget -= chunk.size();
            if (!parseBuffered()) return;
        }
        if (client && client->bytesAvailable() > 0) {
            const QPointer<QLocalSocket> pending = client;
            QTimer::singleShot(0, owner, [this, pending] { if (client == pending) receive(); });
        }
    }
    void expire() {
        if (!freshUntilMs || !client || monotonicTimestampMs() < freshUntilMs) return;
        clearData();
        snapshot.state = State::Stale;
        snapshot.detail = QStringLiteral("Titan Two data stopped. Controller data cleared while waiting to reconnect.");
    }
};

Bridge::Bridge(QObject* parent) : QObject(parent), impl_(std::make_unique<Impl>(this)) {}
Bridge::~Bridge() { disconnect(); }

QString Bridge::connectReceiver() {
    Q_ASSERT(QThread::currentThread() == thread());
    disconnect();
    const auto name = QStringLiteral("apollo-titan-v1-%1").arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
    if (!impl_->server.listen(name)) {
        impl_->snapshot.state = State::Fault;
        impl_->snapshot.detail = QStringLiteral("Apollo could not open its local Gtuner connection.");
        return {};
    }
    impl_->snapshot.receiverActive = true;
    impl_->snapshot.state = State::Waiting;
    impl_->snapshot.detail = QStringLiteral("Waiting for the Gtuner helper to connect...");
    impl_->freshness.start();
    return name;
}

void Bridge::disconnect() {
    Q_ASSERT(QThread::currentThread() == thread());
    impl_->freshness.stop();
    impl_->releaseClient();
    impl_->server.close();
    impl_->snapshot = {};
    impl_->snapshot.detail = QStringLiteral("Titan Two connection closed.");
    impl_->expectedPid = 0;
}

Status Bridge::status() const {
    Q_ASSERT(QThread::currentThread() == thread());
    impl_->expire();
    return impl_->snapshot;
}

QString Bridge::serverName() const { return impl_->server.serverName(); }

void Bridge::setExpectedClientProcessId(qint64 processId) {
    Q_ASSERT(QThread::currentThread() == thread());
    impl_->expectedPid = processId;
    if (impl_->client && !peerMatches(impl_->client, processId))
        impl_->fail(QStringLiteral("An unexpected process connected to the Gtuner pipe. Controller data was cleared."));
}

const char* stateName(State state) noexcept {
    switch (state) {
    case State::Disconnected: return "disconnected";
    case State::Waiting: return "waiting";
    case State::Connected: return "connected";
    case State::Stale: return "stale";
    case State::Fault: return "fault";
    }
    return "fault";
}
} // namespace apollo::titan
