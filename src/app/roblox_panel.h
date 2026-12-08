#pragma once

#include "core/controller_state.h"
#include <QDialog>
#include <functional>

class QHideEvent;
class QLabel;
class QPushButton;
class QSettings;
class QSpinBox;

namespace apollo::app {
class RobloxPanel final : public QDialog {
public:
    explicit RobloxPanel(QSettings& settings, QWidget* parent = nullptr);
    bool running() const { return running_; }
    int intervalMs() const;
    void setAvailability(const QString& button, const QString& blockedReason);
    void observeOutput(const core::ControllerState& input, const core::ControllerState& output, core::Button button);
    void disarm(const QString& reason = {});
    std::function<void()> onStopped;

protected:
    void hideEvent(QHideEvent* event) override;

private:
    void refresh();
    bool running_{};
    bool outputPressed_{};
    std::uint64_t observedTaps_{};
    QString blockedReason_;
    QString stopReason_;
    QLabel* button_{};
    QLabel* status_{};
    QLabel* outputStatus_{};
    QSpinBox* interval_{};
    QPushButton* start_{};
    QPushButton* stop_{};
};
}
