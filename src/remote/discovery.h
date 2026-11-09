#pragma once
#include <QByteArray>
#include <QHostAddress>
#include <QString>
#include <optional>
#include <QList>
#include <atomic>

namespace apollo::remote {
enum class ConsolePower { Ready, Standby };
struct DiscoveredConsole {
    QHostAddress address;
    QString name,systemVersion;
    quint16 requestPort{};
    ConsolePower power{};
};
bool privateConsoleAddress(const QHostAddress& address);
QByteArray discoveryRequest();
// Discovery is unauthenticated metadata, never evidence of pairing or control.
std::optional<DiscoveredConsole> parseDiscovery(const QByteArray& datagram,
    const QHostAddress& sender,quint16 senderPort,const QHostAddress& requested);
// Deliberate, unicast, read-only probe. No scanning, wakeup, sign-in or keys.
std::optional<DiscoveredConsole> discoverConsole(const QHostAddress& address,
    QString& error,int timeoutMs=1500);
// Bounded interface-bound broadcasts plus one retry on each private IPv4 LAN. No port/subnet scan,
// wake packets or pairing material. Only replies from those LANs are accepted.
bool discoveryLanPeer(const QHostAddress& peer,const QHostAddress& local,int prefix);
QList<DiscoveredConsole> discoverConsoles(const std::atomic_bool& cancel,QString& error,int timeoutMs=1800);
}
