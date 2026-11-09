#include "remote/media_receiver.h"
#include "remote/stream_messages.h"
#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QtEndian>
#include <cstdlib>
#include <iostream>
using namespace apollo::remote;
void check(bool ok,const char* why){if(!ok){std::cerr<<why<<'\n';std::exit(1);}}

// Synthetic PS5 v12 packets: wire offsets independently checked against pinned
// protocol documentation in docs/apollo-macos-remote-play.md. No customer data.
QByteArray packet(const StreamCrypto& crypto,bool video,quint16 frame,quint32 packed,
    quint64 position,QByteArray plain,bool nalu=true,int profile=0){
    QByteArray wire((video?21:20)+(nalu?3:0),'\0');wire[0]=char((video?2:3)|(nalu?16:0));
    qToBigEndian<quint16>(frame,wire.data()+3);qToBigEndian<quint32>(packed,wire.data()+5);
    wire[9]=video?0:5;qToBigEndian<quint32>(quint32(position),wire.data()+14);
    if(video)wire[20]=char(profile<<5);
    const auto cipher=crypto.transform(plain,position+16);check(bool(cipher),"Fixture encryption failed");wire+=*cipher;
    const auto tag=crypto.mac(wire,position);check(bool(tag),"Fixture authentication failed");wire.replace(10,4,*tag);return wire;
}
int main(int argc,char** argv){
    QCoreApplication app(argc,argv);
    const auto crypto=StreamCrypto::derive(QByteArray(16,'h'),QByteArray(32,'s'),3);check(bool(crypto),"Fixture keys failed");
    QList<QByteArray> video,audio;int lost=0;
    PlaybackHooks hooks;hooks.video=[&](const QByteArray& bytes,int p){check(p==0,"Wrong profile");video+=bytes;};
    hooks.audio=[&](const QByteArray& bytes){audio+=bytes;};hooks.lostVideoFrame=[&]{++lost;};
    MediaDescription description{{{1280,720,"header"}},2,48000,480};
    MediaReceiver receiver(hooks);receiver.setCrypto(*crypto);receiver.configure(description);
    const auto unit1=packet(*crypto,true,1,(1<<21)|(1<<10),64,QByteArray::fromHex("0000")+"world");
    const auto unit0=packet(*crypto,true,1,1<<10,16,QByteArray::fromHex("0000")+"hello");
    for(int i=0;i<unit1.size();++i){auto corrupt=unit1;corrupt[i]^=16;check(!receiver.receive(corrupt,0),"Tampered media accepted");}
    check(receiver.receive(unit1,1)&&video.isEmpty(),"Partial frame prematurely emitted");
    check(receiver.receive(unit0,2)&&video==QList<QByteArray>{"helloworld"},"Out-of-order reassembly failed");
    check(!receiver.receive(unit0,3),"Media replay accepted");
    check(!receiver.receive(packet(*crypto,true,1,0,128,QByteArray::fromHex("0000")+"old"),3),"Old video emitted");
    check(receiver.receive(packet(*crypto,true,2,1<<10,256,QByteArray::fromHex("0000")+"partial"),4),"Incomplete frame rejected");
    check(receiver.receive(packet(*crypto,true,3,0,512,QByteArray::fromHex("0000")+"next",false),5),"Following frame rejected");
    check(video.size()==1,"Pending frame order ignored");receiver.tick(44);
    check(lost==1&&receiver.takeRecoveryRequest()&&!receiver.takeRecoveryRequest()&&video.back()=="next","Loss did not recover");
    check(!receiver.receive(packet(*crypto,true,4,0,1024,QByteArray::fromHex("0000")+"bad",true,7),45),"Unknown profile accepted");
    check(!receiver.receive(packet(*crypto,true,4,512<<10,1024,QByteArray::fromHex("0000")+"bad"),45),"Unbounded frame accepted");
    const auto a=packet(*crypto,false,100,(3<<8)|1,1024,"one");
    check(receiver.receive(a,46)&&audio==QList<QByteArray>{"one"},"Audio source failed");
    check(receiver.receive(packet(*crypto,false,102,(1<<16)|(3<<8)|0x11,2048,"thrtwo",false),47),"Audio recovery rejected");
    check(audio==QList<QByteArray>{"one","two","thr"},"Redundant audio ordering failed");
    check(!receiver.receive(a,48)&&audio.size()==3,"Audio replay duplicated sound");
    check(!receiver.receive(packet(*crypto,false,103,(4<<8)|1,4096,"bad"),49),"Truncated audio accepted");
    MediaReceiver wrap(hooks);wrap.setCrypto(*crypto);wrap.configure(description);
    for(auto entry:QList<QPair<quint16,quint64>>{{65534,0x7ffffff0ULL},{65535,0xffffffe0ULL},{0,0x100000010ULL}})
        check(wrap.receive(packet(*crypto,true,entry.first,0,entry.second,QByteArray::fromHex("0000")+"wrap"),50),"Frame/key-position wrap failed");
    check(!wrap.receive(packet(*crypto,true,65535,0,0xffffffe0ULL,QByteArray::fromHex("0000")+"wrap"),51),"Prior epoch replay accepted");
    // The Mac profile must still fit the encrypted launch-message bound.
    auto secrets=SessionSecrets::derive(QByteArray(16,'n'),QByteArray(16,'p'));check(bool(secrets),"Secrets failed");
    auto launch=stream::launchSpec(*secrets,QByteArray(16,'k'),true);check(bool(launch),"Playback launch profile exceeded wire bound");
    auto json=QByteArray::fromBase64(*launch);auto mask=secrets->transform(QByteArray(json.size(),'\0'),0,true);check(bool(mask),"Launch decrypt failed");
    for(int i=0;i<json.size();++i)json[i]^=(*mask)[i];json.chop(1);auto object=QJsonDocument::fromJson(json).object();
    auto resolution=object["streamResolutions"].toArray()[0].toObject();
    check(resolution["maxFps"].toInt()==60&&resolution["resolution"].toObject()["width"].toInt()==1280,"Wrong playback resolution");
    const auto mtu=object["network"].toObject()["mtu"].toInt();
    check(mtu>=576&&mtu+28<=1280,"Playback packets exceed the routed IPv4/UDP tunnel budget");
    QByteArray audioHeader(14,'\0');audioHeader[0]=2;audioHeader[1]=16;qToBigEndian<quint32>(48000,audioHeader.data()+2);qToBigEndian<quint32>(480,audioHeader.data()+6);
    const auto videoHeader=stream::integer(1,1280)+stream::integer(2,720)+stream::bytes(3,"header");
    auto info=stream::decode(stream::integer(1,13)+stream::bytes(15,stream::bytes(1,videoHeader)+stream::bytes(2,audioHeader)));
    check(info&&stream::mediaDescription(*info)&&stream::mediaDescription(*info)->samples==480,"Audio/video description failed");
    audioHeader[0]=6;info=stream::decode(stream::integer(1,13)+stream::bytes(15,stream::bytes(1,videoHeader)+stream::bytes(2,audioHeader)));
    check(info&&!stream::mediaDescription(*info),"Unsupported audio channels accepted");
    std::cout<<"Authenticated media, reorder, replay, loss, rollover and playback-profile checks passed\n";
}
