// Read-only Windows hub connection metadata. No USB control transfers or
// report I/O. The only IOCTLs below query the Windows hub driver's inventory.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <setupapi.h>
#include <initguid.h>
#include <usbiodef.h>
#include <usbioctl.h>

#include <algorithm>
#include <cstddef>
#include <iostream>
#include <vector>

int main() {
    const auto set = SetupDiGetClassDevsW(&GUID_DEVINTERFACE_USB_HUB, nullptr, nullptr,
                                         DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (set == INVALID_HANDLE_VALUE) return 1;
    std::cout << "{\"schemaVersion\":1,\"source\":\"Windows hub connection metadata\",\"devices\":[";
    bool firstDevice = true;
    unsigned errors{};
    for (DWORD index = 0;; ++index) {
        SP_DEVICE_INTERFACE_DATA interfaceData{};
        interfaceData.cbSize = sizeof(interfaceData);
        if (!SetupDiEnumDeviceInterfaces(set, nullptr, &GUID_DEVINTERFACE_USB_HUB, index, &interfaceData)) break;
        DWORD required{};
        SetupDiGetDeviceInterfaceDetailW(set, &interfaceData, nullptr, 0, &required, nullptr);
        if (required < sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W) || required > 65536) { ++errors; continue; }
        std::vector<std::byte> pathStorage(required);
        auto* detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(pathStorage.data());
        detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        if (!SetupDiGetDeviceInterfaceDetailW(set, &interfaceData, detail, required, nullptr, nullptr)) { ++errors; continue; }
        // FILE_ANY_ACCESS metadata IOCTLs work with zero requested device access.
        const auto handle = CreateFileW(detail->DevicePath, 0, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                         nullptr, OPEN_EXISTING, 0, nullptr);
        if (handle == INVALID_HANDLE_VALUE) { ++errors; continue; }
        USB_NODE_INFORMATION hub{};
        hub.NodeType = UsbHub;
        DWORD returned{};
        if (!DeviceIoControl(handle, IOCTL_USB_GET_NODE_INFORMATION, &hub, sizeof(hub),
                             &hub, sizeof(hub), &returned, nullptr)) {
            ++errors;
            CloseHandle(handle);
            continue;
        }
        constexpr std::size_t maxPipes = 32;
        for (ULONG port = 1; port <= hub.u.HubInformation.HubDescriptor.bNumberOfPorts; ++port) {
            std::vector<std::byte> connectionStorage(sizeof(USB_NODE_CONNECTION_INFORMATION_EX) + maxPipes * sizeof(USB_PIPE_INFO));
            auto* connection = reinterpret_cast<USB_NODE_CONNECTION_INFORMATION_EX*>(connectionStorage.data());
            connection->ConnectionIndex = port;
            const auto bufferBytes = static_cast<DWORD>(connectionStorage.size());
            if (!DeviceIoControl(handle, IOCTL_USB_GET_NODE_CONNECTION_INFORMATION_EX,
                                 connection, bufferBytes, connection, bufferBytes, &returned, nullptr)) { ++errors; continue; }
            if (connection->ConnectionStatus != DeviceConnected) continue;
            if (returned < offsetof(USB_NODE_CONNECTION_INFORMATION_EX, PipeList)) { ++errors; continue; }
            const auto availablePipes = (returned - offsetof(USB_NODE_CONNECTION_INFORMATION_EX, PipeList)) / sizeof(USB_PIPE_INFO);
            const auto pipeCount = std::min<std::size_t>({connection->NumberOfOpenPipes, maxPipes, availablePipes});
            if (!firstDevice) std::cout << ',';
            firstDevice = false;
            std::cout << "{\"vendorId\":" << connection->DeviceDescriptor.idVendor
                      << ",\"productId\":" << connection->DeviceDescriptor.idProduct
                      << ",\"hubIndex\":" << index
                      << ",\"port\":" << port
                      << ",\"deviceAddress\":" << connection->DeviceAddress
                      << ",\"usbVersionBcd\":" << connection->DeviceDescriptor.bcdUSB
                      << ",\"deviceClass\":" << static_cast<unsigned>(connection->DeviceDescriptor.bDeviceClass)
                      << ",\"isHub\":" << (connection->DeviceIsHub ? "true" : "false")
                      << ",\"currentConfiguration\":" << static_cast<unsigned>(connection->CurrentConfigurationValue)
                      << ",\"reportedOpenPipes\":" << connection->NumberOfOpenPipes
                      << ",\"endpoints\":[";
            for (std::size_t pipe = 0; pipe < pipeCount; ++pipe) {
                if (pipe) std::cout << ',';
                const auto& descriptor = connection->PipeList[pipe].EndpointDescriptor;
                const auto address = descriptor.bEndpointAddress;
                const auto transferType = descriptor.bmAttributes & 0x03;
                std::cout << "{\"address\":" << static_cast<unsigned>(address)
                          << ",\"direction\":\"" << ((address & 0x80) ? "in" : "out")
                          << "\",\"transferType\":\"" << (transferType == 3 ? "interrupt" : transferType == 2 ? "bulk" : transferType == 1 ? "isochronous" : "control")
                          << "\",\"maximumPacketSizeRaw\":" << descriptor.wMaxPacketSize
                          << ",\"intervalRaw\":" << static_cast<unsigned>(descriptor.bInterval) << '}';
            }
            std::cout << "]}";
        }
        CloseHandle(handle);
    }
    SetupDiDestroyDeviceInfoList(set);
    std::cout << "],\"queryErrors\":" << errors << "}\n";
    return 0;
}
