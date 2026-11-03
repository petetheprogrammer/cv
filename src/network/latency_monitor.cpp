#include "latency_monitor.h"
#include <QHostAddress>
#include <array>
#include <chrono>
#include <condition_variable>
#include <limits>
#ifdef _WIN32
#include <winsock2.h>
#include <windows.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <icmpapi.h>
#endif

namespace apollo::network {
LatencyMonitor::LatencyMonitor(Probe probe,TrafficProbe traffic)
    :probe_(probe?probe:probeIpv4),traffic_(traffic?traffic:probe?TrafficProbe([](const QString&,std::uint32_t){return TrafficReading{{}, {}, "Traffic reader not attached."};}):readTrafficIpv4){}
LatencyMonitor::~LatencyMonitor(){stop();} // jthread drains its <=750 ms request before members are destroyed.
std::uint64_t LatencyMonitor::nowMs(){return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();}
QString LatencyMonitor::validateTarget(const QString& value) {
    const auto text=value.trimmed();const QHostAddress ip(text);
    const auto parts=text.split('.');
    if(parts.size()!=4)return {};
    for(const auto& part:parts){bool okay{};const auto n=part.toUInt(&okay);if(!okay||n>255||part!=QString::number(n))return {};}
    if(ip.protocol()!=QAbstractSocket::IPv4Protocol||ip.isNull()||ip.isMulticast()||ip==QHostAddress::Broadcast||ip.toIPv4Address()==0)return {};
    return ip.toString();
}
bool LatencyMonitor::start(const QString& address,std::uint32_t trafficInterface) {
    const auto target=validateTarget(address);if(target.isEmpty())return false;
    {std::lock_guard lock(mutex_);if(state_.running)return false;}
    if(thread_.joinable())thread_.join();
    {std::lock_guard lock(mutex_);state_={target,"Waiting for the first reply...",true,false,{}};}
    thread_=std::jthread([this,target,trafficInterface](std::stop_token stop){
        std::mutex waitMutex;std::condition_variable_any wake;
        std::optional<TrafficCounters> previous;
        while(!stop.stop_requested()) {
            const auto began=std::chrono::steady_clock::now();ProbeResult result;
            TrafficReading traffic;
            try{traffic=traffic_(target,trafficInterface);}catch(...){traffic.detail="Interface counters unavailable.";}
            const auto rates=traffic.counters&&previous?trafficRates(*previous,*traffic.counters):std::nullopt;
            previous=traffic.counters;
            try{result=probe_(target);}catch(...){result={ProbeState::Error,0,"Probe failed."};}
            {
                std::lock_guard lock(mutex_);
                if(stop.stop_requested())break;
                state_.samples.push_back({nowMs(),result.state,result.rttMs});state_.detail=result.detail;
                if(state_.samples.size()>60)state_.samples.erase(state_.samples.begin());
                state_.adapter=traffic.adapter;state_.trafficDetail=traffic.detail;
                state_.traffic.push_back({traffic.counters?traffic.counters->atMs:nowMs(),traffic.counters?traffic.counters->interfaceId:0,rates});
                if(state_.traffic.size()>60)state_.traffic.erase(state_.traffic.begin());
            }
            std::unique_lock lock(waitMutex);
            wake.wait_until(lock,stop,began+std::chrono::seconds(1),[]{return false;});
        }
        std::lock_guard lock(mutex_);state_.running=false;state_.stopping=false;state_.detail="Monitoring stopped.";
    });
    return true;
}
void LatencyMonitor::stop(){
    std::lock_guard lock(mutex_);
    if(state_.running){state_.stopping=true;thread_.request_stop();}
}
LatencySnapshot LatencyMonitor::snapshot()const{std::lock_guard lock(mutex_);return state_;}
ProbeResult LatencyMonitor::probeIpv4(const QString& address) {
#ifdef _WIN32
    const auto handle=IcmpCreateFile();
    if(handle==INVALID_HANDLE_VALUE)return {ProbeState::Error,0,QString("Windows could not open the probe (error %1).").arg(GetLastError())};
    struct Close{HANDLE value;~Close(){IcmpCloseHandle(value);}}close{handle};
    std::array<char,32> payload{};const char label[]="Apollo network timing";std::copy(std::begin(label),std::end(label),payload.begin());
    alignas(ICMP_ECHO_REPLY) std::array<unsigned char,sizeof(ICMP_ECHO_REPLY)+32+8> reply{};
    const auto ip=htonl(QHostAddress(address).toIPv4Address());
    const auto replies=IcmpSendEcho2(handle,nullptr,nullptr,nullptr,ip,payload.data(),static_cast<WORD>(payload.size()),nullptr,reply.data(),static_cast<DWORD>(reply.size()),750);
    if(!replies) {
        const auto code=GetLastError();
        return {code==IP_REQ_TIMED_OUT?ProbeState::Unanswered:ProbeState::Error,0,
            code==IP_REQ_TIMED_OUT?"No echo reply within 750 ms.":QString("ICMP probe error %1.").arg(code)};
    }
    const auto* echo=reinterpret_cast<const ICMP_ECHO_REPLY*>(reply.data());
    if(echo->Status!=IP_SUCCESS)return {ProbeState::Error,0,QString("ICMP destination/status error %1.").arg(echo->Status)};
    if(echo->Address!=ip||echo->DataSize!=payload.size()||!echo->Data||memcmp(echo->Data,payload.data(),payload.size())!=0)
        return {ProbeState::Error,0,"Echo reply did not match the probe."};
    return {ProbeState::Reply,static_cast<double>(echo->RoundTripTime),"Echo reply received."};
#else
    return {ProbeState::Error,0,"Network timing requires Windows."};
#endif
}
TrafficReading LatencyMonitor::readTrafficIpv4(const QString& address,std::uint32_t interfaceIndex) {
#ifdef _WIN32
    const auto valid=validateTarget(address);if(valid.isEmpty())return {{},{},"Invalid traffic destination."};
    sockaddr_in destination{};destination.sin_family=AF_INET;destination.sin_addr.s_addr=htonl(QHostAddress(valid).toIPv4Address());
    DWORD index=interfaceIndex;auto code=index?NO_ERROR:GetBestInterfaceEx(reinterpret_cast<sockaddr*>(&destination),&index);
    if(code!=NO_ERROR)return {{},{},QString("Route lookup unavailable (Windows %1).").arg(code)};
    MIB_IF_ROW2 row{};row.InterfaceIndex=index;code=GetIfEntry2(&row);
    if(code!=NO_ERROR||row.OperStatus!=IfOperStatusUp)return {{},{},"Selected interface is unavailable or disconnected."};
    const auto maximum=std::numeric_limits<std::uint64_t>::max();
    if(row.InUcastPkts>maximum-row.InNUcastPkts||row.OutUcastPkts>maximum-row.OutNUcastPkts)return {{},{},"Interface counters overflowed."};
    TrafficCounters counters{nowMs(),row.InterfaceLuid.Value,row.InOctets,row.OutOctets,row.InUcastPkts+row.InNUcastPkts,row.OutUcastPkts+row.OutNUcastPkts,
        row.InDiscards,row.OutDiscards,row.InErrors,row.OutErrors};
    return {counters,QString::fromWCharArray(row.Alias),"All traffic on the selected PC interface; no game-packet contents are captured."};
#else
    return {{},{},"Interface traffic monitoring requires Windows."};
#endif
}
}
