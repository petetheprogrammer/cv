#include "usb_controller.h"
#include "receiver.h"
#include <array>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#include <setupapi.h>
#include <cfgmgr32.h>
extern "C" {
#include <hidsdi.h>
#include <hidpi.h>
}
#endif

namespace apollo::remote {
struct UsbController::Impl {
    core::ControllerState state;quint64 received{},reports{},lastPoll{};QString error;
#ifdef _WIN32
    HANDLE device{INVALID_HANDLE_VALUE},event{};OVERLAPPED io{};bool reading{};
    std::array<std::uint8_t,64> buffer{};
    void stopRead() {
        if(reading) {CancelIoEx(device,&io);DWORD count{};GetOverlappedResult(device,&io,&count,TRUE);reading=false;}
    }
    ~Impl() {stopRead();if(device!=INVALID_HANDLE_VALUE) CloseHandle(device);if(event) CloseHandle(event);}
#endif
};
UsbController::UsbController():impl_(std::make_unique<Impl>()){}
UsbController::~UsbController()=default;
bool UsbController::open(QString& error) {
    impl_=std::make_unique<Impl>();auto& s=*impl_;
    const auto fail=[&](const QString& reason){s.error=error=reason;return false;};
#ifdef _WIN32
    GUID guid{};HidD_GetHidGuid(&guid);
    const auto list=SetupDiGetClassDevsW(&guid,nullptr,nullptr,DIGCF_PRESENT|DIGCF_DEVICEINTERFACE);
    if(list==INVALID_HANDLE_VALUE) return fail("Could not enumerate USB controllers.");
    struct ListCleanup {HDEVINFO list;~ListCleanup(){SetupDiDestroyDeviceInfoList(list);}} cleanup{list};
    std::wstring path;
    for(DWORD i=0;i<1024;++i) {
        SP_DEVICE_INTERFACE_DATA interfaceData{};interfaceData.cbSize=sizeof(interfaceData);
        if(!SetupDiEnumDeviceInterfaces(list,nullptr,&guid,i,&interfaceData)) break;
        DWORD size{};SetupDiGetDeviceInterfaceDetailW(list,&interfaceData,nullptr,0,&size,nullptr);
        if(size<sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W) || size>65536) continue;
        std::vector<std::byte> storage(size);
        auto* detail=reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(storage.data());detail->cbSize=sizeof(*detail);
        SP_DEVINFO_DATA info{};info.cbSize=sizeof(info);
        if(!SetupDiGetDeviceInterfaceDetailW(list,&interfaceData,detail,size,nullptr,&info)) continue;
        DEVINST ancestor=info.DevInst;bool usb=false;
        for(int depth=0;depth<8;++depth) {
            wchar_t name[MAX_DEVICE_ID_LEN]{};
            if(CM_Get_Device_IDW(ancestor,name,MAX_DEVICE_ID_LEN,0)!=CR_SUCCESS) break;
            if(_wcsnicmp(name,L"USB\\VID_054C&PID_0CE6",21)==0) {usb=true;break;}
            DEVINST parent{};if(CM_Get_Parent(&parent,ancestor,0)!=CR_SUCCESS) break;ancestor=parent;
        }
        if(!usb) continue;
        const HANDLE metadata=CreateFileW(detail->DevicePath,0,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,0,nullptr);
        if(metadata==INVALID_HANDLE_VALUE) continue;
        struct Close {HANDLE h;~Close(){CloseHandle(h);}} close{metadata};
        HIDD_ATTRIBUTES attributes{};attributes.Size=sizeof(attributes);
        if(!HidD_GetAttributes(metadata,&attributes) || attributes.VendorID!=0x054c || attributes.ProductID!=0x0ce6) continue;
        PHIDP_PREPARSED_DATA preparsed{};if(!HidD_GetPreparsedData(metadata,&preparsed)) continue;
        HIDP_CAPS caps{};const auto status=HidP_GetCaps(preparsed,&caps);HidD_FreePreparsedData(preparsed);
        if(status!=HIDP_STATUS_SUCCESS || caps.UsagePage!=1 || caps.Usage!=5 || caps.InputReportByteLength!=64) continue;
        if(!path.empty()) return fail("Connect only one standard DualSense by USB for this test.");
        path=detail->DevicePath;
    }
    if(path.empty()) return fail("Connect a standard DualSense directly to this PC by USB. This test does not support Bluetooth or DualSense Edge yet.");
    s.device=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,FILE_FLAG_OVERLAPPED,nullptr);
    if(s.device==INVALID_HANDLE_VALUE) return fail("Could not read the USB DualSense. Close other controller tools, then retry.");
    s.event=CreateEventW(nullptr,TRUE,FALSE,nullptr);if(!s.event) return fail("Could not create the USB input event.");
    s.io.hEvent=s.event;HidD_SetNumInputBuffers(s.device,16);HidD_FlushQueue(s.device);return true;
#else
    return fail("The wired controller test currently requires Windows.");
#endif
}
core::ControllerState UsbController::poll(quint64 now) {
    auto& s=*impl_;
#ifdef _WIN32
    if(s.device==INVALID_HANDLE_VALUE || !s.error.isEmpty()) return {};
    if(s.lastPoll && (now<s.lastPoll || now-s.lastPoll>=25'000'000)) {
        s.stopRead();HidD_FlushQueue(s.device);s.state={};s.received=0;
        // Return one disconnected sample so the neutral/rearm latch observes
        // the gap even if a new held report is already waiting.
        s.lastPoll=now;return {};
    }
    s.lastPoll=now;
    for(int batch=0;batch<32;++batch) {
        DWORD count{};
        if(!s.reading) {
            ResetEvent(s.event);
            if(ReadFile(s.device,s.buffer.data(),s.buffer.size(),&count,&s.io)) SetEvent(s.event);
            else if(GetLastError()!=ERROR_IO_PENDING) {s.error="The USB controller disconnected. Reconnect it and start a new test.";return {};}
            s.reading=true;
        }
        if(WaitForSingleObject(s.event,0)!=WAIT_OBJECT_0) break;
        if(!GetOverlappedResult(s.device,&s.io,&count,FALSE)) {s.reading=false;s.error="USB controller input stopped. Start a new test after reconnecting.";return {};}
        s.reading=false;core::ControllerState sample;
        if(count!=s.buffer.size() || !decodeDualSenseUsb(std::span(s.buffer.data(),count),sample)) {
            s.error="The USB controller returned an unsupported report.";return {};
        }
        sample.sequence=++s.reports;sample.timestampNs=now;s.state=sample;s.received=now;
        if(batch==31) {s.stopRead();HidD_FlushQueue(s.device);s.state={};s.received=0;return {};}
    }
#endif
    return s.state;
}
quint64 UsbController::receivedAt() const {return impl_->received;}
quint64 UsbController::reportCount() const {return impl_->reports;}
QString UsbController::error() const {return impl_->error;}
}
