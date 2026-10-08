#pragma once
#include <QDialog>
class QLabel;class QLineEdit;class QPushButton;
namespace apollo::licensing {class AccountClient;}
namespace apollo::app {
class AccountDialog final:public QDialog {
public:
    explicit AccountDialog(licensing::AccountClient& account,QWidget* parent=nullptr);
    ~AccountDialog() override;
private:
    void refresh();
    licensing::AccountClient& account_;
    QDialog* privacy_;
    QLabel *identity_,*status_,*license_,*device_;
    QLineEdit* key_;
    QPushButton *signIn_,*signOut_,*redeem_,*refresh_,*accept_,*withdraw_,*move_;
    bool wasSignedIn_{};
};
}
