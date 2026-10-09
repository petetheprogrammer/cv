#pragma once
#include "updates/controller.h"
#include <QDialog>
class QLabel;class QPushButton;class QProgressBar;
namespace apollo::app {
class UpdateDialog final:public QDialog {
public:
    enum class Mode { InApp, Startup };
    UpdateDialog(updates::Controller& controller,QWidget* parent=nullptr,Mode mode=Mode::InApp);
    void openUpdates();
    // Returns true only when startup may continue. Update handoff and Exit both
    // return false so the caller exits before constructing the main application.
    bool runStartupCheck();
    void reject() override;
private:
    void refresh();
    updates::Controller& controller_;
    QLabel *status_,*notes_,*blocked_;
    QProgressBar* progress_;
    QPushButton *primary_,*cancel_;
    Mode mode_;
    bool started_{},closing_{},applyQueued_{};
};
}
