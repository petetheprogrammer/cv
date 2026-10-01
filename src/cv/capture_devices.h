#pragma once
#include <QString>
#include <vector>

namespace apollo::cv {
struct CaptureDevice {
    int index{};
    QString name;
    QString devicePath;
};
struct CaptureDevices {
    std::vector<CaptureDevice> devices;
    QString error;
};
// Same ordered DirectShow moniker list used by OpenCV CAP_DSHOW getDevice().
// Enumeration never opens the device or starts video/audio capture.
CaptureDevices enumerateCaptureDevices();
}
