// Explicit hardware check; never registered as an unattended CTest.
#include "titan/native_bridge.h"
#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QThread>
#include <cstdio>

int main(int argc,char** argv) {
    QCoreApplication app(argc,argv);
    if(argc!=3) return 2;
    bool valid{}; const auto seconds=QString::fromLocal8Bit(argv[1]).toInt(&valid);
    if(!valid||seconds<1||seconds>120) return 2;
    QFile file(QString::fromLocal8Bit(argv[2]));
    if(!file.open(QIODevice::WriteOnly|QIODevice::NewOnly)) return 3;
    apollo::titan::NativeBridge bridge;bridge.connect();
    QJsonArray samples;
    const auto start=apollo::titan::monotonicTimestampMs();
    while(apollo::titan::monotonicTimestampMs()-start<static_cast<std::uint64_t>(seconds)*1000) {
        QThread::msleep(100);
        const auto s=bridge.status();
        if(s.state==apollo::titan::State::Fault) break;
        if(s.hasControllerData) {
            QJsonArray axes;for(auto v:s.input.sticks) axes.append(v);
            QJsonArray triggers;for(auto v:s.input.triggers) triggers.append(v);
            samples.append(QJsonObject{{"elapsedMs",static_cast<qint64>(apollo::titan::monotonicTimestampMs()-start)},
                {"sequence",static_cast<qint64>(s.sequence)},{"buttons",static_cast<qint64>(s.input.buttons)},
                {"sticks",axes},{"triggers",triggers}});
        }
    }
    const auto s=bridge.status();const auto hz=bridge.receivedHz();const auto activeScript=bridge.activeScript();
    bridge.disconnect();
    QJsonObject report{{"source","direct Windows HID"},{"realHardwareOnly",true},{"helperUsed",false},
        {"physicalOutputEnabled",false},{"freshControllerData",s.hasControllerData},
        {"sequence",static_cast<qint64>(s.sequence)},{"receivedHz",hz},{"detail",s.detail},
        {"disconnectedCleanly",!bridge.status().receiverActive},{"samples",samples}};
    if(activeScript) report.insert("activeScript",QJsonObject{{"slot",static_cast<int>(activeScript->slot)},
        {"title",QString::fromStdString(activeScript->title)},{"majorVersion",static_cast<int>(activeScript->majorVersion)},
        {"minorVersion",static_cast<int>(activeScript->minorVersion)},{"author",QString::fromStdString(activeScript->author)}});
    else report.insert("activeScript",QJsonValue(QJsonValue::Null));
    file.write(QJsonDocument(report).toJson());file.close();
    printf("fresh=%d sequence=%llu receivedHz=%.3f\n",s.hasControllerData,static_cast<unsigned long long>(s.sequence),hz);
    if(!s.hasControllerData) fprintf(stderr,"%s\n",s.detail.toUtf8().constData());
    return s.hasControllerData?0:1;
}
