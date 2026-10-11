#include "remote/stream_session.h"
#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtEndian>
#include <cstdlib>
#include <iostream>
using namespace apollo::remote;
namespace core=apollo::core;
void check(bool ok,const char* message) {if(!ok) {std::cerr<<message<<'\n';std::exit(1);}}
QByteArray info() {
    const auto resolution=stream::integer(1,640)+stream::integer(2,360)+stream::bytes(3,"synthetic video header");
    return stream::integer(1,13)+stream::bytes(15,stream::bytes(1,resolution)+stream::bytes(2,QByteArray(14,'\0')));
}
int main(int argc,char** argv) {
    QCoreApplication app(argc,argv);
    check(stream::heartbeat().toHex()=="0803" && stream::streamInfoAck().toHex()=="080e" &&
        stream::controllerConnection(true).toHex()=="0815b2010410011806","Protocol scalar wire fixtures differ");
    for(const auto& bad:{"", "00", "088000", "08010801", "08ffffffffffffffffff02", "080112ffff7f", "0b", "08011a01"})
        check(!stream::decode(QByteArray::fromHex(bad)),"Malformed/truncated/ambiguous protobuf accepted");
    check(!stream::decode(QByteArray(8193,'x')),"Oversized protobuf accepted");
    auto parsedInfo=stream::decode(info());check(parsedInfo && stream::validStreamInfo(*parsedInfo),"Valid streaminfo rejected");
    auto duplicate=stream::decode(info()+stream::bytes(15,"x"));check(duplicate && !stream::validStreamInfo(*duplicate),"Duplicate stream description accepted");
    auto truncated=stream::decode(stream::integer(1,13)+stream::bytes(15,stream::bytes(2,QByteArray(13,'a'))));
    check(truncated && !stream::validStreamInfo(*truncated),"Short audio header accepted");

    const auto a=StreamCrypto::derive(QByteArray(16,'h'),QByteArray(32,'s'),2);
    const auto b=StreamCrypto::derive(QByteArray(16,'h'),QByteArray(32,'s'),3);check(a && b,"Test keys failed");
    ReliableChannel tx(0xfffffffdu,20),rx(20,0xfffffffdu);
    check(tx.setCrypto(*a,*b) && rx.setCrypto(*b,*a),"Crypto installation failed");
    const QByteArray original(5000,'m');check(tx.queue(original,1,0),"Fragmentation queue failed");
    const auto packets=tx.packets(0);check(packets.size()==5,"Unexpected fragment count");
    QList<StreamData> received;
    for(int i=packets.size()-1;i>=0;--i) received+=rx.receive(packets[i],1);
    check(received.size()==1 && received[0].bytes==original && received[0].authenticated && !rx.failed(),"Reordering/wrap/fragmentation failed");
    for(const auto& p:packets) check(rx.receive(p,2).isEmpty(),"Replay delivered a second message");
    auto ack=rx.packets(2);check(ack.size()==1,"Cumulative ACK missing");
    auto tampered=ack[0];tampered[17]^=1;tx.receive(tampered,2);check(!tx.idle(),"Unauthenticated ACK changed state");
    tx.receive(ack[0],2);check(tx.idle() && tx.authenticatedAcknowledgments()==5,"Cumulative ACK did not clear actual sends");
    check(tx.queue("later",1,3),"Second queue failed");const auto next=tx.packets(3);
    // Control GMAC excludes the wire key-position field. Its nonce identifies
    // a 16-byte block; altering low four position bits is not covered by this
    // protocol. Alter a full block here, and use sequence numbers for replay.
    for(qsizetype i=0;i<next[0].size();++i) {auto bad=next[0];bad[i]^=(i==12?16:1);check(rx.receive(bad,3).isEmpty(),"Tampered authenticated packet delivered");}
    const auto fresh=rx.receive(next[0],4);check(fresh.size()==1 && fresh[0].bytes=="later","Tamper attempt poisoned receive counter");
    check(tx.packets(502).isEmpty() && tx.packets(503)==next,"Retry changed wire/key or deadline");
    for(int n=2;n<6;++n) check(tx.packets(3+n*500)==next,"Retry limit fired early");
    check(tx.packets(3003).isEmpty() && tx.failed(),"Retry limit ignored");
    ReliableChannel timeout(1,2);check(timeout.queue("hi",1,10),"Time fixture setup failed");
    timeout.packets(9);check(timeout.failed(),"Clock reversal accepted");

    core::ControllerState pad;pad.connected=true;
    check(feedbackState(pad)->toHex()=="a0ff7fff7fff7fff7f9999ff7ffef7ef1f0000000000000000000001","Reference neutral feedback differs");
    pad.sticks={-1,1,16384.0f/32767.0f,-0.5f};
    check(feedbackState(pad)->toHex()=="a0ff7fff7fff7fff7f9999ff7ffef7ef1f80007fff4000c000000001","Reference stick extremes differ");
    pad.sticks={123.0f/32767.0f,-987.0f/32768.0f,0,5432.0f/32767.0f};
    check(feedbackState(pad)->toHex()=="a0ff7fff7fff7fff7f9999ff7ffef7ef1f007bfc2500001538000001","Reference intermediate sticks differ");
    check(feedbackButton(core::Button::South,true).toHex()=="8088ff" && feedbackButton(core::Button::South,false).toHex()=="808800" &&
        feedbackButton(core::Button::Start,true).toHex()=="80ac" && feedbackButton(core::Button::Start,false).toHex()=="808c","Button protocol fixtures differ");
    FeedbackEncoder encoder;pad.sticks={};
    auto initial=encoder.update(pad,0);check(initial.size()==2 && initial[1].bytes.size()==48,"Initial explicit releases missing");
    pad.buttons=1;pad.sticks[0]=1;auto held=encoder.update(pad,8);check(held.size()==2 && held[1].bytes.startsWith(QByteArray::fromHex("8088ff")),"Press event missing");
    auto release=encoder.update(core::ControllerState{},8,true);
    check(release.size()==2 && release[0].bytes==*feedbackState(core::ControllerState{}) && release[1].bytes.startsWith(QByteArray::fromHex("808800")),"Same-tick stop did not release sticks/buttons");

    // Synthetic peer exercises the real key exchange, encrypted launch profile,
    // fragmented BIG, authenticated STREAMINFO and ACKs through orderly stop.
    const auto secrets=SessionSecrets::derive(QByteArray(16,'n'),QByteArray(16,'p'));check(bool(secrets),"Control secrets failed");
    for(const bool manual:{false,true}) {
    StreamSession session(100,200,*secrets,"ABCDEFGHIJKLMNOP",0,manual);
    check(!session.controller(pad,0),"Output permitted before authentication");
    ReliableChannel console(200,100);QList<StreamData> bigMessages;
    for(const auto& packet:session.packets(0)) bigMessages+=console.receive(packet,0);
    check(bigMessages.size()==1,"BIG fragmentation did not arrive");
    const auto big=stream::decode(bigMessages[0].bytes);check(big && big->type==0,"BIG missing");
    const auto* bigField=stream::one(big->fields,2,2);check(bigField,"BIG payload missing");
    const auto bigFields=stream::fields(bigField->bytes);check(bool(bigFields),"BIG parse failed");
    const auto* profile=stream::one(*bigFields,3,2);const auto* clientPublic=stream::one(*bigFields,5,2);const auto* clientSig=stream::one(*bigFields,6,2);
    check(profile && clientPublic && clientSig,"BIG crypto fields missing");
    auto json=QByteArray::fromBase64(profile->bytes);const auto mask=secrets->transform(QByteArray(json.size(),'\0'),0,true);check(bool(mask),"Launch mask failed");
    for(qsizetype i=0;i<json.size();++i) json[i]^=(*mask)[i];check(json.endsWith('\0'),"Launch null terminator missing");json.chop(1);
    const auto document=QJsonDocument::fromJson(json);check(document.isObject(),"Launch is not compact JSON under protocol encryption");
    const auto hk=QByteArray::fromBase64(document.object()["handshakeKey"].toString().toLatin1());check(hk.size()==16,"Handshake key missing");
    auto peer=StreamKeyExchange::create();check(bool(peer),"Peer key creation failed");
    const auto shared=peer->sharedSecret(clientPublic->bytes,clientSig->bytes,hk);const auto signature=peer->signature(hk);
    check(shared && signature,"Peer rejected client signature");
    const auto bangBody=stream::integer(1,12)+stream::integer(2,123)+stream::integer(3,1)+stream::integer(4,1)+
        stream::bytes(5,"")+stream::bytes(8,peer->publicKey())+stream::bytes(9,*signature);
    const auto bang=stream::integer(1,1)+stream::bytes(3,bangBody);
    check(console.queue(bang,1,1),"Peer BANG queue failed");
    for(const auto& packet:console.packets(1)) session.receive(packet,1);
    check(session.keysVerified() && session.state()==StreamSession::State::AwaitInfo,"Native stream did not authenticate peer");
    const auto peerOut=StreamCrypto::derive(hk,*shared,3),peerIn=StreamCrypto::derive(hk,*shared,2);
    check(peerOut && peerIn && console.setCrypto(*peerOut,*peerIn),"Peer stream keys failed");
    check(console.queue(info(),9,2),"Streaminfo queue failed");
    for(const auto& packet:console.packets(2)) session.receive(packet,2);
    check(session.infoAccepted() && session.state()==StreamSession::State::Observing,"Authenticated stream info not accepted");
    int disconnects=0,controllers=0,feedbackPackets=0;QByteArray lastSticks;
    bool stopped=false;
    for(qint64 now=3;now<6000 && session.state()!=StreamSession::State::Complete;now+=100) {
        if(manual && session.manualReady()) check(session.controller(pad,now),"Manual output rejected after verified ACKs");
        if(manual && !stopped && now>=3100) {session.cancel(now);stopped=true;}
        for(const auto& packet:session.packets(now)) {
          if(packet[0]==1 || packet[0]==6) {
            check(manual && packet.size()>12,"Feedback appeared in input-free test");
            const auto position=qFromBigEndian<quint32>(packet.constData()+4);
            auto authenticated=packet;authenticated.replace(8,4,QByteArray(4,'\0'));
            check(peerIn->verify(authenticated,position,packet.sliced(8,4)),"Feedback MAC invalid");
            const auto plaintext=peerIn->transform(packet.sliced(12),quint64(position)+16);check(bool(plaintext),"Feedback decryption failed");
            if(packet[0]==6) lastSticks=*plaintext;
            ++feedbackPackets;continue;
          }
          for(const auto& data:console.receive(packet,now)) {
            const auto msg=stream::decode(data.bytes);check(msg && data.authenticated,"Unsigned/invalid post-key client message");
            if(msg->type==8) ++disconnects;
            else if(msg->type==21) ++controllers;
            else check(msg->type==3 || msg->type==14,"Unexpected client message/input");
          }
        }
        for(const auto& packet:console.packets(now)) session.receive(packet,now);
    }
    check(session.state()==StreamSession::State::Complete && disconnects==1 && controllers==1 && session.authenticatedAcknowledgments()>=2,"Full stream acceptance/disconnect failed");
    check(!console.failed(),"Synthetic peer failed");
    if(manual) check(feedbackPackets>5 && lastSticks==*feedbackState(core::ControllerState{}),"Manual stop left non-neutral sticks");
    else check(feedbackPackets==0,"Input-free probe sent feedback");
    check(!session.controller(pad,6000),"Stopped session accepted input");
    }
    std::cout<<"Bounded protobuf, authenticated reliability and simulated PS5 stream acceptance passed\n";
}
