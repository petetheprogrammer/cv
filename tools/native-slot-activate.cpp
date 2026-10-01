// Explicit installed-slot activation utility; never called by unattended tests.
#include "titan/native_bridge.h"
#include <QCoreApplication>
#include <QThread>
#include <cstdio>

int main(int argc,char** argv) {
    QCoreApplication app(argc,argv);
    bool valid{};
    const int slot=argc==2?QString::fromLocal8Bit(argv[1]).toInt(&valid):0;
    if(!valid||slot<1||slot>9) {std::fprintf(stderr,"Usage: native_slot_activate <1..9> (close Apollo first)\n");return 2;}
    apollo::titan::NativeBridge bridge;
    bridge.connect();
    const auto started=bridge.monotonicNs();
    bool requested{},activated{};
    std::optional<apollo::titan::SlotMetadata> expected;
    while(bridge.monotonicNs()-started<5'000'000'000ULL) {
        QThread::msleep(2);
        const auto status=bridge.status();
        if(status.state==apollo::titan::State::Fault) {std::fprintf(stderr,"%s\n",status.detail.toLocal8Bit().constData());break;}
        if(!requested&&status.hasControllerData) requested=bridge.requestSlots();
        const auto directory=bridge.slotStatus();
        if(!activated&&directory.directory&&!directory.pending) {
            expected=(*directory.directory)[slot-1];
            if(!expected->hasScript||!bridge.activateSlot(slot)) break;
            activated=true;
            continue;
        }
        if(activated&&!directory.activationPending) {
            const auto active=bridge.activeScript();
            if(active&&active->slot==slot&&active->title==expected->title&&
               active->majorVersion==expected->majorVersion&&active->minorVersion==expected->minorVersion&&active->author==expected->author) {
                std::printf("Active slot %d: %s v%u.%02u\n",slot,active->title.c_str(),unsigned(active->majorVersion),unsigned(active->minorVersion));
                bridge.disconnect();return 0;
            }
        }
    }
    std::fprintf(stderr,"Could not confirm installed script running in slot %d. No retry or flash write issued.\n",slot);
    bridge.disconnect();return 1;
}
