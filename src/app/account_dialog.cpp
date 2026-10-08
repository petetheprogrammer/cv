#include "account_dialog.h"
#include "licensing/account_client.h"
#include <QApplication>
#include <QDesktopServices>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QTabWidget>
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
    setWindowTitle("Apollo Account / Support");resize(560,540);
    auto layout=new QVBoxLayout(this);
    identity_=label("Not signed in",layout);identity_->setObjectName("accountIdentity");
    auto heading=identity_->font();heading.setPointSize(heading.pointSize()+3);heading.setBold(true);identity_->setFont(heading);
    status_=label({},layout);status_->setObjectName("accountStatus");
    auto tabs=new QTabWidget(this);tabs->setObjectName("accountTabs");layout->addWidget(tabs);
    auto accountPage=new QWidget;auto accountLayout=new QVBoxLayout(accountPage);
    tabs->addTab(accountPage,"My account");
    signIn_=button("Sign in / create account","accountSignIn",accountLayout);
    connect(signIn_,&QPushButton::clicked,this,[this]{account_.signIn();});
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
    accountLayout->addStretch();
    signOut_=button("Sign out","accountSignOut",accountLayout);
    connect(signOut_,&QPushButton::clicked,this,[this]{key_->clear();account_.signOut();});
    connect(this,&QDialog::finished,key_,&QLineEdit::clear);
    auto support=new QWidget;auto supportLayout=new QVBoxLayout(support);tabs->addTab(support,"Support");
    auto subject=new QLineEdit;subject->setObjectName("supportSubject");subject->setPlaceholderText("Subject (no passwords or keys)");subject->setMaxLength(160);supportLayout->addWidget(subject);
    auto message=new QPlainTextEdit;message->setObjectName("supportMessage");message->setPlaceholderText("Describe the problem.");supportLayout->addWidget(message);
    label("Your latest accepted technical profile is refreshed and attached when available. No gameplay recordings are collected.",supportLayout);
    connect(button("Send support ticket","sendSupportTicket",supportLayout),&QPushButton::clicked,this,[this,subject,message]{account_.ticket(subject->text(),message->toPlainText());});
    connect(button("View my tickets online","openSupportPortal",supportLayout),&QPushButton::clicked,this,[this]{if(account_.serverUrl().startsWith("https://"))QDesktopServices::openUrl(QUrl(account_.serverUrl()+"support"));});
    auto details=button("Privacy & device details","accountPrivacy",layout);
    privacy_=new QDialog(this);privacy_->setObjectName("accountPrivacyDialog");privacy_->setWindowTitle("Apollo privacy & device details");privacy_->resize(540,420);
    auto privacyLayout=new QVBoxLayout(privacy_);device_=label({},privacyLayout);device_->setObjectName("accountDeviceId");
    label("Technical profiles help with compatibility and support. You can stop sharing and delete uploaded reports here. Doing so blocks new paid access until you accept again; existing signed access expires normally.",privacyLayout);
    connect(button("Read the technical-profile policy","readProfilePolicy",privacyLayout),&QPushButton::clicked,this,[this]{if(account_.serverUrl().startsWith("https://"))QDesktopServices::openUrl(QUrl(account_.serverUrl()+"account/technical-profile"));});
    accept_=button("Review and enable sharing","acceptProfile",privacyLayout);
    connect(accept_,&QPushButton::clicked,this,[this]{
        QMessageBox consent(QMessageBox::Question,"Technical-profile sharing","Accept policy apollo-profile/2 for disclosed compatibility and support diagnostics? No recordings or file contents. You can withdraw here at any time.",QMessageBox::Yes|QMessageBox::No,privacy_);
        consent.setDefaultButton(QMessageBox::No);
        consent.setDetailedText("Windows/build/architecture; CPU/RAM/GPU and driver; relevant runtimes/dependencies; Apollo/script/model identifiers; capture configuration/driver; available Titan status/firmware; bounded error codes and selected script/model paths with username redacted. The server records your account-linked public-key Device ID and observed IP. Unknown fields are allowed. Refresh at startup/changes/daily/tickets; default retention 30 days. Withdrawal deletes reports and blocks new paid leases; issued leases expire within 15 minutes. Upload outages do not cancel valid access. Remote access and system changes require separate approval.");
        if(consent.exec()==QMessageBox::Yes)account_.acceptSharing();
    });
    withdraw_=button("Stop sharing & delete reports","withdrawProfile",privacyLayout);
    connect(withdraw_,&QPushButton::clicked,this,[this]{if(QMessageBox::question(privacy_,"Stop technical-profile sharing?","Delete uploaded reports and stop collection? Ticket text and licensing records remain. New paid access will need explicit acceptance again; existing access expires within 15 minutes.",QMessageBox::Yes|QMessageBox::No,QMessageBox::No)==QMessageBox::Yes)account_.revokeSharing();});
    move_=button("Move my license to this PC","moveLicense",privacyLayout);
    connect(move_,&QPushButton::clicked,this,[this]{if(QMessageBox::question(privacy_,"Move your license?","Stop renewals on the previous PC and move access here? Existing leases must expire first (up to 15 minutes). Moves normally have a 24-hour cooldown.",QMessageBox::Yes|QMessageBox::No,QMessageBox::No)==QMessageBox::Yes)account_.activate(true);});
    privacyLayout->addStretch();
    connect(details,&QPushButton::clicked,this,[this]{refresh();privacy_->show();privacy_->raise();});
    account_.changed=[this]{refresh();};
    auto clock=new QTimer(this);clock->setInterval(60000);connect(clock,&QTimer::timeout,this,[this]{refresh();});clock->start();
    refresh();
}
AccountDialog::~AccountDialog(){account_.changed={};}
void AccountDialog::refresh(){
    const bool signedIn=account_.signedIn();
    identity_->setText(signedIn?(account_.accountEmail().isEmpty()?QString("Signed in to Apollo"):QString("Signed in as ")+account_.accountEmail()):account_.signingIn()?QString("Signing in - finish in your browser"):QString("Not signed in"));
    status_->setText(account_.status());license_->setText(account_.licenseStatus());
    device_->setText("Device ID / HWID: "+account_.deviceId()+"\nA protected device key identifies this PC, not its RAM, GPU or IP address. Hardware attestation is not claimed.\n\n"+account_.connectionDiagnostics());
    signIn_->setVisible(!signedIn);signIn_->setEnabled(!account_.busy());signOut_->setVisible(signedIn||account_.busy());
    signOut_->setText(signedIn?"Sign out":"Cancel sign-in");
    // Editing a masked draft needs no authorization. Only submission does.
    // Preserve it across browser sign-in/status refresh, but clear on session loss.
    if(wasSignedIn_&&!signedIn)key_->clear();
    redeem_->setEnabled(signedIn&&!account_.busy()&&!key_->text().trimmed().isEmpty());
    refresh_->setEnabled(signedIn&&!account_.busy());accept_->setVisible(account_.profileAcceptanceNeeded());withdraw_->setEnabled(signedIn);
    move_->setVisible(signedIn&&account_.transferNeeded());move_->setEnabled(!account_.busy());
    if(signedIn&&!wasSignedIn_){raise();QApplication::alert(this);}
    wasSignedIn_=signedIn;
}
}
