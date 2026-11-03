#pragma once
#include <cstdint>
#include <optional>

namespace apollo::network {
// Cumulative local-interface counters, not per-game packets or one-way delay.
struct TrafficCounters {
    std::uint64_t atMs{},interfaceId{},receivedBytes{},sentBytes{},receivedPackets{},sentPackets{};
    std::uint64_t receivedDiscards{},sentDiscards{},receivedErrors{},sentErrors{};
};
struct TrafficRates {
    double inboundBytesPerSecond{},outboundBytesPerSecond{},inboundPacketsPerSecond{},outboundPacketsPerSecond{};
    std::uint64_t receivedDiscards{},sentDiscards{},receivedErrors{},sentErrors{};
};
inline std::optional<TrafficRates> trafficRates(const TrafficCounters& before,const TrafficCounters& after) {
    if(!before.interfaceId||before.interfaceId!=after.interfaceId||after.atMs<=before.atMs||after.atMs-before.atMs>5000)return {};
    if(after.receivedBytes<before.receivedBytes||after.sentBytes<before.sentBytes||
       after.receivedPackets<before.receivedPackets||after.sentPackets<before.sentPackets||
       after.receivedDiscards<before.receivedDiscards||after.sentDiscards<before.sentDiscards||
       after.receivedErrors<before.receivedErrors||after.sentErrors<before.sentErrors)return {};
    const auto seconds=double(after.atMs-before.atMs)/1000.;
    return TrafficRates{double(after.receivedBytes-before.receivedBytes)/seconds,double(after.sentBytes-before.sentBytes)/seconds,
        double(after.receivedPackets-before.receivedPackets)/seconds,double(after.sentPackets-before.sentPackets)/seconds,
        after.receivedDiscards-before.receivedDiscards,after.sentDiscards-before.sentDiscards,
        after.receivedErrors-before.receivedErrors,after.sentErrors-before.sentErrors};
}
}
