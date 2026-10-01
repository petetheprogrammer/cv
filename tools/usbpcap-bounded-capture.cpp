// Original development utility using USBPcap's published capture-driver API.
// https://github.com/desowin/usbpcap/blob/1.5.4.0/USBPcapDriver/include/USBPcap.h
// IOCTLs below configure the capture filter, never the captured USB device.
#define NOMINMAX
#include <windows.h>
#include <array>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <stdexcept>
#include <string>

struct Handle {
    HANDLE value{INVALID_HANDLE_VALUE};
    ~Handle() { if (value != INVALID_HANDLE_VALUE && value) CloseHandle(value); }
};
void check(bool okay, const char* operation) {
    if (!okay) throw std::runtime_error(std::string(operation) + ": " + std::to_string(GetLastError()));
}
constexpr DWORD ioctl(unsigned function, unsigned access) {
    return CTL_CODE(FILE_DEVICE_UNKNOWN, function, METHOD_BUFFERED, access);
}
void control(HANDLE handle, DWORD code, void* input = nullptr, DWORD size = 0) {
    Handle event{CreateEventW(nullptr, TRUE, FALSE, nullptr)};
    check(event.value != nullptr, "create control event");
    OVERLAPPED operation{};
    operation.hEvent = event.value;
    DWORD count{};
    if (!DeviceIoControl(handle, code, input, size, nullptr, 0, &count, &operation)) {
        check(GetLastError() == ERROR_IO_PENDING, "capture IOCTL");
        check(GetOverlappedResult(handle, &operation, &count, TRUE), "complete capture IOCTL");
    }
}
#pragma pack(push, 1)
struct AddressFilter { std::uint32_t bits[4]{}; std::uint8_t all{}; };
#pragma pack(pop)
static_assert(sizeof(AddressFilter) == 17);

int wmain(int argc, wchar_t** argv) {
    if (argc != 5) return 2; // interfaceIndex number, device address, seconds, NEW file
    std::filesystem::path outputPath(argv[4]);
    auto reportPath = outputPath.wstring() + L".native-status.txt";
    if (GetFileAttributesW(reportPath.c_str()) != INVALID_FILE_ATTRIBUTES) return 3;
    FILE* report = _wfopen(reportPath.c_str(), L"w");
    if (!report) return 3;
    std::uint64_t total{};
    try {
        const int interfaceIndex = std::stoi(argv[1]), address = std::stoi(argv[2]), seconds = std::stoi(argv[3]);
        if (interfaceIndex < 1 || interfaceIndex > 32 || address < 1 || address > 127 || seconds < 1 || seconds > 600)
            throw std::runtime_error("Invalid bounded capture selection");
        const auto path = L"\\\\.\\USBPcap" + std::to_wstring(interfaceIndex);
        Handle capture{CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                  nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr)};
        check(capture.value != INVALID_HANDLE_VALUE, "open USBPcap");
        Handle output{CreateFileW(outputPath.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr)};
        check(output.value != INVALID_HANDLE_VALUE, "create new capture");
        DWORD snap = 65535, capacity = 1024 * 1024;
        control(capture.value, ioctl(0x804, FILE_READ_ACCESS), &snap, sizeof(snap));
        control(capture.value, ioctl(0x800, FILE_READ_ACCESS), &capacity, sizeof(capacity));
        AddressFilter filter{};
        filter.bits[address / 32] = std::uint32_t{1} << (address % 32);
        control(capture.value, ioctl(0x801, FILE_READ_ACCESS | FILE_WRITE_ACCESS), &filter, sizeof(filter));
        fprintf(report, "running interfaceIndex=%d address=%d seconds=%d all=false new=false descriptors=false\n", interfaceIndex,address,seconds);
        fflush(report);
        Handle event{CreateEventW(nullptr, TRUE, FALSE, nullptr)};
        check(event.value != nullptr, "create read event");
        std::array<std::byte, 65536> buffer;
        const auto deadline = GetTickCount64() + seconds * 1000ULL;
        const auto stopPath = outputPath.wstring() + L".stop";
        bool stopping{};
        while (!stopping) {
            OVERLAPPED operation{};
            operation.hEvent = event.value;
            ResetEvent(event.value);
            DWORD received{};
            if (!ReadFile(capture.value, buffer.data(), static_cast<DWORD>(buffer.size()), &received, &operation)) {
                check(GetLastError() == ERROR_IO_PENDING, "read capture");
                while (WaitForSingleObject(event.value, 100) == WAIT_TIMEOUT) {
                    if (GetTickCount64() >= deadline || GetFileAttributesW(stopPath.c_str()) != INVALID_FILE_ATTRIBUTES) {
                        stopping = true;
                        CancelIoEx(capture.value, &operation);
                        break;
                    }
                }
                if (!GetOverlappedResult(capture.value, &operation, &received, TRUE)) {
                    check(stopping && GetLastError() == ERROR_OPERATION_ABORTED, "complete capture read");
                    received = 0;
                }
            }
            if (received) {
                DWORD written{};
                check(WriteFile(output.value, buffer.data(), received, &written, nullptr) && written == received, "write capture");
                total += received;
            }
            stopping = stopping || GetTickCount64() >= deadline || GetFileAttributesW(stopPath.c_str()) != INVALID_FILE_ATTRIBUTES;
        }
        control(capture.value, ioctl(0x802, FILE_READ_ACCESS | FILE_WRITE_ACCESS));
        check(FlushFileBuffers(output.value), "flush capture");
        fprintf(report, "finished bytes=%llu graceful=true\n", static_cast<unsigned long long>(total));
        fclose(report);
        return 0;
    } catch (const std::exception& error) {
        fprintf(report, "error %s bytes=%llu\n", error.what(), static_cast<unsigned long long>(total));
        fclose(report);
        return 1;
    }
}
