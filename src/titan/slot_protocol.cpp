#include "slot_protocol.h"
#include <QString>
#include <algorithm>

namespace apollo::titan {
bool matchesInstalledScript(const ActiveScriptMetadata& active, const SlotMetadata& installed) noexcept {
    return installed.hasScript && active.slot==installed.number && active.title==installed.title &&
        active.majorVersion==installed.majorVersion && active.minorVersion==installed.minorVersion &&
        active.author==installed.author;
}
std::optional<GcvHidReport> buildSlotActivationRequest(int slot) {
    if(slot<1 || slot>9) return {};
    GcvHidReport report{};
    report[1]=0xa0; report[3]=2; report[5]=3; report[6]=static_cast<std::uint8_t>(slot);
    return report;
}
GcvHidReport buildSlotDirectoryRequest() noexcept {
    GcvHidReport request{};
    request[1] = 0x03;
    return request;
}

std::optional<SlotDirectory> parseSlotDirectory(std::span<const std::uint8_t> payload) {
    if (payload.size() < 27 || payload.size() > SlotDirectoryDecoder::maximumPayloadBytes) return {};
    SlotDirectory directory{};
    std::size_t position{};
    const auto text = [&](std::string& value) {
        const auto start = position;
        while (position < payload.size() && payload[position]) {
            if (payload[position] < 32 || payload[position] == 127 || position - start >= 255) return false;
            ++position;
        }
        if (position == start || position == payload.size()) return false;
        value.assign(reinterpret_cast<const char*>(payload.data() + start), position - start);
        // Preserve valid UTF-8 titles; reject malformed text rather than quietly
        // replacing bytes in a device-reported script identity.
        const auto bytes = QByteArray::fromStdString(value);
        if (QString::fromUtf8(bytes).toUtf8() != bytes) return false;
        ++position;
        return true;
    };
    for (std::size_t index = 0; index < directory.size(); ++index) {
        if (position + 3 > payload.size()) return {};
        auto& slot = directory[index];
        slot.number = payload[position++];
        const auto present = payload[position++], format = payload[position++];
        if (slot.number != index + 1 || present > 1 || format != 0) return {};
        slot.hasScript = present == 1;
        if (!slot.hasScript) continue;
        if (position + 4 > payload.size()) return {};
        position += 4; // Captured four-byte date/identity field remains opaque.
        if (!text(slot.title) || position + 2 > payload.size()) return {};
        slot.majorVersion = payload[position++]; slot.minorVersion = payload[position++];
        if (!text(slot.author)) return {};
    }
    if (position != payload.size()) return {};
    return directory;
}

void SlotDirectoryDecoder::reset() noexcept { length_ = nextFragment_ = startedNs_ = 0; }
std::optional<SlotDirectory> SlotDirectoryDecoder::accept(std::span<const std::uint8_t> report, std::uint64_t nowNs) {
    if (report.size() != 64) { reset(); return {}; }
    if (report[0] != 0x03) return {}; // Controller and feedback packets may interleave.
    const auto length = (std::size_t{report[1]} << 8) | report[2];
    const std::size_t fragment = report[3];
    if (length < 27 || length > maximumPayloadBytes || fragment * 60 >= length) { reset(); return {}; }
    if (fragment == 0) { reset(); startedNs_ = nowNs; length_ = length; }
    if (length != length_ || fragment != nextFragment_ || nowNs < startedNs_ || nowNs - startedNs_ >= maximumAssemblyNs) {
        reset(); return {};
    }
    const auto offset = fragment * 60;
    std::copy_n(report.begin() + 4, std::min<std::size_t>(60, length - offset), payload_.begin() + offset);
    ++nextFragment_;
    if (nextFragment_ * 60 < length) return {};
    const auto result = parseSlotDirectory(std::span(payload_).first(length));
    reset();
    return result;
}
}
