#include "remote/discovery.h"
#include <cstdlib>
#include <iostream>
using namespace apollo::remote;
void check(bool v,const char* label){if(!v){std::cerr<<label<<'\n';std::exit(1);}}
int main(){
    const QHostAddress address("10.0.0.42");
    const QByteArray fixture="HTTP/1.1 200 Ok\nhost-type:PS5\nhost-name:Test console\nhost-request-port:9295\nsystem-version:12345678\ndevice-discovery-protocol-version:00030010\n";
    const auto parse=[&](const QByteArray& b){return parseDiscovery(b,address,9302,address);};
    auto ready=parse(fixture);check(ready&&ready->power==ConsolePower::Ready&&ready->name=="Test console"&&ready->requestPort==9295,"Valid ready response");
    auto standby=fixture;standby.replace("200 Ok","620 Standby");check(parse(standby)&&parse(standby)->power==ConsolePower::Standby,"Standby discovery does not wake console");
    auto crlf=fixture;crlf.replace("\n","\r\n");check(bool(parse(crlf)),"CRLF tolerated");
    auto terminalNul=fixture;terminalNul.append('\0');check(bool(parse(terminalNul)),"Single terminal NUL tolerated");
    terminalNul.append('\0');check(!parse(terminalNul),"Embedded NUL refused");
    check(!parseDiscovery(fixture,QHostAddress("10.0.0.43"),9302,address),"Unrequested sender refused");
    check(!parseDiscovery(fixture,address,9295,address),"Unexpected source port refused");
    check(!parse(fixture+"HOST-NAME:Conflicting\n"),"Case-insensitive duplicate refused");
    for(const auto bad:{QByteArray("0"),QByteArray("65536"),QByteArray("-1"),QByteArray("9295junk")}){auto b=fixture;b.replace("9295",bad);check(!parse(b),"Malformed port refused");}
    auto ps4=fixture;ps4.replace("host-type:PS5","host-type:PS4");check(!parse(ps4),"PS4 not misidentified");
    auto unknown=fixture;unknown.replace("00030010","00039999");check(!parse(unknown),"Unknown protocol rejected");
    auto inject=fixture;inject.replace("Test console","Test\x1b console");check(!parse(inject),"Terminal escape rejected");
    check(!parse(QByteArray(4097,'x')),"Oversized datagram refused");
    for(int n=0;n<fixture.size();++n){auto b=fixture.first(n);if(!b.contains("00030010"))check(!parse(b),"Truncated identity cannot establish discovery");}
    check(privateConsoleAddress(address)&&privateConsoleAddress(QHostAddress("172.31.255.1"))&&privateConsoleAddress(QHostAddress("192.168.1.1")),"RFC1918 accepted");
    for(const auto text:{"8.8.8.8","127.0.0.1","172.32.0.1","224.0.0.1","255.255.255.255","::ffff:10.0.0.42"})check(!privateConsoleAddress(QHostAddress(text)),"Non-LAN target refused");
    check(discoveryRequest().endsWith('\0')&&!discoveryRequest().contains("credential"),"Discovery carries no credentials");
    check(discoveryLanPeer(address,QHostAddress("10.0.0.10"),24),"Broadcast reply from local LAN accepted");
    for(const auto peer:{"10.0.1.42","10.0.0.0","10.0.0.255","10.0.0.10","8.8.8.8","127.0.0.1"})
        check(!discoveryLanPeer(QHostAddress(peer),QHostAddress("10.0.0.10"),24),"Off-subnet, self, broadcast and invalid peers refused");
    check(!discoveryLanPeer(address,QHostAddress("10.0.0.10"),0),"Invalid interface prefix refused");
    std::cout<<"Native PS5 discovery validation passed\n";
}
