#include "discovery.h"
#include <QHash>
#include <QUdpSocket>
#include <QNetworkDatagram>
#include <QElapsedTimer>
#include <QStringDecoder>
#include <QNetworkInterface>
#include <QSet>

namespace apollo::remote {
bool privateConsoleAddress(const QHostAddress& address){
    if(address.protocol()!=QAbstractSocket::IPv4Protocol)return false;
    const auto n=address.toIPv4Address();
    return (n>>24)==10||(n>>20)==0xac1||(n>>16)==0xc0a8;
}
QByteArray discoveryRequest(){
    auto bytes=QByteArray("SRCH * HTTP/1.1\ndevice-discovery-protocol-version:00030010\n");
    bytes.append('\0');return bytes;
}
std::optional<DiscoveredConsole> parseDiscovery(const QByteArray& packet,const QHostAddress& sender,
    quint16 senderPort,const QHostAddress& requested){
    if(!privateConsoleAddress(requested)||sender!=requested||senderPort!=9302||packet.isEmpty()||packet.size()>4096)return {};
    QByteArray bytes=packet;if(bytes.endsWith('\0'))bytes.chop(1);
    if(bytes.contains('\0'))return {};
    auto lines=bytes.split('\n');
    if(lines.size()<3||lines.size()>40)return {};
    auto status=lines.takeFirst();if(status.endsWith('\r'))status.chop(1);
    const auto tokens=status.split(' ');
    if(tokens.size()<3||tokens[0]!="HTTP/1.1"||(tokens[1]!="200"&&tokens[1]!="620"))return {};
    QHash<QByteArray,QByteArray> fields;
    for(auto line:lines){
        if(line.endsWith('\r'))line.chop(1);if(line.isEmpty())continue;
        if(line.size()>512)return {};
        const auto colon=line.indexOf(':');if(colon<=0)return {};
        auto key=line.first(colon).toLower();auto value=line.sliced(colon+1).trimmed();
        for(auto c:key)if(!((c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='-'))return {};
        for(auto c:value)if(static_cast<unsigned char>(c)<32||c==127)return {};
        if(fields.contains(key))return {};fields.insert(key,value);
    }
    if(fields.value("device-discovery-protocol-version")!="00030010"||fields.value("host-type")!="PS5")return {};
    const auto portText=fields.value("host-request-port");if(portText.isEmpty()||portText.size()>5)return {};
    for(auto c:portText)if(c<'0'||c>'9')return {};
    bool ok{};const auto port=portText.toUInt(&ok);if(!ok||!port||port>65535)return {};
    const auto name=fields.value("host-name"),version=fields.value("system-version");
    if(name.isEmpty()||name.size()>256||version.isEmpty()||version.size()>32)return {};
    for(auto c:version)if(c<'0'||c>'9')return {};
    QStringDecoder decoder(QStringDecoder::Utf8);const QString decoded=decoder(name);if(decoder.hasError())return {};
    return DiscoveredConsole{sender,decoded,QString::fromLatin1(version),static_cast<quint16>(port),tokens[1]=="200"?ConsolePower::Ready:ConsolePower::Standby};
}
std::optional<DiscoveredConsole> discoverConsole(const QHostAddress& address,QString& error,int timeoutMs){
    error.clear();
    if(!privateConsoleAddress(address)||timeoutMs<1||timeoutMs>5000){error="Use the PS5's private LAN IPv4 address and a timeout up to five seconds.";return {};}
    QUdpSocket socket;
    if(!socket.bind(QHostAddress(QHostAddress::AnyIPv4),0)){error="Could not open the local discovery socket.";return {};}
    const auto request=discoveryRequest();
    if(socket.writeDatagram(request,address,9302)!=request.size()){error="Could not send the PS5 discovery request.";return {};}
    QElapsedTimer timer;timer.start();int rejected=0;
    while(timer.elapsed()<timeoutMs&&rejected<64){
        if(!socket.hasPendingDatagrams()&&!socket.waitForReadyRead(std::max(1,timeoutMs-static_cast<int>(timer.elapsed()))))break;
        if(socket.pendingDatagramSize()>4096){socket.receiveDatagram(0);++rejected;continue;}
        const auto response=socket.receiveDatagram(4096);
        if(auto console=parseDiscovery(response.data(),response.senderAddress(),response.senderPort(),address))return console;
        ++rejected;
    }
    error="No valid PS5 discovery reply. Check the address, same-network connection and Remote Play setting.";return {};
}
bool discoveryLanPeer(const QHostAddress& peer,const QHostAddress& local,int prefix) {
    if(!privateConsoleAddress(peer)||!privateConsoleAddress(local)||prefix<8||prefix>30||peer==local||!peer.isInSubnet(local,prefix))return false;
    const quint32 mask=0xffffffffu<<(32-prefix),host=peer.toIPv4Address()&~mask;
    return host!=0&&host!=~mask;
}
QList<DiscoveredConsole> discoverConsoles(const std::atomic_bool& cancel,QString& error,int timeoutMs) {
    error.clear();QList<DiscoveredConsole> found;
    if(timeoutMs<1||timeoutMs>5000){error="Discovery timeout is invalid.";return found;}
    QList<QNetworkAddressEntry> lans;
    for(const auto& iface:QNetworkInterface::allInterfaces()) {
        const auto flags=iface.flags();
        if(!flags.testFlag(QNetworkInterface::IsUp)||!flags.testFlag(QNetworkInterface::IsRunning)||
           flags.testFlag(QNetworkInterface::IsLoopBack)||!flags.testFlag(QNetworkInterface::CanBroadcast))continue;
        for(const auto& entry:iface.addressEntries())
            if(privateConsoleAddress(entry.ip())&&entry.prefixLength()>=8&&entry.prefixLength()<=30&&!entry.broadcast().isNull()&&lans.size()<16)lans.append(entry);
    }
    QUdpSocket socket;
    if(lans.isEmpty()||!socket.bind(QHostAddress(QHostAddress::AnyIPv4),0)){error="No available local network. Connect this PC to the PS5's network, or enter its address.";return found;}
    const auto request=discoveryRequest();QSet<QString> sent;
    for(const auto& lan:lans)if(!cancel&&!sent.contains(lan.broadcast().toString())) {
        socket.writeDatagram(request,lan.broadcast(),9302);sent.insert(lan.broadcast().toString());
    }
    QElapsedTimer timer;timer.start();int received=0;QSet<QString> seen;
    while(!cancel&&timer.elapsed()<timeoutMs&&received<256&&found.size()<32) {
        if(!socket.hasPendingDatagrams()&&!socket.waitForReadyRead(std::clamp(timeoutMs-static_cast<int>(timer.elapsed()),1,100)))continue;
        ++received;
        if(socket.pendingDatagramSize()>4096){socket.receiveDatagram(0);continue;}
        const auto reply=socket.receiveDatagram(4096);const auto peer=reply.senderAddress();
        bool allowed=false;for(const auto& lan:lans)allowed|=discoveryLanPeer(peer,lan.ip(),lan.prefixLength());
        if(!allowed||seen.contains(peer.toString()))continue;
        if(auto console=parseDiscovery(reply.data(),peer,reply.senderPort(),peer)){found.append(*console);seen.insert(peer.toString());}
    }
    if(cancel)error="Search canceled.";
    else if(found.isEmpty())error="No PS5 found. Wake it, enable Remote Play and check both devices use the same network. You can also enter the PS5 address.";
    return found;
}
}
