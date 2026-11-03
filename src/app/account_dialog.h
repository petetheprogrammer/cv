#pragma once
#include <QDialog>
class QLabel;class QLineEdit;class QPushButton;
namespace apollo::licensing {class AccountClient;}
namespace apollo::app {
class AccountDialog final:public QDialog {
public:
    explicit AccountDialog(licensing::AccountClient& account,QWidget* parent=nullptr);
    ~AccountDialog() override;
    void showIfSignInRequired();
private:
    void refresh();
    licensing::AccountClient& account_;
    QLabel *identity_,*status_,*license_,*remembered_;
    QLineEdit* key_;
    QPushButton *signIn_,*signOut_,*redeem_,*refresh_,*move_;
    bool wasSignedIn_{};
};
}
