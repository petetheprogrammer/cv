#include "titan/bridge.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QThread>
#include <QtEndian>
#include <cstdlib>
#include <functional>
#include <iostream>

using namespace apollo::titan;
namespace {
int checks{};
void check(bool value, const char* message) {
    ++checks;
    if (!value) { std::cerr << "FAIL: " << message << '\n'; std::exit(1); }
}
template<class Predicate> bool waitFor(Predicate predicate, int timeoutMs = 500) {
    QElapsedTimer timer;
    timer.start();
    while (!predicate() && timer.elapsed() < timeoutMs) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
        QThread::msleep(1);
    }
    QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
    return predicate();
}
void runEvents(int milliseconds) {
    QElapsedTimer timer;
    timer.start();
    waitFor([&] { return timer.elapsed() >= milliseconds; }, milliseconds + 100);
}
QJsonObject sample(quint64 sequence = 1, bool connected = true) {
    return {{"version", 1}, {"sequence", static_cast<qint64>(sequence)},
            {"timestampMs", static_cast<qint64>(monotonicTimestampMs())}, {"connected", connected},
            {"input", QJsonObject{{"buttons", 17}, {"sticks", QJsonArray{.25, -.5, 1, -1}},
                                  {"triggers", QJsonArray{.75, 0}}}},
            {"output", QJsonObject{{"buttons", 2}, {"sticks", QJsonArray{0, 0, -.25, .5}},
                                   {"triggers", QJsonArray{0, 1}}}}};
}
QByteArray frame(const QByteArray& payload) {
    QByteArray result(4, '\0');
    qToLittleEndian<quint32>(static_cast<quint32>(payload.size()), result.data());
    result.append(payload);
    return result;
}
QByteArray frame(const QJsonObject& object) { return frame(QJsonDocument(object).toJson(QJsonDocument::Compact)); }
void send(QLocalSocket& peer, const QByteArray& data) {
    check(peer.write(data) == data.size(), "test frame accepted by local socket");
    peer.flush();
}
void attach(Bridge& bridge, QLocalSocket& peer, bool freshSession = true) {
    const auto name = freshSession ? bridge.connectReceiver() : bridge.serverName();
    check(name.startsWith("apollo-titan-v1-") && name.size() <= 100,
          "local receiver name matches the adapter's accepted session format");
    peer.connectToServer(name);
    check(waitFor([&] { return peer.state() == QLocalSocket::ConnectedState && bridge.status().helperConnected; }),
          "local test helper connects");
}
void cleared(const Status& status) {
    check(!status.connected && !status.hasControllerData, "controller availability cleared");
    check(!status.input.connected && !status.output.connected && status.input.neutral() && status.output.neutral(),
          "both controller snapshots neutral and disconnected");
}

void validAndLifecycle() {
    Bridge bridge;
    const auto initial = bridge.status();
    check(initial.state == State::Disconnected && !initial.receiverActive && !initial.helperConnected,
          "default state never pretends hardware is live");
    cleared(initial);
    QLocalSocket peer;
    attach(bridge, peer);
    check(bridge.status().state == State::Waiting && !bridge.status().connected, "pipe connection alone is not live data");

    const auto packet = frame(sample());
    send(peer, packet.left(2));
    runEvents(10);
    cleared(bridge.status());
    send(peer, packet.mid(2, 11));
    runEvents(10);
    cleared(bridge.status());
    send(peer, packet.mid(13));
    check(waitFor([&] { return bridge.status().connected; }), "fragmented frame reassembled");
    const auto live = bridge.status();
    check(live.state == State::Connected && live.hasControllerData && live.receiverActive && live.helperConnected,
          "fresh helper frame enables live status");
    check(live.input.buttons == 17 && live.output.buttons == 2 && live.input.sticks[1] == -.5f &&
          live.input.triggers[0] == .75f && live.output.triggers[1] == 1,
          "input and output remain separate normalized values");
    check(live.sequence == 1 && live.lastFrameTimestampNs != 0 && live.input.timestampNs == live.lastFrameTimestampNs,
          "sequence and local timestamp propagated");

    send(peer, frame(sample(2)) + frame(sample(3)));
    check(waitFor([&] { return bridge.status().sequence == 3; }), "coalesced frames consumed in sequence");
    check(waitFor([&] { return bridge.status().state == State::Stale; }, 500), "missing samples expire after 250 ms");
    cleared(bridge.status());
    check(bridge.status().helperConnected, "stale transport stays available for fresh recovery");
    send(peer, frame(sample(4)));
    check(waitFor([&] { return bridge.status().connected; }), "fresh next sequence recovers from stale");
    send(peer, frame(sample(5, false)));
    check(waitFor([&] { return bridge.status().sequence == 5; }), "device disconnect frame received");
    cleared(bridge.status());
    check(bridge.status().helperConnected && bridge.status().state == State::Waiting,
          "device absence distinguished from helper absence");

    send(peer, frame(sample(6)));
    check(waitFor([&] { return bridge.status().connected; }), "device reconnect frame restores live data");
    peer.abort();
    check(waitFor([&] { return !bridge.status().helperConnected; }), "helper cable/process disconnect observed");
    cleared(bridge.status());
    QLocalSocket replacement;
    attach(bridge, replacement, false);
    send(replacement, frame(sample(1)));
    check(waitFor([&] { return bridge.status().sequence == 1 && bridge.status().connected; }),
          "new helper session resets sequence validation");
    bridge.disconnect();
    const auto stopped = bridge.status();
    check(stopped.state == State::Disconnected && !stopped.receiverActive && !stopped.helperConnected,
          "explicit disconnect closes receiver and helper");
    cleared(stopped);
}

void rejectedFrame(const std::function<void(QJsonObject&)>& mutate, const char* description) {
    Bridge bridge;
    QLocalSocket peer;
    attach(bridge, peer);
    send(peer, frame(sample(10)));
    check(waitFor([&] { return bridge.status().connected; }), "known good sample precedes rejection");
    auto invalid = sample(11);
    mutate(invalid);
    send(peer, frame(invalid));
    check(waitFor([&] { return bridge.status().state == State::Fault; }), description);
    cleared(bridge.status());
    check(!bridge.status().helperConnected && bridge.status().receiverActive, "invalid peer dropped; receiver can recover");
}

void malformed() {
    rejectedFrame([](QJsonObject& o) { o["version"] = 2; }, "unknown schema rejected");
    rejectedFrame([](QJsonObject& o) { o["sequence"] = 10; }, "duplicate sequence rejected");
    rejectedFrame([](QJsonObject& o) { o["sequence"] = 1; }, "regressing sequence rejected");
    rejectedFrame([](QJsonObject& o) { o["sequence"] = 1.5; }, "fractional sequence rejected");
    rejectedFrame([](QJsonObject& o) { o["sequence"] = 9007199254740992.0; }, "unsafe JSON integer rejected");
    rejectedFrame([](QJsonObject& o) { o["connected"] = "true"; }, "string connection flag rejected");
    rejectedFrame([](QJsonObject& o) { o.remove("output"); }, "missing output rejected");
    rejectedFrame([](QJsonObject& o) { o["extra"] = 1; }, "unknown schema field rejected");
    rejectedFrame([](QJsonObject& o) { auto c = o["input"].toObject(); c["buttons"] = 65536; o["input"] = c; },
                  "out-of-range buttons rejected");
    rejectedFrame([](QJsonObject& o) { auto c = o["input"].toObject(); c["sticks"] = QJsonArray{0, 0, 0, 1.00001}; o["input"] = c; },
                  "out-of-range stick rejected before float conversion");
    rejectedFrame([](QJsonObject& o) { auto c = o["input"].toObject(); c["sticks"] = QJsonArray{0, 0, 0}; o["input"] = c; },
                  "wrong axis count rejected");
    rejectedFrame([](QJsonObject& o) { auto c = o["output"].toObject(); c["triggers"] = QJsonArray{0, -.01}; o["output"] = c; },
                  "negative trigger rejected");
    rejectedFrame([](QJsonObject& o) { o["timestampMs"] = static_cast<qint64>(monotonicTimestampMs() - 300); },
                  "queued stale frame rejected despite new arrival time");
    rejectedFrame([](QJsonObject& o) { o["timestampMs"] = static_cast<qint64>(monotonicTimestampMs() + 1000); },
                  "future timestamp rejected");

    for (const auto& bytes : {frame(QByteArray("{invalid-json")), frame(QByteArray("[]")),
            QByteArray(4, '\0'), QByteArray("\1\20\0\0", 4)}) {
        Bridge bridge;
        QLocalSocket peer;
        attach(bridge, peer);
        send(peer, bytes);
        check(waitFor([&] { return bridge.status().state == State::Fault; }), "malformed JSON or forbidden frame length rejected");
        cleared(bridge.status());
    }
}

void timestampAndBurst() {
    Bridge bridge;
    QLocalSocket peer;
    attach(bridge, peer);
    auto aged = sample();
    aged["timestampMs"] = static_cast<qint64>(monotonicTimestampMs() - 200);
    send(peer, frame(aged));
    check(waitFor([&] { return bridge.status().connected; }, 30), "still-fresh aged sample accepted");
    check(waitFor([&] { return bridge.status().state == State::Stale; }, 120), "expiry uses sender age instead of resetting 250 ms");
    cleared(bridge.status());

    QByteArray burst;
    for (quint64 sequence = 2; sequence <= 101; ++sequence) burst += frame(sample(sequence));
    check(burst.size() > 8192, "burst exceeds one receiver work budget");
    send(peer, burst);
    check(waitFor([&] { return bridge.status().sequence == 101; }), "bounded receive passes process valid burst without losing frames");
}

void peerAndSession() {
    Bridge bridge;
    QLocalSocket first;
    attach(bridge, first);
    const auto initialName = bridge.serverName();
    QLocalSocket intruder;
    intruder.connectToServer(initialName);
    check(waitFor([&] { return intruder.state() == QLocalSocket::UnconnectedState; }), "second concurrent client rejected");
    send(first, frame(sample()));
    check(waitFor([&] { return bridge.status().connected; }), "second client cannot disturb original peer");
#ifdef Q_OS_WIN
    bridge.setExpectedClientProcessId(QCoreApplication::applicationPid());
    check(bridge.status().connected, "Windows pipe client PID matches helper process");
    bridge.setExpectedClientProcessId(QCoreApplication::applicationPid() + 1000000);
    check(bridge.status().state == State::Fault, "wrong Windows client PID revokes existing peer");
    cleared(bridge.status());
#endif
    const auto nextName = bridge.connectReceiver();
    check(!nextName.isEmpty() && nextName != initialName, "receiver restart gets unpredictable new session name");
    cleared(bridge.status());
}
} // namespace

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    validAndLifecycle();
    malformed();
    timestampAndBurst();
    peerAndSession();
    std::cout << checks << " Titan bridge receiver checks passed (local test peers; no hardware claims).\n";
}
