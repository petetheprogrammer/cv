#pragma once
#include "core/controller_state.h"
#include <QString>
#include <memory>

namespace apollo::remote {
// Read-only physical wired DualSense. No virtual driver, output report,
// Bluetooth fallback or automatic device reselection after disconnection.
class UsbController final {
public:
    UsbController();~UsbController();
    bool open(QString& error);
    core::ControllerState poll(quint64 nowNs);
    quint64 receivedAt() const;
    quint64 reportCount() const;
    QString error() const;
private:
    struct Impl;std::unique_ptr<Impl> impl_;
};
}
