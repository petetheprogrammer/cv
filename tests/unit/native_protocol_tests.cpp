#include "titan/native_protocol.h"
#include "app/controller_labels.h"
#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <cstdlib>
#include <iostream>
using apollo::titan::NativeInputDecoder;
namespace {
int checks{};
void check(bool okay,const char* message) {++checks;if(!okay){std::cerr<<message<<'\n';std::exit(1);}}
using Packet=std::array<std::uint8_t,64>;
std::array<Packet,3> packets(const QByteArray& payload) {
    check(payload.size()==172,"captured input payload length");
    std::array<Packet,3> result{};
    for(unsigned fragment=0;fragment<3;++fragment) {
        auto& p=result[fragment];p[0]=0x13;p[2]=172;p[3]=fragment;
        for(unsigned i=0;i<60&&fragment*60+i<172;++i)p[4+i]=static_cast<std::uint8_t>(payload[fragment*60+i]);
    }
    return result;
}
auto feed(NativeInputDecoder& decoder,const std::array<Packet,3>& p,std::uint64_t start=100'000'000) {
    check(!decoder.accept(p[0],start),"first fragment alone never produces state");
    check(!decoder.accept(p[1],start+100'000),"second fragment alone never produces state");
    return decoder.accept(p[2],start+200'000);
}
}
int main(int argc,char** argv) {
    QCoreApplication app(argc,argv);if(argc!=2)return 2;
    QFile file(QString::fromLocal8Bit(argv[1]));check(file.open(QIODevice::ReadOnly),"open hardware-derived fixtures");
    const auto cases=QJsonDocument::fromJson(file.readAll()).object().value("cases").toArray();
    check(cases.size()==4,"four captured control states");
    std::array<Packet,3> released{};
    for(const auto& item:cases) {
        const auto c=item.toObject();const auto p=packets(QByteArray::fromHex(c.value("inputPayloadHex").toString().toLatin1()));
        NativeInputDecoder decoder;const auto state=feed(decoder,p);
        check(state.has_value(),"complete real input decoded");
        check(apollo::core::validState(*state),"decoded input normalized");
        check(state->pressed(apollo::core::Button::South)==c.value("crossPressed").toBool(),"physical Cross label matches");
        check(state->sticks[2]>=c.value("rightXMinimum").toDouble()&&state->sticks[2]<=c.value("rightXMaximum").toDouble(),"physical right-stick direction matches");
        if(c.value("name")=="released")released=p;
    }
    NativeInputDecoder decoder;
    // Synthetic vendor-documented GPC slots, not captured Xbox hardware data.
    // Keep the wire positions stable, especially BUTTON_2 (View) versus
    // BUTTON_18 (PlayStation Create/Share).
    using apollo::core::Button;
    for(const auto [gpc,button]:std::array<std::pair<unsigned,Button>,14>{{
        {16,Button::South},{15,Button::East},{17,Button::West},{14,Button::North},
        {7,Button::LeftBumper},{4,Button::RightBumper},{3,Button::Start},
        {9,Button::LeftStick},{6,Button::RightStick},{10,Button::Up},{11,Button::Down},
        {12,Button::Left},{13,Button::Right},{1,Button::Home}}}) {
        QByteArray payload(172,'\0');payload[(gpc-1)*4+1]=100;
        const auto state=feed(decoder,packets(payload));
        check(state && state->buttons==(1u<<static_cast<unsigned>(button)),"Xbox shared GPC button has exactly the expected normalized bit");
    }
    QByteArray viewPayload(172,'\0');viewPayload[5]=100; // BUTTON_2 = View.
    const auto view=feed(decoder,packets(viewPayload));
    check(view && view->pressed(Button::Touch) && !view->pressed(Button::Back),"Xbox View uses the touch-click slot, not the PS Share slot");
    const auto labels=apollo::app::titanControlLabels();
    check(labels[15]=="Touchpad / View" && labels[6].contains("PlayStation"),"Xbox View and PlayStation-only Share labels match the actual wire slots");
    QByteArray triggerPayload(172,'\0');triggerPayload[7*4+1]=100;triggerPayload[4*4+1]=100;
    const auto triggers=feed(decoder,packets(triggerPayload));
    check(triggers && triggers->buttons==0 && triggers->triggers[0]==1 && triggers->triggers[1]==1,"Xbox LT/RT use shared trigger slots without generating face buttons");
    check(!decoder.accept(released[1],1'000'000),"orphan middle fragment rejected");
    check(!decoder.accept(released[2],1'100'000),"orphan last fragment rejected");
    decoder.accept(released[0],2'000'000);
    check(!decoder.accept(released[2],2'100'000),"missing middle fragment rejected");
    check(feed(decoder,released).has_value(),"recovers after dropped fragment");
    decoder.accept(released[0],200'000'000);decoder.accept(released[1],200'100'000);
    check(!decoder.accept(released[2],211'000'000),"fragments from different update periods rejected");
    decoder.accept(released[0],300'000'000);
    check(!decoder.accept(released[1],299'000'000),"backwards receive time rejected");
    auto malformed=released;malformed[0][2]=171;
    check(!feed(decoder,malformed),"wrong declared input size rejected");
    malformed=released;for(auto& p:malformed)p[0]=0x14;
    check(!feed(decoder,malformed),"output reports never mistaken for input");
    NativeInputDecoder outputDecoder(apollo::titan::MonitorStream::Output);
    check(!feed(outputDecoder,released),"input reports never mistaken for output");
    check(feed(outputDecoder,malformed).has_value(),"explicit output stream supports the monitor layout (synthetic output fixture)");
    decoder.accept(released[0],600'000'000);outputDecoder.accept(malformed[0],600'010'000);
    decoder.accept(malformed[1],600'020'000);outputDecoder.accept(released[1],600'030'000);
    decoder.accept(released[1],600'040'000);outputDecoder.accept(malformed[1],600'050'000);
    check(decoder.accept(released[2],600'060'000).has_value()&&outputDecoder.accept(malformed[2],600'070'000).has_value(),"interleaved input and output remain separate");
    malformed=released;malformed[1][4]=0x7f;malformed[1][5]=0xff; // Cross field far outside range.
    check(!feed(decoder,malformed),"incompatible or corrupt control values rejected");
    malformed=released;malformed[0][4]=0xff;malformed[0][5]=0x9c; // negative button
    check(!feed(decoder,malformed),"negative button values rejected");
    decoder.accept(released[0],400'000'000);
    check(!decoder.accept(std::span(released[1]).first(63),400'100'000),"short report rejected");
    check(!decoder.accept(released[2],400'200'000),"short report clears assembly");
    const auto first=feed(decoder,released,500'000'000);const auto second=feed(decoder,released,510'000'000);
    check(first&&second&&second->sequence==first->sequence+1,"sequence advances only for complete validated input");
    std::cout<<checks<<" native protocol checks passed\n";
}
