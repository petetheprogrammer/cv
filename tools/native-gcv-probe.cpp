#include "titan/native_bridge.h"
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QTimer>
#include <array>
#include <vector>

// Opt-in direct USB delivery test. Requires Apollo GCV Probe already active.
// Sends only APCV diagnostic data; the matching receiver never modifies input.
int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    const auto args = app.arguments();
    if (args.size() != 3 || args[1] != "--receiver-probe-active" || QFileInfo::exists(args[2])) return 2;
    apollo::titan::NativeBridge bridge;
    constexpr std::array<unsigned, 14> lengths{16,59,60,61,119,120,121,179,180,181,239,240,241,255};
    unsigned index = 0;
    bool waiting = false, finished = false;
    std::uint64_t sentAt = 0, firstInputAt = 0;
    std::uint32_t expectedSum = 0, expectedTail = 0;
    QJsonArray acknowledgements;
    auto finish = [&](const QString& error) {
        if (finished) return;
        finished = true;
        const auto input = bridge.status();
        const auto feedback = bridge.feedbackStatus();
        const double inputHz = bridge.receivedHz();
        bridge.disconnect();
        const bool passed = error.isEmpty() && index == lengths.size() && input.hasControllerData;
        QDir().mkpath(QFileInfo(args[2]).absolutePath());
        QSaveFile file(args[2]);
        const QJsonObject report{{"passed",passed},{"directWindowsHid",true},
            {"controllerOverrides",false},{"receiver","Apollo GCV Probe v1.00"},
            {"acknowledgements",acknowledgements},{"inputHz",inputHz},
            {"feedbackQueued",qint64(feedback.queued)},{"feedbackSent",qint64(feedback.sent)},
            {"feedbackDropped",qint64(feedback.dropped)},
            {"error",error}};
        if (!file.open(QIODevice::WriteOnly)) { app.exit(4); return; }
        file.write(QJsonDocument(report).toJson());
        if (!file.commit()) { app.exit(4); return; }
        app.exit(passed ? 0 : 1);
    };
    QTimer poll;
    poll.setInterval(2);
    QObject::connect(&poll, &QTimer::timeout, &app, [&] {
        const auto state = bridge.status();
        if (state.state == apollo::titan::State::Fault) { finish(state.detail); return; }
        if (!state.hasControllerData) return;
        const auto now = apollo::titan::NativeBridge::monotonicNs();
        if (!firstInputAt) firstInputAt = now;
        if (now - firstInputAt < 250'000'000ULL) return;
        if (waiting) {
            const auto ack = bridge.feedbackStatus().lastAck;
            if (ack && ack->sequence == index + 1) {
                if (!ack->okay || ack->length != lengths[index] || ack->checksum != expectedSum || ack->tail != expectedTail) {
                    finish("Receiver rejected the direct diagnostic payload."); return;
                }
                acknowledgements.append(QJsonObject{{"sequence",int(ack->sequence)},
                    {"length",int(ack->length)},{"checksum",int(ack->checksum)},
                    {"tail",int(ack->tail)},{"okay",ack->okay},
                    {"observedAckMs",(now-sentAt)/1e6}});
                waiting = false;
                if (++index == lengths.size()) { finish({}); return; }
            } else if (now - sentAt > 1'000'000'000ULL) {
                finish("No matching APCV acknowledgement. Verify the receiver is active."); return;
            }
        }
        if (!waiting) {
            std::vector<std::uint8_t> payload(lengths[index]);
            payload[0]='A'; payload[1]='P'; payload[2]='C'; payload[3]='V';
            payload[4]=1; payload[5]=static_cast<std::uint8_t>(payload.size());
            payload[6]=0; payload[7]=static_cast<std::uint8_t>(index+1);
            expectedSum=0;
            for (unsigned offset=12;offset<payload.size();++offset) {
                payload[offset]=static_cast<std::uint8_t>((offset*37+(index+1)*17+0x5b)&0xff);
                expectedSum+=payload[offset];
            }
            for (unsigned offset=0;offset<4;++offset) payload[8+offset]=static_cast<std::uint8_t>(expectedSum>>(24-offset*8));
            expectedTail=payload.back();
            sentAt=now;
            if (!bridge.submitFeedback(payload,now+250'000'000ULL)) { finish("Native feedback queue rejected the diagnostic."); return; }
            waiting=true;
        }
    });
    QTimer::singleShot(0, &app, [&] { bridge.connect(); poll.start(); });
    QTimer::singleShot(20000, &app, [&] { finish("Native diagnostic deadline elapsed."); });
    return app.exec();
}
