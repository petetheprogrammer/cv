#include "account_dialog.h"
#include "licensing/account_client.h"
#include <QApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>
namespace apollo::app {
namespace {
QLabel* label(const QString& text,QVBoxLayout* layout) {
    auto result=new QLabel(text);result->setTextFormat(Qt::PlainText);result->setWordWrap(true);
    result->setTextInteractionFlags(Qt::TextSelectableByMouse);layout->addWidget(result);return result;
}
QPushButton* button(const QString& text,const QString& name,QVBoxLayout* layout) {
    auto result=new QPushButton(text);result->setObjectName(name);result->setAutoDefault(false);layout->addWidget(result);return result;
}
}
AccountDialog::AccountDialog(licensing::AccountClient& account,QWidget* parent):QDialog(parent),account_(account) {
    setWindowTitle("Apollo Account");resize(560,540);
    auto layout=new QVBoxLayout(this);
    identity_=label("Not signed in",layout);identity_->setObjectName("accountIdentity");
    auto heading=identity_->font();heading.setPointSize(heading.pointSize()+3);heading.setBold(true);identity_->setFont(heading);
    status_=label({},layout);status_->setObjectName("accountStatus");
    auto accountPage=new QWidget(this);auto accountLayout=new QVBoxLayout(accountPage);
    layout->addWidget(accountPage);
    signIn_=button("Sign in / create account","accountSignIn",accountLayout);
    connect(signIn_,&QPushButton::clicked,this,[this]{account_.signIn();});
    remembered_=label(account_.rememberedSignInStatus(),accountLayout);remembered_->setObjectName("rememberedSignInStatus");
    license_=label({},accountLayout);license_->setObjectName("licenseStatus");
    auto keyLabel=label("Put your license key here",accountLayout);
    key_=new QLineEdit(accountPage);key_->setObjectName("licenseKey");key_->setPlaceholderText("SV-...");key_->setMaxLength(80);key_->setEchoMode(QLineEdit::Password);keyLabel->setBuddy(key_);
    auto keyRow=new QHBoxLayout;keyRow->addWidget(key_,1);
    auto paste=new QPushButton("Paste key",accountPage);paste->setObjectName("pasteLicenseKey");paste->setAutoDefault(false);
    keyRow->addWidget(paste);accountLayout->addLayout(keyRow);
    connect(paste,&QPushButton::clicked,this,[this]{key_->setFocus();key_->selectAll();key_->paste();});
    label("Paste your key, then sign in if needed. Use license key becomes available when you're signed in.",accountLayout);
    redeem_=button("Use license key","useLicenseKey",accountLayout);
    const auto redeem=[this]{const auto value=key_->text();key_->clear();account_.redeemKey(value);};
    connect(redeem_,&QPushButton::clicked,this,redeem);
    connect(key_,&QLineEdit::returnPressed,this,[this,redeem]{if(redeem_->isEnabled())redeem();});
    connect(key_,&QLineEdit::textChanged,this,[this]{redeem_->setEnabled(account_.signedIn()&&!account_.busy()&&!key_->text().trimmed().isEmpty());});
    label("Your key is checked securely and linked to your account and this PC. You only enter it once. Signing in never starts scripts or controller output.",accountLayout);
    refresh_=button("Check license status","checkLicenseStatus",accountLayout);
    connect(refresh_,&QPushButton::clicked,this,[this]{account_.refreshAccount();});
    move_=button("Move my license to this PC","moveLicense",accountLayout);
    connect(move_,&QPushButton::clicked,this,[this]{if(QMessageBox::question(this,"Move your license?","Stop renewals on the previous PC and move access here? Existing leases must expire first (up to 15 minutes). Moves normally have a 24-hour cooldown.",QMessageBox::Yes|QMessageBox::No,QMessageBox::No)==QMessageBox::Yes)account_.activate(true);});
    accountLayout->addStretch();
    signOut_=button("Sign out","accountSignOut",accountLayout);
    connect(signOut_,&QPushButton::clicked,this,[this]{key_->clear();account_.signOut();});
    connect(this,&QDialog::finished,key_,&QLineEdit::clear);
    account_.changed=[this]{refresh();};
    auto clock=new QTimer(this);clock->setInterval(60000);connect(clock,&QTimer::timeout,this,[this]{refresh();});clock->start();
    refresh();
}
AccountDialog::~AccountDialog(){account_.changed={};}
void AccountDialog::showIfSignInRequired(){
    // A pending product/menu lease is not a missing account session. Let normal
    // license and engine preparation finish without interrupting signed-in users.
    if(account_.signedIn() || account_.busy())return;
    show();raise();activateWindow();
}
void AccountDialog::refresh(){
    const bool signedIn=account_.signedIn();
    identity_->setText(signedIn?(account_.accountEmail().isEmpty()?QString("Signed in to Apollo"):QString("Signed in as ")+account_.accountEmail()):account_.restoringSignIn()?QString("Restoring saved sign-in..."):account_.signingIn()?QString("Signing in - finish in your browser"):QString("Not signed in"));
    status_->setText(account_.status());license_->setText(account_.licenseStatus());
    remembered_->setText(account_.rememberedSignInStatus());
    signIn_->setVisible(!signedIn);signIn_->setEnabled(!account_.busy());signOut_->setVisible(signedIn||account_.busy());
    signOut_->setText(signedIn?"Sign out":"Cancel sign-in");
    // Editing a masked draft needs no authorization. Only submission does.
    // Preserve it across browser sign-in/status refresh, but clear on session loss.
    if(wasSignedIn_&&!signedIn)key_->clear();
    redeem_->setEnabled(signedIn&&!account_.busy()&&!key_->text().trimmed().isEmpty());
    refresh_->setEnabled(signedIn&&!account_.busy());
    move_->setVisible(signedIn&&account_.transferNeeded());move_->setEnabled(!account_.busy());
    if(isVisible()&&signedIn&&!wasSignedIn_){raise();QApplication::alert(this);}
    wasSignedIn_=signedIn;
}
}
