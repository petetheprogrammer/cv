// Explicit read-only hardware check; not part of unattended CTest.
#include "titan/native_bridge.h"
#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QThread>
#include <cstdio>

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    if(argc != 2) return 2;
    QFile output(QString::fromLocal8Bit(argv[1]));
    if(!output.open(QIODevice::WriteOnly | QIODevice::NewOnly)) return 3;
    apollo::titan::NativeBridge bridge;
    bridge.connect();
    const auto start=bridge.monotonicNs();
    std::uint64_t requestedAt{}, completedAt{};
    unsigned requests{}, completed{};
    QJsonArray reads;
    std::optional<apollo::titan::ActiveScriptMetadata> initialScript;
    while(bridge.monotonicNs()-start < 10'000'000'000ULL && completed < 3) {
        QThread::msleep(2);
        const auto state=bridge.status();
        if(state.state==apollo::titan::State::Fault) break;
        const auto snapshot=bridge.slotStatus();
        if(requests==completed && state.hasControllerData && bridge.monotonicNs()-completedAt >= 500'000'000ULL) {
            if(requests==0) initialScript=bridge.activeScript();
            requestedAt=bridge.monotonicNs();
            if(bridge.requestSlots()) ++requests;
        } else if(requests>completed && !snapshot.pending) {
            if(!snapshot.directory) break;
            ++completed; completedAt=bridge.monotonicNs();
            QJsonArray directory;
            for(const auto& slot:*snapshot.directory) directory.append(QJsonObject{
                {"number",slot.number},{"hasScript",slot.hasScript},{"title",QString::fromStdString(slot.title)},
                {"majorVersion",slot.majorVersion},{"minorVersion",slot.minorVersion},{"author",QString::fromStdString(slot.author)}});
            reads.append(QJsonObject{{"round",int(completed)},{"queryMs",(snapshot.receivedNs-requestedAt)/1e6},
                {"inputSequence",qint64(state.sequence)},{"freshControllerInput",state.hasControllerData},{"slots",directory}});
        }
    }
    const auto finalState=bridge.status(); const auto finalSlots=bridge.slotStatus();
    const auto finalScript=bridge.activeScript();
    const bool unchanged=initialScript && initialScript==finalScript;
    const bool passed=completed==3 && finalState.hasControllerData && unchanged;
    QJsonObject result{{"passed",passed},{"directWindowsHid",true},{"vendorHelperUsed",false},
        {"slotProgramming",false},{"slotSelection",false},{"controllerOutputEnabled",false},
        {"completedReads",int(completed)},{"activeScriptUnchanged",unchanged},{"inputHz",bridge.receivedHz()},
        {"detail",finalSlots.detail},{"connectionDetail",finalState.detail},{"reads",reads}};
    if(finalScript) result.insert("activeScript",QJsonObject{{"number",finalScript->slot},{"title",QString::fromStdString(finalScript->title)}});
    bridge.disconnect();
    result.insert("disconnectedCleanly",!bridge.status().receiverActive && !bridge.slotStatus().directory);
    output.write(QJsonDocument(result).toJson()); output.close();
    std::printf("slotReads=%u inputHz=%.2f activeUnchanged=%d passed=%d\n",completed,result["inputHz"].toDouble(),unchanged,passed);
    return passed?0:1;
}
