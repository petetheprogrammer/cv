#include "network/latency_monitor.h"
#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <iostream>
#include <thread>
#include <chrono>
int main(int argc,char** argv){
    QCoreApplication app(argc,argv);
    const bool traffic=(argc==3||argc==4)&&QString::fromLocal8Bit(argv[2])=="--traffic";
    if(argc!=2&&!traffic)return 2;const auto target=apollo::network::LatencyMonitor::validateTarget(QString::fromLocal8Bit(argv[1]));if(target.isEmpty())return 2;
    std::uint32_t interfaceIndex{};
    if(argc==4){bool valid{};interfaceIndex=QString::fromLocal8Bit(argv[3]).toUInt(&valid);if(!valid||!interfaceIndex)return 2;}
    const auto result=apollo::network::LatencyMonitor::probeIpv4(target);
    QJsonObject json{{"target",target},{"reply",result.state==apollo::network::ProbeState::Reply},
        {"rtt_ms",result.state==apollo::network::ProbeState::Reply?QJsonValue(result.rttMs):QJsonValue::Null},{"detail",result.detail}};
    bool trafficReady=false;
    if(traffic){
        const auto before=apollo::network::LatencyMonitor::readTrafficIpv4(target,interfaceIndex);
        std::this_thread::sleep_for(std::chrono::milliseconds(1100));
        const auto after=apollo::network::LatencyMonitor::readTrafficIpv4(target,interfaceIndex);
        const auto rates=before.counters&&after.counters?apollo::network::trafficRates(*before.counters,*after.counters):std::nullopt;
        trafficReady=rates.has_value();
        json.insert("traffic",QJsonObject{{"available",trafficReady},{"scope","local-selected-interface"},{"interface_index",int(interfaceIndex)},{"detail",after.detail},
            {"inbound_bytes_per_second",rates?QJsonValue(rates->inboundBytesPerSecond):QJsonValue::Null},
            {"outbound_bytes_per_second",rates?QJsonValue(rates->outboundBytesPerSecond):QJsonValue::Null},
            {"inbound_packets_per_second",rates?QJsonValue(rates->inboundPacketsPerSecond):QJsonValue::Null},
            {"outbound_packets_per_second",rates?QJsonValue(rates->outboundPacketsPerSecond):QJsonValue::Null}});
    }
    std::cout<<QJsonDocument(json).toJson(QJsonDocument::Compact).constData()<<'\n';return (traffic?trafficReady:result.state==apollo::network::ProbeState::Reply)?0:1;
}
