#pragma once

namespace apollo::app {
// One shared destination for bundled-script startup and its installer.
// Explicit Resources and drag/drop programming still use their chosen slot.
inline constexpr int titanStartupSlot = 1;
}
