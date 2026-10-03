#pragma once
#include "updates/controller.h"
#include <QDialog>
class QLabel;class QPushButton;class QProgressBar;
namespace apollo::app {
class UpdateDialog final:public QDialog {
public:
    UpdateDialog(updates::Controller& controller,QWidget* parent=nullptr);
    void openUpdates();
private:
    void refresh();
    updates::Controller& controller_;
    QLabel *status_,*notes_,*blocked_;
    QProgressBar* progress_;
    QPushButton *primary_,*cancel_;
};
}
