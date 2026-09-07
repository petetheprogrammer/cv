#include "device_discovery.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cwchar>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <setupapi.h>
extern "C" {
#include <hidsdi.h>
#include <hidpi.h>
}
#include <initguid.h>
#include <devpkey.h>

namespace {

struct DeviceSet {
    HDEVINFO value{INVALID_HANDLE_VALUE};
    ~DeviceSet() { if (value != INVALID_HANDLE_VALUE) SetupDiDestroyDeviceInfoList(value); }
};

struct DeviceHandle {
    HANDLE value{INVALID_HANDLE_VALUE};
    ~DeviceHandle() { if (value != INVALID_HANDLE_VALUE) CloseHandle(value); }
};

std::string utf8(const wchar_t* value) {
    if (!value || !*value) return {};
    const auto count = WideCharToMultiByte(CP_UTF8, 0, value, -1, nullptr, 0, nullptr, nullptr);
    if (count <= 0) return {};
    std::string result(static_cast<std::size_t>(count), '\0');
    WideCharToMultiByte(CP_UTF8, 0, value, -1, result.data(), count, nullptr, nullptr);
    result.pop_back();
    return result;
}

std::string registryString(HDEVINFO set, SP_DEVINFO_DATA& device, DWORD property) {
    std::array<wchar_t, 2048> value{};
    DWORD kind{};
    if (!SetupDiGetDeviceRegistryPropertyW(set, &device, property, &kind,
            reinterpret_cast<PBYTE>(value.data()), static_cast<DWORD>(sizeof(value)), nullptr)) return {};
    if (kind != REG_SZ && kind != REG_MULTI_SZ) return {};
    value.back() = L'\0';
    return utf8(value.data());
}

std::string deviceString(HDEVINFO set, SP_DEVINFO_DATA& device, const DEVPROPKEY& property) {
    std::array<wchar_t, 2048> value{};
    DEVPROPTYPE kind{};
    if (!SetupDiGetDevicePropertyW(set, &device, &property, &kind,
            reinterpret_cast<PBYTE>(value.data()), static_cast<DWORD>(sizeof(value)), nullptr, 0)) return {};
    if (kind != DEVPROP_TYPE_STRING) return {};
    value.back() = L'\0';
    return utf8(value.data());
}

std::uint16_t hexField(const std::string& value, const char* key) {
    const auto start = value.find(key);
    if (start == std::string::npos) return 0;
    const auto offset = start + std::char_traits<char>::length(key);
    if (value.size() < offset + 4) return 0;
    unsigned result{};
    for (auto i = offset; i < offset + 4; ++i) {
        const char ch = value[i];
        const int digit = ch >= '0' && ch <= '9' ? ch - '0' :
                          ch >= 'A' && ch <= 'F' ? ch - 'A' + 10 :
                          ch >= 'a' && ch <= 'f' ? ch - 'a' + 10 : -1;
        if (digit < 0) return 0;
        result = result * 16 + static_cast<unsigned>(digit);
    }
    return static_cast<std::uint16_t>(result);
}

apollo::devices::DeviceInfo metadata(HDEVINFO set, SP_DEVINFO_DATA& device) {
    apollo::devices::DeviceInfo result;
    result.name = deviceString(set, device, DEVPKEY_Device_BusReportedDeviceDesc);
    if (result.name.empty()) result.name = registryString(set, device, SPDRP_FRIENDLYNAME);
    if (result.name.empty()) result.name = registryString(set, device, SPDRP_DEVICEDESC);
    result.manufacturer = registryString(set, device, SPDRP_MFG);
    result.hardwareId = registryString(set, device, SPDRP_HARDWAREID);
    result.className = registryString(set, device, SPDRP_CLASS);
    result.driver = registryString(set, device, SPDRP_SERVICE);
    const auto provider = deviceString(set, device, DEVPKEY_Device_DriverProvider);
    const auto version = deviceString(set, device, DEVPKEY_Device_DriverVersion);
    if (!provider.empty()) result.driver += (result.driver.empty() ? "" : " / ") + provider;
    if (!version.empty()) result.driver += (result.driver.empty() ? "" : " / ") + version;
    result.vendorId = hexField(result.hardwareId, "VID_");
    result.productId = hexField(result.hardwareId, "PID_");
    result.status = "Present; discovery only";
    result.transport = result.hardwareId.starts_with("HID") ? "HID" :
                       result.hardwareId.starts_with("USB") ? "USB" : "Windows PnP";
    return result;
}

} // namespace
#endif

namespace apollo::devices {

std::vector<DeviceInfo> discoverDevices() {
    std::vector<DeviceInfo> result;
#ifdef _WIN32
    // HID collections expose descriptor metadata beyond the generic PnP label.
    GUID hidGuid{};
    HidD_GetHidGuid(&hidGuid);
    DeviceSet hidSet{SetupDiGetClassDevsW(&hidGuid, nullptr, nullptr,
                                        DIGCF_PRESENT | DIGCF_DEVICEINTERFACE)};
    if (hidSet.value != INVALID_HANDLE_VALUE) {
        for (DWORD index = 0;; ++index) {
            SP_DEVICE_INTERFACE_DATA interfaceData{};
            interfaceData.cbSize = sizeof(interfaceData);
            if (!SetupDiEnumDeviceInterfaces(hidSet.value, nullptr, &hidGuid, index, &interfaceData)) break;
            DWORD required{};
            SetupDiGetDeviceInterfaceDetailW(hidSet.value, &interfaceData, nullptr, 0, &required, nullptr);
            if (required < sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W) || required > 64 * 1024) continue;
            std::vector<std::byte> storage(required);
            auto* detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(storage.data());
            detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
            SP_DEVINFO_DATA devData{};
            devData.cbSize = sizeof(devData);
            if (!SetupDiGetDeviceInterfaceDetailW(hidSet.value, &interfaceData, detail, required, nullptr, &devData)) continue;
            auto info = metadata(hidSet.value, devData);
            info.transport = "HID metadata";
            DeviceHandle handle{CreateFileW(detail->DevicePath, 0, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                             nullptr, OPEN_EXISTING, 0, nullptr)};
            if (handle.value != INVALID_HANDLE_VALUE) {
                std::array<wchar_t, 256> text{};
                if (HidD_GetProductString(handle.value, text.data(), static_cast<ULONG>(sizeof(text)))) {
                    text.back() = L'\0';
                    info.name = utf8(text.data());
                }
                text.fill(L'\0');
                if (HidD_GetManufacturerString(handle.value, text.data(), static_cast<ULONG>(sizeof(text)))) {
                    text.back() = L'\0';
                    info.manufacturer = utf8(text.data());
                }
                HIDD_ATTRIBUTES attributes{};
                attributes.Size = sizeof(attributes);
                if (HidD_GetAttributes(handle.value, &attributes)) {
                    info.vendorId = attributes.VendorID;
                    info.productId = attributes.ProductID;
                }
                PHIDP_PREPARSED_DATA preparsed{};
                if (HidD_GetPreparsedData(handle.value, &preparsed)) {
                    HIDP_CAPS caps{};
                    if (HidP_GetCaps(preparsed, &caps) == HIDP_STATUS_SUCCESS) {
                        info.usagePage = caps.UsagePage;
                        info.usage = caps.Usage;
                        info.inputReportBytes = caps.InputReportByteLength;
                        info.outputReportBytes = caps.OutputReportByteLength;
                        info.featureReportBytes = caps.FeatureReportByteLength;
                        info.hidCapabilitiesAvailable = true;
                    }
                    HidD_FreePreparsedData(preparsed);
                }
            } else {
                info.status += "; descriptor handle unavailable";
            }
            result.push_back(std::move(info));
        }
    }

    DeviceSet pnpSet{SetupDiGetClassDevsW(nullptr, nullptr, nullptr, DIGCF_PRESENT | DIGCF_ALLCLASSES)};
    if (pnpSet.value != INVALID_HANDLE_VALUE) {
        for (DWORD index = 0;; ++index) {
            SP_DEVINFO_DATA devData{};
            devData.cbSize = sizeof(devData);
            if (!SetupDiEnumDeviceInfo(pnpSet.value, index, &devData)) break;
            const auto className = registryString(pnpSet.value, devData, SPDRP_CLASS);
            if (className != "USB" && className != "Camera" && className != "Monitor" && className != "MEDIA") continue;
            auto info = metadata(pnpSet.value, devData);
            // MEDIA is restricted to USB to avoid unrelated endpoint identifiers.
            if (className == "MEDIA" && !info.hardwareId.starts_with("USB")) continue;
            result.push_back(std::move(info));
        }
    }
    std::sort(result.begin(), result.end(), [](const DeviceInfo& a, const DeviceInfo& b) {
        return a.name < b.name;
    });
#endif
    return result;
}

} // namespace apollo::devices
