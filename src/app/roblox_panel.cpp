#include "roblox_panel.h"
#include "script_controls_style.h"
#include "value_controls.h"

#include <QFormLayout>
#include <QHideEvent>
#include <QPushButton>
#include <QSettings>

namespace apollo::app {
RobloxPanel::RobloxPanel(QSettings& settings, QWidget* parent)
    : QDialog(parent), blockedReason_("Connect a controller in Apollo.") {
    setObjectName("cvRobloxPanel");
    setWindowTitle("Apollo | Roblox");
    setStyleSheet(scriptControlsStyle());
    setMinimumWidth(340);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(18, 16, 18, 16);
    layout->setSpacing(12);
    layout->addWidget(scriptHeading("ROBLOX", "Auto X Clicker",
        "Repeat X on the connected console. Stop the clicker before leaving Roblox."));

    auto* form = new QFormLayout;
    button_ = new QLabel("X");
    form->addRow("Controller button", button_);
    interval_ = new ValueSpinBox;
    interval_->setObjectName("robloxTapInterval");
    interval_->setAccessibleName("Time between presses");
    interval_->setRange(100, 5000);
    interval_->setSingleStep(10);
    interval_->setSuffix(" ms");
    interval_->setKeyboardTracking(false);
    interval_->setValue(settings.value("roblox/intervalMs", 250).toInt());
    form->addRow("Time between presses", interval_);
    layout->addLayout(form);
    QObject::connect(interval_, &QSpinBox::valueChanged, this, [&settings](int milliseconds) {
        settings.setValue("roblox/intervalMs", milliseconds);
    });

    status_ = new QLabel;
    status_->setWordWrap(true);
    status_->setProperty("role", "status");
    layout->addWidget(status_);

    outputStatus_ = new QLabel;
    outputStatus_->setObjectName("robloxObservedOutput");
    outputStatus_->setWordWrap(true);
    outputStatus_->setProperty("role", "hint");
    outputStatus_->hide();
    layout->addWidget(outputStatus_);

    auto* actions = new QHBoxLayout;
    start_ = new QPushButton("Start");
    start_->setObjectName("robloxStart");
    start_->setProperty("role", "primary");
    start_->setAutoDefault(false);
    stop_ = new QPushButton("Stop");
    stop_->setObjectName("robloxStop");
    stop_->setAutoDefault(false);
    actions->addWidget(start_);
    actions->addWidget(stop_);
    actions->addStretch();
    layout->addLayout(actions);
    QObject::connect(start_, &QPushButton::clicked, this, [this] {
        if (!isVisible() || !blockedReason_.isEmpty()) return;
        stopReason_.clear();
        running_ = true;
        observedTaps_ = 0;
        outputPressed_ = false;
        outputStatus_->setText("Waiting for controller output reports.");
        outputStatus_->show();
        refresh();
    });
    QObject::connect(stop_, &QPushButton::clicked, this, [this] { disarm(); });
    refresh();
}

int RobloxPanel::intervalMs() const { return interval_->value(); }

void RobloxPanel::observeOutput(const core::ControllerState& input, const core::ControllerState& output, core::Button button) {
    if (!running_) return;
    if (!output.connected) {
        outputStatus_->setText(QString("Output reports unavailable. Taps observed: %1").arg(observedTaps_));
        return;
    }
    const bool pressed = output.pressed(button);
    if (pressed && !outputPressed_ && input.connected && !input.pressed(button)) ++observedTaps_;
    outputPressed_ = pressed;
    outputStatus_->setText(QString("Taps observed: %1").arg(observedTaps_));
}

void RobloxPanel::setAvailability(const QString& button, const QString& blockedReason) {
    if (button_->text() == button && blockedReason_ == blockedReason) return;
    button_->setText(button);
    blockedReason_ = blockedReason;
    if (!blockedReason_.isEmpty()) disarm();
    else refresh();
}

void RobloxPanel::disarm(const QString& reason) {
    const bool wasRunning = running_;
    running_ = false;
    stopReason_ = reason;
    if (wasRunning && onStopped) onStopped();
    refresh();
}

void RobloxPanel::hideEvent(QHideEvent* event) {
    disarm();
    QDialog::hideEvent(event);
}

void RobloxPanel::refresh() {
    start_->setEnabled(!running_ && blockedReason_.isEmpty());
    stop_->setEnabled(running_);
    if (!blockedReason_.isEmpty()) status_->setText(blockedReason_);
    else if (!stopReason_.isEmpty()) status_->setText(stopReason_);
    else status_->setText(running_ ? "Clicker active." : "Ready. Open Roblox, then click Start.");
}
}
