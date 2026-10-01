#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace apollo::titan {
// Windows HID includes a zero report-ID byte before the 64-byte USB report.
using GcvHidReport = std::array<std::uint8_t, 65>;

// Observed PROG GCV carrier, kind 0x60. Empty and oversized payloads fail.
// Every unused byte is zero, including the last fragment's trailing padding.
// Sending, freshness, authorization and device ownership belong to the caller.
std::optional<std::vector<GcvHidReport>> buildGcvReports(std::span<const std::uint8_t> payload);

struct ActiveScriptMetadata {
    std::uint8_t slot{};
    std::string title;
    std::uint8_t majorVersion{}, minorVersion{};
    std::string author;
    bool operator==(const ActiveScriptMetadata&) const = default;
};

// Observed single-fragment kind 0x11 runtime metadata. This identifies the
// loaded script, which can differ from a newly programmed slot's stored title.
// Only the captured format is accepted; unknown prefix fields stay opaque.
std::optional<ActiveScriptMetadata> parseActiveScriptMetadata(std::span<const std::uint8_t> report);

struct GcvProbeAck {
    std::uint32_t sequence{};
    std::uint32_t length{};
    std::uint32_t checksum{};
    std::uint32_t tail{};
    bool okay{};
};

// Only recognizes the exact APCV diagnostic printf from apollo_gcv_probe.gpc.
// Consumes 64-byte USB reports, after the Windows zero report ID is removed.
// This is not a generic printf evaluator or an APMG controller acknowledgement.
class GcvProbeAckDecoder {
public:
    std::optional<GcvProbeAck> accept(std::span<const std::uint8_t> report, std::uint64_t nowNs);
    void reset() noexcept;

private:
    std::array<std::uint8_t, 61> payload_{};
    unsigned nextFragment_{};
    std::uint64_t startedNs_{};
};
} // namespace apollo::titan
