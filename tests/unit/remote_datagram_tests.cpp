#include "remote/datagram.h"
#include <cstdlib>
#include <iostream>
using namespace apollo::remote;
void check(bool ok,const char* message) { if(!ok) {std::cerr<<message<<'\n';std::exit(1);} }
int main() {
    const QHostAddress console("10.0.0.42");
    DatagramHandshake flow(console,9297,0x11223344);
    const auto init=flow.next(0);
    // Independent wire fixture from the documented field sizes/order. No
    // encoder used to form these expected bytes.
    check(init && init->toHex()=="000000000000000000000000000100001411223344000190000064006411223344","INIT wire format wrong");
    const auto payload=QByteArray::fromHex("55667788000190000064006455667788")+QByteArray(32,'c');
    const auto ack=QByteArray::fromHex("0011223344000000000000000002000034")+payload;
    check(!flow.receive(ack,QHostAddress("10.0.0.43"),9297,1),"Foreign sender accepted");
    check(!flow.receive(ack,console,9296,2),"Wrong port accepted");
    check(flow.receive(ack,console,9297,3) && flow.state()==DatagramHandshake::State::AwaitCookie,"INIT_ACK rejected");
    const auto cookie=flow.next(3);
    check(cookie && *cookie==QByteArray::fromHex("005566778800000000000000000a000024")+QByteArray(32,'c'),"COOKIE wire format wrong");
    check(!flow.receive(ack,console,9297,4) && !flow.next(4),"Duplicate init caused state regression or immediate resend");
    const auto cookieAck=QByteArray::fromHex("001122334400000000000000000b000004");
    check(flow.receive(cookieAck,console,9297,5) && flow.state()==DatagramHandshake::State::CookieExchanged && !flow.next(6),"Cookie acknowledgement failed");
    check(flow.peer()->remoteTag==0x55667788 && flow.peer()->cookie==QByteArray(32,'c'),"Negotiated fields damaged");
    for(qsizetype i=0;i<ack.size();++i) check(!decodeDatagram(ack.first(i),0x11223344),"Truncated datagram accepted");
    for(auto position:{0,1,13,15,16}) {auto bad=ack;bad[position]=static_cast<char>(0xff);check(!decodeDatagram(bad,0x11223344),"Bad header accepted");}
    check(!decodeDatagram(ack+"x",0x11223344) && !decodeDatagram(QByteArray(65536,'x'),0x11223344),"Oversized datagram accepted");
    for(auto position:{5,9,14,17,18,19,20,25,26,27,28}) {
        auto bad=ack;
        if(position==5 || position==9 || position==14) bad[position]=1;
        else if(position>=17 && position<=20) { for(int n=17;n<=20;++n) bad[n]=0; }
        else {bad[25]=bad[26]=bad[27]=bad[28]=0;}
        const auto frame=decodeDatagram(bad,0x11223344);
        check(frame && !decodeInitAck(*frame),"Invalid handshake fields accepted");
    }
    DatagramHandshake resend(console,9297,1);
    const auto one=resend.next(10);check(one && !resend.next(1009) && resend.next(1010)==one && resend.next(2010)==one,"Retry scheduling wrong");
    check(!resend.next(3010) && resend.state()==DatagramHandshake::State::Failed,"Retry limit ignored");
    DatagramHandshake early(console,9297,0x11223344);
    check(!early.receive(ack,console,9297,0),"Unsolicited ack accepted");
    early.next(1);check(!early.receive(cookieAck,console,9297,2),"Wrong handshake phase accepted");
    check(early.receive(ack,console,9297,3) && !early.receive(cookieAck,console,9297,4),"Cookie ack before cookie send accepted");
    early.next(4);check(!early.receive(cookieAck,console,9297,8001) && early.state()==DatagramHandshake::State::Failed,"Expired handshake accepted");
    DatagramHandshake clock(console,9297,1);clock.next(10);check(!clock.next(9) && clock.state()==DatagramHandshake::State::Failed,"Reversed clock accepted");
    DatagramHandshake invalid(QHostAddress("8.8.8.8"),9297,1);check(invalid.state()==DatagramHandshake::State::Failed,"Public target accepted");
    DatagramHandshake zero(console,9297,0);check(zero.state()==DatagramHandshake::State::Failed,"Zero tag accepted");
    std::cout<<"Remote Play datagram framing and bounded handshake checks passed\n";
}
