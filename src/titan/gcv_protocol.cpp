#include "gcv_protocol.h"
#include <algorithm>
#include <string_view>

namespace apollo::titan {
namespace {
constexpr std::string_view ProbeFormat = "APCV seq=%u len=%u sum=%u tail=%u ok=%u";
constexpr std::size_t ProbeArgumentBytes = 1 + 5 * 4;
static_assert(ProbeArgumentBytes + ProbeFormat.size() + 1 == 61);

std::uint32_t bigEndian32(const std::uint8_t* value) noexcept {
    return (std::uint32_t{value[0]} << 24) | (std::uint32_t{value[1]} << 16)
         | (std::uint32_t{value[2]} << 8) | value[3];
}
}

std::optional<std::vector<GcvHidReport>> buildGcvReports(std::span<const std::uint8_t> payload) {
    if (payload.empty() || payload.size() > 255) return {};
    const auto count = (payload.size() + 59) / 60;
    std::vector<GcvHidReport> reports(count); // Value initialization zeros padding.
    for (std::size_t fragment = 0; fragment < count; ++fragment) {
        auto& report = reports[fragment];
        report[1] = 0x60;
        report[2] = static_cast<std::uint8_t>(payload.size() >> 8);
        report[3] = static_cast<std::uint8_t>(payload.size());
        report[4] = static_cast<std::uint8_t>(fragment);
        const auto offset = fragment * 60;
        std::copy_n(payload.begin() + offset, std::min<std::size_t>(60, payload.size() - offset),
                    report.begin() + 5);
    }
    return reports;
}

std::optional<ActiveScriptMetadata> parseActiveScriptMetadata(std::span<const std::uint8_t> report) {
    // The observed payload is slot, 01 00, four opaque bytes, title NUL,
    // major/minor, author NUL. No meaning is assigned to the opaque bytes.
    if (report.size() != 64 || report[0] != 0x11 || report[1] != 0 ||
        report[2] < 13 || report[2] > 60 || report[3] != 0) return {};
    const auto payload = report.subspan(4, report[2]);
    if (payload[0] < 1 || payload[0] > 9 || payload[1] != 1 || payload[2] != 0) return {};
    std::size_t offset = 7;
    const auto string = [&](std::string& result) {
        const auto first = offset;
        while (offset < payload.size() && payload[offset] != 0) {
            if (payload[offset] < 32 || payload[offset] > 126) return false;
            result.push_back(static_cast<char>(payload[offset++]));
        }
        if (offset == first || offset >= payload.size()) return false;
        ++offset;
        return true;
    };
    ActiveScriptMetadata result;
    result.slot = payload[0];
    if (!string(result.title) || offset + 2 >= payload.size()) return {};
    result.majorVersion = payload[offset++]; result.minorVersion = payload[offset++];
    if (!string(result.author) || offset != payload.size()) return {};
    return result;
}

void GcvProbeAckDecoder::reset() noexcept {
    nextFragment_ = 0;
    startedNs_ = 0;
    payload_.fill(0);
}

std::optional<GcvProbeAck> GcvProbeAckDecoder::accept(std::span<const std::uint8_t> report,
                                                  std::uint64_t nowNs) {
    if (report.size() != 64) { reset(); return {}; }
    if (report[0] != 0x16) return {};
    if (report[1] != 0 || report[2] != payload_.size() || report[3] > 1) {
        reset(); return {};
    }
    const unsigned fragment = report[3];
    if (fragment == 0) { reset(); startedNs_ = nowNs; }
    if (fragment != nextFragment_ || nowNs < startedNs_ || nowNs - startedNs_ > 5'000'000) {
        reset(); return {};
    }
    const auto offset = fragment * 60;
    std::copy_n(report.begin() + 4, std::min<std::size_t>(60, payload_.size() - offset),
                payload_.begin() + offset);
    if (++nextFragment_ != 2) return {};

    const auto data = payload_;
    reset();
    if (data[0] != 5 || data.back() != 0
            || !std::equal(ProbeFormat.begin(), ProbeFormat.end(), data.begin() + ProbeArgumentBytes))
        return {};
    // GPC printf places the five BE uint32 arguments in reverse source order.
    const auto okay = bigEndian32(data.data() + 1);
    GcvProbeAck result;
    result.tail = bigEndian32(data.data() + 5);
    result.checksum = bigEndian32(data.data() + 9);
    result.length = bigEndian32(data.data() + 13);
    result.sequence = bigEndian32(data.data() + 17);
    if (okay > 1 || result.tail > 255 || result.length < 16 || result.length > 255
            || result.sequence > 65535 || result.checksum > (result.length - 12) * 255)
        return {};
    result.okay = okay != 0;
    return result;
}
} // namespace apollo::titan
