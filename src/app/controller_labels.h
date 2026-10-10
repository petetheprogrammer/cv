#pragma once
#include <QStringList>

namespace apollo::app {
// Labels follow Apollo's existing Titan/GPC wire slots, not Windows XInput order.
// In particular, Xbox View shares BUTTON_2 with Touchpad, NOT PS Create/Share.
// Do not renumber these entries: saved aim bindings and receiver packets use them.
inline QStringList titanControlLabels() {
    return {"Cross / A", "Circle / B", "Square / X", "Triangle / Y", "L1 / LB", "R1 / RB",
        "Create / Share (PlayStation)", "Options / Menu", "L3 / LS", "R3 / RS",
        "D-pad up", "D-pad down", "D-pad left", "D-pad right", "PS / Xbox", "Touchpad / View",
        "L2 / LT", "R2 / RT"};
}
}
