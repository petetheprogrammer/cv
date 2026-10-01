#include "capture_devices.h"
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dshow.h>
#include <oleauto.h>
#endif

namespace apollo::cv {
CaptureDevices enumerateCaptureDevices() {
    CaptureDevices result;
#ifdef _WIN32
    const auto initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(initialized) && initialized != RPC_E_CHANGED_MODE) { result.error = "Could not initialize capture device discovery."; return result; }
    ICreateDevEnum* system{};
    IEnumMoniker* enumeration{};
    auto hr = CoCreateInstance(CLSID_SystemDeviceEnum, nullptr, CLSCTX_INPROC_SERVER, IID_ICreateDevEnum, reinterpret_cast<void**>(&system));
    if (SUCCEEDED(hr)) hr = system->CreateClassEnumerator(CLSID_VideoInputDeviceCategory, &enumeration, 0);
    if (hr == S_OK && enumeration) {
        IMoniker* moniker{};
        int index = 0;
        while (index < 32 && enumeration->Next(1, &moniker, nullptr) == S_OK) {
            CaptureDevice device{index, QString("Capture device %1").arg(index), {}};
            IPropertyBag* properties{};
            if (SUCCEEDED(moniker->BindToStorage(nullptr, nullptr, IID_IPropertyBag, reinterpret_cast<void**>(&properties)))) {
                auto read = [&](const wchar_t* key) {
                    VARIANT value; VariantInit(&value); QString text;
                    if (SUCCEEDED(properties->Read(key, &value, nullptr)) && value.vt == VT_BSTR) text = QString::fromWCharArray(value.bstrVal);
                    VariantClear(&value); return text;
                };
                const auto friendlyName = read(L"FriendlyName");
                if (!friendlyName.isEmpty()) device.name = friendlyName;
                device.devicePath = read(L"DevicePath");
                properties->Release();
            }
            result.devices.push_back(std::move(device));
            moniker->Release(); ++index;
        }
    } else if (FAILED(hr)) result.error = "Windows could not enumerate video capture sources.";
    if (enumeration) enumeration->Release();
    if (system) system->Release();
    if (SUCCEEDED(initialized)) CoUninitialize();
#else
    result.error = "DirectShow capture discovery currently requires Windows.";
#endif
    return result;
}
}
