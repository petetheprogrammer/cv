#include "feedback.h"
#include <QtEndian>
#include <cmath>

namespace apollo::remote {
QByteArray feedbackButton(core::Button button,bool pressed) {
    // Protocol button identifiers, indexed by Apollo's stable button enum.
    constexpr quint8 identifiers[]={0x88,0x89,0x8a,0x8b,0x84,0x85,0x8d,0x8c,0x8f,0x90,0x80,0x81,0x82,0x83,0x8e,0x91};
    const auto index=static_cast<unsigned>(button);if(index>=16) return {};
    auto id=identifiers[index];QByteArray event(1,static_cast<char>(0x80));
    if(index<6 || (index>=10 && index<=13)) {event.append(static_cast<char>(id));event.append(pressed?char(0xff):char(0));}
    else event.append(static_cast<char>(id+(pressed?0x20:0)));
    return event;
}
std::optional<QByteArray> feedbackState(const core::ControllerState& state) {
    if(!core::validState(state)) return {};
    // Neutral motion/orientation representation from the public protocol.
    QByteArray payload=QByteArray::fromHex("a0ff7fff7fff7fff7f9999ff7ffef7ef1f0000000000000000000001");
    if(payload.size()!=28) return {};
    for(int i=0;i<4;++i) {
        const auto v=state.sticks[i];
        const auto axis=static_cast<qint16>(std::lround(v*(v<0?32768.0f:32767.0f)));
        qToBigEndian(static_cast<quint16>(axis),payload.data()+17+2*i);
    }
    return payload;
}
QList<FeedbackPayload> FeedbackEncoder::update(const core::ControllerState& state,qint64 now,bool force) {
    QList<FeedbackPayload> packets;
    if(now<0 || now<lastNow_ || !core::validState(state)) return packets;lastNow_=now;
    const auto analog=feedbackState(state);if(!analog) return packets;
    if(force || !initialized_ || now-stateAt_>=200 || (*analog!=previousState_ && now-stateAt_>=8)) {
        packets.push_back({6,stateSequence_++,*analog});previousState_=*analog;stateAt_=now;
    }
    bool changed=false;
    for(unsigned index=0;index<18;++index) {
        const quint8 value=index<16?(state.pressed(static_cast<core::Button>(index))?255:0):
            static_cast<quint8>(std::lround(state.triggers[index-16]*255));
        if(initialized_ && values_[index]==value) continue;
        values_[index]=value;QByteArray event;
        if(index<16) event=feedbackButton(static_cast<core::Button>(index),value!=0);
        else {event.append(char(0x80));event.append(static_cast<char>(0x86+index-16));event.append(static_cast<char>(value));}
        history_.prepend(event);while(history_.size()>32) history_.removeLast();changed=true;
    }
    initialized_=true;
    if(changed) repeats_=3;
    if(changed || (repeats_>0 && now-historyAt_>=50)) {
        QByteArray payload;for(const auto& event:history_) payload+=event;
        packets.push_back({1,historySequence_++,payload});historyAt_=now;if(!changed) --repeats_;
    }
    return packets;
}
}
