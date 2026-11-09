#include "stream_messages.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtEndian>
#include <limits>

namespace apollo::remote::stream {
namespace {
QByteArray varint(quint64 value) {
    QByteArray out;
    do {const auto low=value&127;value>>=7;out.append(static_cast<char>(low|(value?128:0)));} while(value);
    return out;
}
std::optional<quint64> readVarint(QByteArrayView input,qsizetype& at) {
    quint64 value=0;
    for(int n=0;n<10 && at<input.size();++n) {
        const auto c=static_cast<quint8>(input[at++]);
        if(n==9 && c>1) return {};
        value|=quint64(c&127)<<(n*7);
        if(!(c&128)) {if(n && c==0) return {};return value;}
    }
    return {};
}
std::optional<Fields> nested(const Fields& parent,quint32 field) {
    const auto* part=one(parent,field,2);if(!part) return {};
    return fields(part->bytes);
}
bool u32(const Fields& f,quint32 number) {
    const auto* p=one(f,number,0);return p && p->integer<=std::numeric_limits<quint32>::max();
}
}
std::optional<Fields> fields(QByteArrayView input) {
    if(input.size()>MessageLimit) return {};
    Fields out;qsizetype at=0;
    while(at<input.size()) {
        if(out.size()>=128) return {};
        const auto key=readVarint(input,at);
        if(!key || *key<8 || (*key>>3)>0x1fffffff) return {};
        Field f;f.number=static_cast<quint32>(*key>>3);f.wire=static_cast<quint8>(*key&7);
        if(f.wire==0) {const auto v=readVarint(input,at);if(!v) return {};f.integer=*v;}
        else if(f.wire==1 || f.wire==5) {
            const qsizetype size=f.wire==1?8:4;
            if(input.size()-at<size) return {};f.bytes=input.sliced(at,size).toByteArray();at+=size;
        } else if(f.wire==2) {
            const auto size=readVarint(input,at);
            if(!size || *size>quint64(input.size()-at)) return {};
            f.bytes=input.sliced(at,static_cast<qsizetype>(*size)).toByteArray();at+=*size;
        } else return {};
        out.push_back(std::move(f));
    }
    return out;
}
const Field* one(const Fields& f,quint32 number,quint8 wire) {
    const Field* result=nullptr;
    for(const auto& field:f) if(field.number==number) {
        if(result || field.wire!=wire) return nullptr;
        result=&field;
    }
    return result;
}
QByteArray integer(quint32 field,quint64 value) {
    if(!field || field>0x1fffffff) return {};
    return varint(quint64(field)<<3)+varint(value);
}
QByteArray bytes(quint32 field,QByteArrayView value) {
    if(!field || field>0x1fffffff || value.size()>MessageLimit) return {};
    return varint((quint64(field)<<3)|2)+varint(value.size())+value.toByteArray();
}
std::optional<Message> decode(QByteArrayView input) {
    auto f=fields(input);if(!f) return {};
    const auto* type=one(*f,1,0);if(!type || type->integer>32) return {};
    return Message{static_cast<quint32>(type->integer),std::move(*f)};
}
std::optional<QByteArray> launchSpec(const SessionSecrets& secrets,QByteArrayView handshakeKey,bool playback) {
    if(handshakeKey.size()!=16) return {};
    // Protocol field names/values referenced from the pinned public client.
    // These legacy profile strings are protocol placeholders, not credentials.
    // The default input-only test discards low-bandwidth media. Playback asks
    // for 720p60 AVC. A conservative 1200-byte media MTU also fits a
    // 1280-byte tunnel route without requiring IP fragmentation. Input-only
    // Windows sessions retain their original LAN MTU.
    // Microphone transmission is never requested.
    const QJsonObject resolution{{"resolution",QJsonObject{{"width",playback?1280:640},{"height",playback?720:360}}},{"maxFps",playback?60:30},{"score",10}};
    QJsonObject root{
        {"sessionId","ApolloSession"},{"streamResolutions",QJsonArray{resolution}},{"slotId",1},
        {"network",QJsonObject{{"bwKbpsSent",playback?10000:1000},{"bwLoss",0.001},{"mtu",playback?1200:1454},{"rtt",5},{"ports",QJsonArray{53,2053}}}},
        {"appSpecification",QJsonObject{{"minFps",30},{"minBandwidth",0},{"extTitleId","ps3"},{"version",1},
            {"timeLimit",1},{"startTimeout",100},{"afkTimeout",100},{"afkTimeoutDisconnect",100}}},
        {"konan",QJsonObject{{"ps3AccessToken","accessToken"},{"ps3RefreshToken","refreshToken"}}},
        {"requestGameSpecification",QJsonObject{{"model","bravia_tv"},{"platform","android"},{"audioChannels","5.1"},
            {"language","sp"},{"acceptButton","X"},{"connectedControllers",QJsonArray{"xinput","ds3","ds4"}},
            {"yuvCoefficient","bt601"},{"videoEncoderProfile","hw4.1"},{"audioEncoderProfile","audio1"},{"adaptiveStreamMode","resize"}}},
        {"userProfile",QJsonObject{{"onlineId","psnId"},{"npId","npId"},{"region","US"},{"languagesUsed",QJsonArray{"en","jp"}}}},
        {"videoCodec","avc"},{"dynamicRange","SDR"},{"handshakeKey",QString::fromLatin1(handshakeKey.toByteArray().toBase64())}
    };
    auto json=QJsonDocument(root).toJson(QJsonDocument::Compact);json.append('\0');
    if(json.size()>1024) return {};
    // This protocol XORs JSON with CFB-encrypted zeros; direct CFB(JSON) is
    // different after the first block and cannot be substituted here.
    auto mask=secrets.transform(QByteArray(json.size(),'\0'),0,true);if(!mask) return {};
    for(qsizetype i=0;i<json.size();++i) (*mask)[i]=static_cast<char>(static_cast<quint8>((*mask)[i])^static_cast<quint8>(json[i]));
    return mask->toBase64();
}
std::optional<QByteArray> big(QByteArrayView sessionId,QByteArrayView launch,QByteArrayView pub,QByteArrayView sig) {
    QByteArray prefixed(1,static_cast<char>(sessionId.size()));prefixed+=sessionId.toByteArray();
    if(!validSessionId(prefixed) || launch.isEmpty() || launch.size()>1400 || pub.size()!=65 || pub[0]!=4 || sig.size()!=32) return {};
    const auto payload=integer(1,12)+bytes(2,sessionId)+bytes(3,launch)+bytes(4,QByteArray(4,'\0'))+bytes(5,pub)+bytes(6,sig);
    return integer(1,0)+bytes(2,payload);
}
std::optional<Bang> bang(const Message& message) {
    if(message.type!=1) return {};
    const auto f=nested(message.fields,3);if(!f || !u32(*f,1) || !u32(*f,2)) return {};
    const auto* accepted=one(*f,3,0);const auto* version=one(*f,4,0);const auto* session=one(*f,5,2);
    const auto* pub=one(*f,8,2);const auto* sig=one(*f,9,2);
    if(!accepted || accepted->integer!=1 || !version || version->integer!=1 || !session || session->bytes.size()>128 ||
        !pub || pub->bytes.size()!=65 || pub->bytes[0]!=4 || !sig || sig->bytes.size()!=32) return {};
    return Bang{pub->bytes,sig->bytes};
}
bool validStreamInfo(const Message& message) {
    if(message.type!=13) return false;
    const auto f=nested(message.fields,15);if(!f) return false;
    const auto* audio=one(*f,2,2);if(!audio || audio->bytes.size()!=14) return false;
    int profiles=0;
    for(const auto& field:*f) if(field.number==1) {
        if(field.wire!=2 || ++profiles>8) return false;
        const auto r=fields(field.bytes);if(!r) return false;
        const auto* w=one(*r,1,0);const auto* h=one(*r,2,0);const auto* header=one(*r,3,2);
        if(!w || !h || w->integer<64 || w->integer>3840 || h->integer<64 || h->integer>2160 ||
            !header || header->bytes.isEmpty() || header->bytes.size()>2048) return false;
    }
    return profiles>0;
}
std::optional<MediaDescription> mediaDescription(const Message& message) {
    if(!validStreamInfo(message)) return {};
    const auto f=nested(message.fields,15);const auto* audio=one(*f,2,2);
    MediaDescription result;
    result.channels=quint8(audio->bytes[0]);
    result.rate=qFromBigEndian<quint32>(audio->bytes.constData()+2);
    result.samples=qFromBigEndian<quint32>(audio->bytes.constData()+6);
    if(result.channels!=2 || result.rate!=48000 || result.samples<120 || result.samples>5760) return {};
    for(const auto& field:*f) if(field.number==1) {
        const auto profile=fields(field.bytes);
        result.video.push_back({int(one(*profile,1,0)->integer),int(one(*profile,2,0)->integer),one(*profile,3,2)->bytes});
    }
    return result;
}
QByteArray heartbeat() {return integer(1,3);}
QByteArray streamInfoAck() {return integer(1,14);}
QByteArray controllerConnection(bool connected) {return integer(1,21)+bytes(22,integer(2,connected)+integer(3,6));}
QByteArray disconnect() {return integer(1,8)+bytes(10,bytes(1,"Apollo disconnected"));}
}
