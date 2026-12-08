#pragma once
#include "gcv_protocol.h"

namespace apollo::titan {
enum class ReceiverProfile { GreenMeter, Fishing, Aim, Swing, AssistedPitch };

inline bool isApolloUniversal(const ActiveScriptMetadata& active) {
    return active.slot>=1 && active.slot<=9 && active.author=="Apollo" &&
        active.title=="Apollo Universal" && active.majorVersion==1 && active.minorVersion==0;
}

// Resource installation chooses a slot. The output gate follows that exact
// active slot while retaining the verified profile, version and author checks.
inline std::optional<ActiveScriptMetadata> apolloReceiver(
    const std::optional<ActiveScriptMetadata>& active, ReceiverProfile profile) {
    if(!active || active->slot<1 || active->slot>9 || active->author!="Apollo")return {};
    if(isApolloUniversal(*active))return active;
    const char* title="";int minor=0;
    switch(profile) {
    case ReceiverProfile::GreenMeter:title="Apollo Green Meter";break;
    case ReceiverProfile::Fishing:title="Apollo Fishing";break;
    case ReceiverProfile::Aim:title="Apollo Aim Engine";minor=4;break;
    case ReceiverProfile::Swing:title="Apollo Auto Swing";minor=4;break;
    case ReceiverProfile::AssistedPitch:return {}; // The customer pitching mode requires the universal receiver.
    }
    if(active->title!=title || active->majorVersion!=1 || active->minorVersion!=minor)return {};
    return active;
}
}
