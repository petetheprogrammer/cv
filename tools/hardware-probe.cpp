#include "devices/device_discovery.h"

#include <iomanip>
#include <iostream>
#include <string_view>

namespace {
void jsonString(std::string_view value) {
    std::cout << '"';
    for (const unsigned char ch : value) {
        if (ch == '"' || ch == '\\') std::cout << '\\' << ch;
        else if (ch < 0x20) std::cout << "\\u" << std::hex << std::setw(4) << std::setfill('0') << static_cast<unsigned>(ch) << std::dec;
        else std::cout << ch;
    }
    std::cout << '"';
}
}

int main() {
    const auto devices = apollo::devices::discoverDevices();
    std::cout << "{\"schemaVersion\":1,\"mode\":\"descriptor metadata only\",\"devices\":[";
    bool first = true;
    for (const auto& device : devices) {
        if (!first) std::cout << ',';
        first = false;
        std::cout << "{\"name\":"; jsonString(device.name);
        std::cout << ",\"manufacturer\":"; jsonString(device.manufacturer);
        std::cout << ",\"hardwareId\":"; jsonString(device.hardwareId);
        std::cout << ",\"className\":"; jsonString(device.className);
        std::cout << ",\"driver\":"; jsonString(device.driver);
        std::cout << ",\"status\":"; jsonString(device.status);
        std::cout << ",\"transport\":"; jsonString(device.transport);
        std::cout << ",\"vendorId\":" << device.vendorId
                  << ",\"productId\":" << device.productId
                  << ",\"usagePage\":" << device.usagePage
                  << ",\"usage\":" << device.usage
                  << ",\"inputReportBytes\":" << device.inputReportBytes
                  << ",\"outputReportBytes\":" << device.outputReportBytes
                  << ",\"featureReportBytes\":" << device.featureReportBytes
                  << ",\"hidCapabilitiesAvailable\":" << (device.hidCapabilitiesAvailable ? "true" : "false")
                  << '}';
    }
    std::cout << "]}\n";
    return 0;
}
