#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace apollo::devices {

// Deliberately excludes device paths and serial/instance identifiers.
struct DeviceInfo {
    std::string name;
    std::string manufacturer;
    std::string hardwareId;
    std::string driver;
    std::string status;
    std::string transport;
    std::string className;
    std::uint16_t vendorId{};
    std::uint16_t productId{};
    std::uint16_t usagePage{};
    std::uint16_t usage{};
    std::uint16_t inputReportBytes{};
    std::uint16_t outputReportBytes{};
    std::uint16_t featureReportBytes{};
    bool hidCapabilitiesAvailable{};
};

// May block during Windows enumeration; call outside the processing loop.
// Opens HID handles with zero desired access for descriptor metadata only.
// Does not read input reports, send feature/output reports, or open capture.
[[nodiscard]] std::vector<DeviceInfo> discoverDevices();

} // namespace apollo::devices
