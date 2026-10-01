#pragma once
#include "gcv_protocol.h"

namespace apollo::titan {
// Observed runtime selection: A0, two-byte payload 03 <slot>. No flash write.
std::optional<GcvHidReport> buildSlotActivationRequest(int slot);
struct SlotMetadata {
    std::uint8_t number{};
    bool hasScript{};
    std::string title, author;
    std::uint8_t majorVersion{}, minorVersion{};
    bool operator==(const SlotMetadata&) const = default;
};
using SlotDirectory = std::array<SlotMetadata, 9>;
// Flash contents and running code can differ after replacing the active slot.
bool matchesInstalledScript(const ActiveScriptMetadata& active, const SlotMetadata& installed) noexcept;

// Captured read-only directory query; no slot selection or programming data.
GcvHidReport buildSlotDirectoryRequest() noexcept;

// Recognizes only the observed 00/00 absent and 01/00 script record forms.
// Absence does not establish whether removable storage is available.
std::optional<SlotDirectory> parseSlotDirectory(std::span<const std::uint8_t> payload);

class SlotDirectoryDecoder {
public:
    static constexpr std::size_t maximumPayloadBytes = 4096;
    static constexpr std::uint64_t maximumAssemblyNs = 100'000'000;
    std::optional<SlotDirectory> accept(std::span<const std::uint8_t> report, std::uint64_t nowNs);
    void reset() noexcept;
private:
    std::array<std::uint8_t, maximumPayloadBytes> payload_{};
    std::size_t length_{}, nextFragment_{};
    std::uint64_t startedNs_{};
};
}
