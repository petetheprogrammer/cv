#include "media_receiver.h"
#include <QtEndian>
#include <algorithm>
#include <limits>

namespace apollo::remote {
namespace {
bool newer(quint16 a, quint16 b) { return a != b && quint16(a-b) < 0x8000; }
}
void MediaReceiver::configure(const MediaDescription& value) {
    description_ = value; frames_.clear(); haveVideo_=haveAudio_=false;
    if(hooks_.description) hooks_.description(description_);
}
std::optional<quint64> MediaReceiver::expand(quint32 low) const {
    quint64 value=(position_ & ~quint64(0xffffffff)) | low;
    if(value<position_ && position_-value>0x80000000ULL) {
        if(value>std::numeric_limits<quint64>::max()-0x100000000ULL) return {};
        value+=0x100000000ULL;
    } else if(value>position_ && value-position_>0x80000000ULL) {
        if(value<0x100000000ULL) return {}; value-=0x100000000ULL;
    }
    return value;
}
void MediaReceiver::lose() {
    recovery_=true; if(hooks_.lostVideoFrame) hooks_.lostVideoFrame();
}
void MediaReceiver::flush(qint64 now) {
    while(!frames_.empty()) {
        auto& frame=frames_.front();
        const bool complete=frame.units.size()==frame.sources;
        if(!complete && frames_.size()<3 && now-frame.created<40) break;
        if(complete) {
            QByteArray bytes; bytes.reserve(frame.bytes);
            for(int i=0;i<frame.sources;++i) bytes+=frame.units.value(i);
            if(hooks_.video) hooks_.video(bytes,frame.profile);
        } else lose();
        videoIndex_=frame.index;haveVideo_=true;frames_.pop_front();
    }
}
void MediaReceiver::tick(qint64 now) { flush(now); }
bool MediaReceiver::receive(QByteArrayView wire,qint64 now) {
    if(!crypto_ || description_.video.isEmpty() || wire.size()<21 || wire.size()>2048 || now<0) return false;
    const auto type=quint8(wire[0])&15;
    if(type!=2 && type!=3) return false;
    const bool video=type==2, nalu=(quint8(wire[0])&0x10)!=0;
    const int header=(video?21:20)+(nalu?3:0);
    if(wire.size()<=header || (video && wire.size()<25)) return false;
    const auto position=expand(qFromBigEndian<quint32>(wire.data()+14));
    if(!position || *position>std::numeric_limits<quint64>::max()-65536 || seen_.contains(*position)) return false;
    auto authenticated=wire.toByteArray(); authenticated.replace(10,4,QByteArray(4,'\0'));
    if(!crypto_->verify(authenticated,*position,wire.sliced(10,4))) return false;
    const auto payload=crypto_->transform(wire.sliced(header),*position+16);
    if(!payload) return false;
    const auto frame=qFromBigEndian<quint16>(wire.data()+3);
    const auto packed=qFromBigEndian<quint32>(wire.data()+5);
    const int codec=quint8(wire[9]);
    if(video) {
        const int unit=(packed>>21)&0x7ff, total=((packed>>10)&0x7ff)+1, fec=packed&0x3ff;
        const int sources=total-fec, profile=quint8(wire[20])>>5;
        if(sources<1 || total>512 || unit>=total || profile>=description_.video.size() || payload->size()<2) return false;
        // Source units carry an FEC padding count, then exactly the H.264 fragment.
        if(qFromBigEndian<quint16>(payload->constData())+payload->size()>2048 && unit<sources) return false;
        if(haveVideo_ && !newer(frame,videoIndex_)) return false;
        if(unit<sources) {
            auto it=std::find_if(frames_.begin(),frames_.end(),[&](const Frame& f){return f.index==frame;});
            if(it==frames_.end()) {
                // Reject packets that arrive behind our bounded pending window.
                if(!frames_.empty() && !newer(frame,frames_.front().index)) return false;
                auto at=std::find_if(frames_.begin(),frames_.end(),[&](const Frame& f){return newer(f.index,frame);});
                it=frames_.insert(at,Frame{frame,sources,profile,now,{},{}});
            }
            if(it->sources!=sources || it->profile!=profile || it->units.contains(unit) || it->bytes+payload->size()>1024*1024) return false;
            auto fragment=payload->sliced(2); it->bytes+=fragment.size(); it->units.insert(unit,std::move(fragment));
            flush(now);
        }
    } else {
        const int flagOffset=19+(nalu?3:0);
        if(quint8(wire[flagOffset])==2) return false; // Separate haptics stream.
        const int total=((packed>>16)&255)+1, descriptor=packed&65535;
        const int sources=descriptor&15, fec=(descriptor>>4)&15, unitSize=(descriptor>>8)&255;
        if(codec!=5 || sources<1 || unitSize<1 || sources+fec!=total || payload->size()!=total*unitSize) return false;
        auto deliver=[&](quint16 index,int unit) {
            if(haveAudio_ && !newer(index,audioIndex_)) return;
            audioIndex_=index;haveAudio_=true;
            if(hooks_.audio) hooks_.audio(payload->sliced(unit*unitSize,unitSize));
        };
        if(haveAudio_) for(int i=0;i<fec;++i) deliver(quint16(frame-fec+i),sources+i);
        for(int i=0;i<sources;++i) deliver(quint16(frame+i),i);
    }
    position_=std::max(position_,*position);seen_.insert(*position);seenOrder_.push_back(*position);
    while(seenOrder_.size()>4096){seen_.remove(seenOrder_.front());seenOrder_.pop_front();}
    ++accepted_;return true;
}
}
