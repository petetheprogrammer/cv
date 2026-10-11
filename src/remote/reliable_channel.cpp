#include "reliable_channel.h"
#include "stream_messages.h"
#include <QtEndian>
#include <algorithm>
#include <limits>

namespace apollo::remote {
namespace {
constexpr quint32 Window=32;
constexpr qsizetype PacketSize=1200;
bool before(quint32 a,quint32 b) {return a!=b && quint32(b-a)<0x80000000u;}
}
ReliableChannel::ReliableChannel(quint32 localTag,quint32 remoteTag)
    :localTag_(localTag),remoteTag_(remoteTag),nextOut_(localTag),nextIn_(remoteTag),lastAck_(localTag-1) {
    failed_=!localTag || !remoteTag;
}
bool ReliableChannel::clock(qint64 now) {
    if(failed_) return false;
    if(now<0 || now<lastNow_ || now>std::numeric_limits<qint64>::max()-10000) {failed_=true;return false;}
    lastNow_=now;
    if(assembling_ && now-assemblyStarted_>3000) {failed_=true;return false;}
    return true;
}
bool ReliableChannel::setCrypto(StreamCrypto outgoing,StreamCrypto incoming) {
    if(failed_ || outgoing_ || incoming_ || assembling_) {failed_=true;return false;}
    outgoing_=std::move(outgoing);incoming_=std::move(incoming);
    // Only call after a verified BANG proves the entire initial BIG arrived.
    // Never retransmit unsigned setup packets in the authenticated phase.
    sent_.clear();lastAck_=nextOut_-1;
    // Previously received unsigned future frames cannot cross this boundary.
    received_.clear();return true;
}
std::optional<QByteArray> ReliableChannel::encode(quint8 type,quint8 flags,QByteArray payload) {
    DatagramFrame frame{remoteTag_,static_cast<quint32>(nextPosition_),type,flags,QByteArray(4,'\0'),std::move(payload)};
    if(!outgoing_) frame.keyPosition=0;
    auto wire=encodeDatagram(frame);if(!wire) {failed_=true;return {};}
    if(outgoing_) {
        // Whole fresh blocks prevent different messages reusing a GMAC nonce.
        const quint64 advance=(quint64(wire->size())+15)&~quint64(15);
        if(nextPosition_>std::numeric_limits<quint64>::max()-65536-advance) {failed_=true;return {};}
        wire->replace(9,4,QByteArray(4,'\0'));
        const auto mac=outgoing_->mac(*wire,nextPosition_);
        if(!mac) {failed_=true;return {};}
        wire->replace(5,4,*mac);qToBigEndian(static_cast<quint32>(nextPosition_),wire->data()+9);
        nextPosition_+=advance;
    }
    return wire;
}
bool ReliableChannel::queue(QByteArrayView data,quint16 channel,qint64 now) {
    if(!clock(now) || data.isEmpty() || data.size()>stream::MessageLimit || channel>=100) return false;
    const auto count=(data.size()+1173)/1174;
    if(sent_.size()+count>Window) {failed_=true;return false;}
    qsizetype at=0;bool first=true;
    while(at<data.size()) {
        const auto amount=std::min<qsizetype>(data.size()-at,PacketSize-(first?26:25));
        QByteArray payload(first?9:8,'\0');qToBigEndian(nextOut_,payload.data());qToBigEndian(channel,payload.data()+4);
        payload+=data.sliced(at,amount).toByteArray();at+=amount;
        const auto wire=encode(0,at==data.size()?1:0,std::move(payload));if(!wire) return false;
        sent_.push_back({nextOut_++,*wire,now,0});first=false;
    }
    return true;
}
std::optional<QByteArray> ReliableChannel::feedback(quint8 type,quint16 sequence,QByteArrayView payload) {
    if(failed_ || !outgoing_ || (type!=1 && type!=6) || payload.isEmpty() || payload.size()>128 ||
        (type==6 && payload.size()!=28) || nextPosition_>std::numeric_limits<quint64>::max()-65536) return {};
    QByteArray wire(12,'\0');wire[0]=static_cast<char>(type);qToBigEndian(sequence,wire.data()+1);
    qToBigEndian(static_cast<quint32>(nextPosition_),wire.data()+4);
    const auto cipher=outgoing_->transform(payload,nextPosition_+16);if(!cipher) return {};
    wire+=*cipher;
    // Feedback authenticates the transmitted position too, unlike control.
    const auto mac=outgoing_->mac(wire,nextPosition_);if(!mac) return {};
    wire.replace(8,4,*mac);nextPosition_+=(quint64(payload.size())+31)&~quint64(15);
    return wire;
}
QList<QByteArray> ReliableChannel::packets(qint64 now) {
    QList<QByteArray> out;if(!clock(now)) return out;
    if(ackPending_) {
        QByteArray body(12,'\0');qToBigEndian(nextIn_-1,body.data());qToBigEndian(quint32(0x19000),body.data()+4);
        const auto ack=encode(3,0,std::move(body));if(!ack) return {};
        out.push_back(*ack);ackPending_=false;
    }
    for(auto& packet:sent_) if(now>=packet.due) {
        if(packet.attempts>=6) {failed_=true;return {};}
        out.push_back(packet.wire);++packet.attempts;packet.due=now+500;
    }
    return out;
}
std::optional<quint64> ReliableChannel::expand(quint32 low) const {
    quint64 value=(remotePosition_&~quint64(0xffffffff))|low;
    if(value<remotePosition_ && remotePosition_-value>0x80000000ULL) {
        if(value>std::numeric_limits<quint64>::max()-0x100000000ULL) return {};
        value+=0x100000000ULL;
    } else if(value>remotePosition_ && value-remotePosition_>0x80000000ULL) {
        if(value<0x100000000ULL) return {};value-=0x100000000ULL;
    }
    return value;
}
QList<StreamData> ReliableChannel::receive(QByteArrayView wire,qint64 now) {
    QList<StreamData> out;if(!clock(now)) return out;
    auto frame=decodeDatagram(wire,localTag_);
    if(!frame || (frame->type!=0 && frame->type!=3)) return out;
    quint64 position=0;
    if(incoming_) {
        const auto full=expand(frame->keyPosition);if(!full) return out;position=*full;
        auto authenticated=wire.toByteArray();authenticated.replace(5,8,QByteArray(8,'\0'));
        if(!incoming_->verify(authenticated,position,frame->mac)) return out;
    } else if(frame->keyPosition || frame->mac!=QByteArray(4,'\0')) return out;
    if(frame->type==3) {
        if(frame->flags || frame->payload.size()!=12 || frame->payload.sliced(8)!=QByteArray(4,'\0')) return out;
        const auto ack=qFromBigEndian<quint32>(frame->payload.constData());
        if(!before(ack,nextOut_) || before(ack,lastAck_)) return out;
        // No acknowledgement may remove a packet not actually sent yet.
        for(const auto& packet:sent_) if(!before(ack,packet.sequence) && packet.attempts==0) return out;
        if(incoming_) {remotePosition_=std::max(remotePosition_,position);++authenticated_;}
        if(ack==lastAck_) return out;
        lastAck_=ack;
        for(auto it=sent_.begin();it!=sent_.end();) {
            if(!before(ack,it->sequence)) {it=sent_.erase(it);if(incoming_) ++authenticatedAcks_;} else ++it;
        }
        return out;
    }
    if(frame->flags>1 || frame->payload.size()<9 || frame->payload[6]!=0 || frame->payload[7]!=0) return out;
    const auto sequence=qFromBigEndian<quint32>(frame->payload.constData());
    if(before(sequence,nextIn_)) {
        if(quint32(nextIn_-sequence)<=Window) ackPending_=true;
        return out; // Duplicate delivery never reaches application state.
    }
    if(quint32(sequence-nextIn_)>=Window || received_.contains(sequence)) return out;
    if(incoming_) {remotePosition_=std::max(remotePosition_,position);++authenticated_;}
    received_.insert(sequence,Part{std::move(*frame),incoming_.has_value()});
    while(received_.contains(nextIn_)) {
        auto part=received_.take(nextIn_++);ackPending_=true;
        const auto& body=part.frame.payload;
        const auto channel=qFromBigEndian<quint16>(body.constData()+4);
        if(channel>=100) {failed_=true;return {};}
        if(!assembling_) {
            assemblyChannel_=channel;assemblyType_=static_cast<quint8>(body[8]);
            assembly_=body.sliced(9);assemblyStarted_=now;assemblyAuthenticated_=part.authenticated;
        } else {
            if(channel!=assemblyChannel_ || part.authenticated!=assemblyAuthenticated_) {failed_=true;return {};}
            assembly_+=body.sliced(8);
        }
        if(assembly_.size()>stream::MessageLimit) {failed_=true;return {};}
        assembling_=part.frame.flags==0;
        if(!assembling_) {out.push_back({assemblyChannel_,assemblyType_,std::move(assembly_),assemblyAuthenticated_});assembly_.clear();}
    }
    return out;
}
}
