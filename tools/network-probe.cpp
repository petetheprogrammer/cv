#include "network/latency_monitor.h"
#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <iostream>
int main(int argc,char** argv){
    QCoreApplication app(argc,argv);
    if(argc!=2)return 2;const auto target=apollo::network::LatencyMonitor::validateTarget(QString::fromLocal8Bit(argv[1]));if(target.isEmpty())return 2;
    const auto result=apollo::network::LatencyMonitor::probeIpv4(target);
    const QJsonObject json{{"target",target},{"reply",result.state==apollo::network::ProbeState::Reply},
        {"rtt_ms",result.state==apollo::network::ProbeState::Reply?QJsonValue(result.rttMs):QJsonValue::Null},{"detail",result.detail}};
    std::cout<<QJsonDocument(json).toJson(QJsonDocument::Compact).constData()<<'\n';return result.state==apollo::network::ProbeState::Reply?0:1;
}
