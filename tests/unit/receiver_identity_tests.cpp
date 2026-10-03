#include "titan/receiver_identity.h"
#include <cstdlib>
#include <iostream>
using namespace apollo::titan;
void check(bool ok,const char* reason){if(!ok){std::cerr<<reason<<'\n';std::exit(1);}}
int main(){
    const ReceiverProfile profiles[]{ReceiverProfile::GreenMeter,ReceiverProfile::Fishing,ReceiverProfile::Aim,ReceiverProfile::Swing};
    const char* titles[]{"Apollo Green Meter","Apollo Fishing","Apollo Aim Engine","Apollo Auto Swing"};
    for(int p=0;p<4;++p){
        check(!apolloReceiver({},profiles[p]),"no active runtime never enables output");
        for(int slot=1;slot<=9;++slot){
            ActiveScriptMetadata metadata{static_cast<std::uint8_t>(slot),titles[p],1,static_cast<std::uint8_t>(p>=2?4:0),"Apollo"};
            auto match=apolloReceiver(metadata,profiles[p]);
            check(match && *match==metadata,"selected installed slot retained for atomic write gate");
            check(!apolloReceiver(metadata,profiles[(p+1)%4]),"different receiver profile rejected");
            auto invalid=metadata;invalid.author="Other";
            check(!apolloReceiver(invalid,profiles[p]),"author mismatch rejected");
            invalid=metadata;++invalid.minorVersion;
            check(!apolloReceiver(invalid,profiles[p]),"unverified receiver version rejected");
            if(profiles[p]==ReceiverProfile::Swing){
                invalid=metadata;invalid.minorVersion=2;
                check(!apolloReceiver(invalid,profiles[p]),"older all-face-button stop receiver requires update");
                invalid.minorVersion=3;
                check(!apolloReceiver(invalid,profiles[p]),"receiver without Snap at swing support requires update");
            }
            invalid=metadata;invalid.slot=0;
            check(!apolloReceiver(invalid,profiles[p]),"slot zero rejected");
            invalid.slot=10;check(!apolloReceiver(invalid,profiles[p]),"out of range slot rejected");
        }
    }
    std::cout<<"Receiver identity checks passed for all nine destination slots\n";
}
