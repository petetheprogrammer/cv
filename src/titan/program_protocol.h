#pragma once
#include "slot_protocol.h"
#include <vector>

namespace apollo::titan {
struct ProgramImage {
    SlotMetadata metadata;
    std::vector<std::uint8_t> metadataBytes;
};
// Only the original-source GPC2 container observed on firmware 1.12.3.1.
// This checks the envelope, not every VM instruction or arbitrary bytecode.
std::optional<ProgramImage> inspectProgramImage(std::span<const std::uint8_t> bytes);
// Internal slots only. SD programming and translators are not established.
std::optional<std::vector<GcvHidReport>> buildProgramReports(int slot, std::span<const std::uint8_t> bytes);
}
