#include "connection_dialog.h"
#include "remote/credential_store.h"
#include "remote/discovery.h"
#include "remote/psn_account.h"
#include "remote/registration.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QDir>
#include <QElapsedTimer>
#include <QFormLayout>
#include <QFutureWatcher>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRegularExpressionValidator>
#include <QScrollArea>
#include <QStandardPaths>
#include <QTabWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <QtConcurrent>

namespace apollo::app {
namespace {
QLabel* note(const QString& text,QVBoxLayout* layout) {
    auto* label=new QLabel(text);label->setWordWrap(true);label->setTextFormat(Qt::PlainText);layout->addWidget(label);return label;
}
struct SetupResult {
    enum Kind {Search,Account,Pair} kind{};
    QList<remote::DiscoveredConsole> consoles;QByteArray account;QUuid pairing;QString error;
};
}
struct ConnectionDialog::Impl {
    ConnectionDialog& dialog;
    QString directory,state;
    QComboBox *transport{},*saved{},*discovered{};
    QWidget *titan{},*remotePanel{},*setup{};
    QTabWidget* steps{};
    QLineEdit *address{},*account{},*callback{},*pin{};
    QCheckBox *automatic{},*connectNow{};
    QLabel *status{},*testStatus{};
    QPushButton *testStart{},*testStop{},*save{};
    QFutureWatcher<SetupResult> watcher;
    std::shared_ptr<std::atomic_bool> cancel;
    remote::Bridge testBridge;
    QTimer testTimer;QElapsedTimer testElapsed;
    bool busy{},closing{},testing{};

    Impl(ConnectionDialog& owner,bool selected,remote::Configuration config,QString path):dialog(owner),directory(std::move(path)) {
        if(directory.isEmpty())directory=QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)+"/ApolloNativeRemotePlay/pairings";
        dialog.setWindowTitle("Apollo connection setup");dialog.setObjectName("connectionSetup");dialog.resize(670,740);dialog.setMinimumWidth(600);
        dialog.setStyleSheet("QWidget#remoteSetupContent { background: #2b2d32; } QGroupBox { border: 1px solid #42454e; border-radius: 4px; margin-top: 8px; padding-top: 9px; } QGroupBox::title { subcontrol-origin: margin; left: 8px; }");
        auto* root=new QVBoxLayout(&dialog);
        note("Choose how you connect",root)->setProperty("role","heading");
        transport=new QComboBox;transport->setObjectName("connectionTransport");transport->addItems({"Titan Two","PS5 Remote Play"});transport->setCurrentIndex(selected?1:0);root->addWidget(transport);
        titan=new QWidget;auto* titanLayout=new QVBoxLayout(titan);titanLayout->setContentsMargins(0,4,0,4);
        note("Connect Titan PROG to this PC and Titan OUTPUT to your console. Use Apollo's memory slots to install or select the receiver for your script.",titanLayout);root->addWidget(titan);
        auto* scroll=new QScrollArea;scroll->setWidgetResizable(true);scroll->setFrameShape(QFrame::NoFrame);root->addWidget(scroll,1);remotePanel=scroll;
        auto* content=new QWidget;content->setObjectName("remoteSetupContent");scroll->setWidget(content);auto* layout=new QVBoxLayout(content);layout->setContentsMargins(9,8,9,8);
        note("PS5 Remote Play",layout)->setProperty("role","heading");
        note("Keep the PS5 awake on this PC's network. Connect a standard DualSense directly to the PC by USB. Close Sony Remote Play and Chiaki sessions. Watch your TV or capture-card view.",layout);
        auto* form=new QFormLayout;saved=new QComboBox;saved->setObjectName("savedPs5");form->addRow("Saved PS5",saved);layout->addLayout(form);
        loadSaved(config.pairingId);
        automatic=new QCheckBox("Reconnect this PS5 when Apollo opens");automatic->setObjectName("remoteAutoConnect");automatic->setChecked(config.autoConnect);layout->addWidget(automatic);
        note("Pairing stays encrypted for this Windows user. Reconnecting never enables a script.",layout)->setProperty("role","hint");
        auto* add=new QPushButton("Set up another PS5");add->setObjectName("setupAnotherPs5");layout->addWidget(add);
        setup=new QWidget;auto* setupLayout=new QVBoxLayout(setup);setupLayout->setContentsMargins(0,0,0,0);
        steps=new QTabWidget;steps->setObjectName("remoteSetupSteps");setupLayout->addWidget(steps);layout->addWidget(setup);
        auto* findPage=new QWidget;auto* find=new QVBoxLayout(findPage);steps->addTab(findPage,"1. Find PS5");
        note("On your PS5: Settings > System > Remote Play > Enable Remote Play. Leave it awake, then search below.",find);
        auto* search=new QPushButton("Find my PS5");search->setObjectName("discoverPs5");find->addWidget(search);
        discovered=new QComboBox;discovered->setObjectName("discoveredPs5");discovered->addItem("Search to find consoles on this network");find->addWidget(discovered);
        address=new QLineEdit;address->setObjectName("ps5Address");address->setMaxLength(15);address->setPlaceholderText("Or enter the PS5 address, e.g. 192.168.1.50");find->addWidget(address);
        auto* nextAccount=new QPushButton("Continue to PlayStation account");find->addWidget(nextAccount);find->addStretch();
        auto* accountPage=new QWidget;auto* accountLayout=new QVBoxLayout(accountPage);steps->addTab(accountPage,"2. Account");
        note("Use the PlayStation account on your PS5. Sign in in your browser, then copy the final address after Sony finishes and paste it below. Apollo reads the account ID; it does not save your password or sign-in tokens.",accountLayout);
        auto* signIn=new QPushButton("Sign in with PlayStation");signIn->setObjectName("psnSignIn");accountLayout->addWidget(signIn);
        callback=new QLineEdit;callback->setObjectName("psnCallback");callback->setEchoMode(QLineEdit::Password);callback->setMaxLength(8192);callback->setPlaceholderText("Paste Sony's final browser address here");accountLayout->addWidget(callback);
        auto* verify=new QPushButton("Use this PlayStation account");verify->setObjectName("psnVerify");accountLayout->addWidget(verify);
        auto* advanced=new QGroupBox("Already know your account ID?");auto* advancedLayout=new QVBoxLayout(advanced);
        account=new QLineEdit;account->setObjectName("psnAccountId");account->setMaxLength(12);account->setPlaceholderText("12-character base64 account ID (not your email)");advancedLayout->addWidget(account);accountLayout->addWidget(advanced);
        auto* nextPair=new QPushButton("Continue to pairing");accountLayout->addWidget(nextPair);accountLayout->addStretch();
        auto* pairPage=new QWidget;auto* pairLayout=new QVBoxLayout(pairPage);steps->addTab(pairPage,"3. Pair");
        note("On your PS5, open Settings > System > Remote Play > Pair Device. Enter the eight-digit code shown on the TV. If it expired, open Pair Device again.",pairLayout);
        pin=new QLineEdit;pin->setObjectName("ps5PairingPin");pin->setMaxLength(8);pin->setEchoMode(QLineEdit::Password);pin->setValidator(new QRegularExpressionValidator(QRegularExpression("[0-9]{8}"),pin));pin->setPlaceholderText("Eight-digit pairing code");pairLayout->addWidget(pin);
        auto* showPin=new QCheckBox("Show code");pairLayout->addWidget(showPin);
        auto* pair=new QPushButton("Pair and remember this PS5");pair->setObjectName("pairPs5");pairLayout->addWidget(pair);pairLayout->addStretch();
        auto* testPage=new QWidget;auto* testLayout=new QVBoxLayout(testPage);steps->addTab(testPage,"4. Controller");
        note("Leave the PS5 at its home screen. Start the test, release all controls, then press D-pad left/right and watch the TV. Your physical inputs reach the PS5; all scripts stay off. The test stops after two minutes.",testLayout);
        testStart=new QPushButton("Start controller test");testStart->setObjectName("startRemoteControllerTest");testStop=new QPushButton("Stop controller test");testStop->setEnabled(false);
        testLayout->addWidget(testStart);testLayout->addWidget(testStop);
        testStatus=note("Controller test has not started.",testLayout);testStatus->setObjectName("remoteControllerTestStatus");
        auto* done=new QPushButton("The PS5 responded — finish setup");testLayout->addWidget(done);testLayout->addStretch();
        note("Preview supports wired DualSense buttons, sticks and triggers. Motion, touch gestures, rumble and adaptive triggers are not available yet. Remote Play timing is saved separately from Titan timing.",layout)->setProperty("role","hint");
        setup->setVisible(saved->currentData().toUuid().isNull());
        auto* testSaved=new QPushButton("Test saved PS5 and controller");testSaved->setObjectName("testSavedPs5");layout->addWidget(testSaved);layout->addStretch();
        status=note("Changing connection setup stops running scripts. Start them again when you are ready.",root);status->setObjectName("connectionSetupStatus");
        connectNow=new QCheckBox("Connect after saving");connectNow->setObjectName("connectAfterSetup");root->addWidget(connectNow);
        auto* buttons=new QDialogButtonBox(QDialogButtonBox::Save|QDialogButtonBox::Cancel);save=buttons->button(QDialogButtonBox::Save);save->setObjectName("saveConnectionSetup");root->addWidget(buttons);
        QObject::connect(buttons,&QDialogButtonBox::rejected,&dialog,&ConnectionDialog::reject);
        QObject::connect(buttons,&QDialogButtonBox::accepted,&dialog,[this]{
            if(busy)return;
            if(dialog.remoteSelected()&&dialog.configuration().pairingId.isNull()){status->setText("Pair your PS5 first, or select a saved console.");setup->show();return;}
            stopTest();dialog.accept();
        });
        QObject::connect(transport,&QComboBox::currentIndexChanged,&dialog,[this]{stopTest();showTransport();});showTransport();
        QObject::connect(add,&QPushButton::clicked,&dialog,[this]{stopTest();setup->show();steps->setCurrentIndex(0);});
        QObject::connect(testSaved,&QPushButton::clicked,&dialog,[this]{setup->show();steps->setCurrentIndex(3);});
        QObject::connect(saved,&QComboBox::currentIndexChanged,&dialog,[this]{stopTest();});
        QObject::connect(search,&QPushButton::clicked,&dialog,[this]{
            startJob("Searching this network for PS5 consoles…",[c=prepare()]{SetupResult r;r.kind=SetupResult::Search;r.consoles=remote::discoverConsoles(*c,r.error);return r;});
        });
        QObject::connect(discovered,&QComboBox::currentIndexChanged,&dialog,[this]{const auto ip=discovered->currentData().toString();if(!ip.isEmpty())address->setText(ip);});
        QObject::connect(nextAccount,&QPushButton::clicked,&dialog,[this]{
            if(!remote::privateConsoleAddress(QHostAddress(address->text().trimmed()))){status->setText("Select a PS5 or enter its private local IPv4 address.");return;}steps->setCurrentIndex(1);
        });
        QObject::connect(signIn,&QPushButton::clicked,&dialog,[this]{
            stopTest();
            state=QUuid::createUuid().toString(QUuid::WithoutBraces);callback->clear();
            status->setText(QDesktopServices::openUrl(remote::psnAuthorizationUrl(state))?"Finish PlayStation sign-in in your browser, then paste the final address here.":"Could not open your browser. Check the default browser and try again.");
        });
        QObject::connect(verify,&QPushButton::clicked,&dialog,[this]{
            QString error;auto code=remote::psnAuthorizationCode(callback->text().trimmed(),state,error);callback->clear();
            if(!code){status->setText(error);return;}state.clear();
            startJob("Verifying your PlayStation account…",[code=std::move(*code),c=prepare()]() mutable {SetupResult r;r.kind=SetupResult::Account;auto id=remote::psnAccountFromCode(std::move(code),*c,r.error);if(id)r.account=*id;return r;});
        });
        QObject::connect(nextPair,&QPushButton::clicked,&dialog,[this]{if(validAccount().isEmpty()){status->setText("Sign in with PlayStation or enter a valid base64 account ID first.");return;}steps->setCurrentIndex(2);});
        QObject::connect(showPin,&QCheckBox::toggled,&dialog,[this](bool visible){pin->setEchoMode(visible?QLineEdit::Normal:QLineEdit::Password);});
        QObject::connect(steps,&QTabWidget::currentChanged,&dialog,[this](int page){if(page!=3)stopTest();});
        QObject::connect(pair,&QPushButton::clicked,&dialog,[this]{
            auto id=validAccount();const QHostAddress console(address->text().trimmed());
            if(id.isEmpty()||!remote::privateConsoleAddress(console)||!pin->hasAcceptableInput()){status->setText("Choose a valid PS5 address, PlayStation account and fresh eight-digit code first.");return;}
            remote::PairingInput input{console,id,pin->text()};pin->clear();
            startJob("Pairing with the PS5…",[input=std::move(input),c=prepare(),path=directory]() mutable {
                SetupResult r;r.kind=SetupResult::Pair;auto credentials=remote::registerConsole(input,*c,r.error);input.pin.fill(QChar('\0'));input.pin.clear();
                if(!credentials)return r;
                if(*c){r.error="Pairing canceled. No local pairing was saved.";return r;}
                auto record=remote::encodeCredentials(*credentials);const auto key=QUuid::createUuid();
                if(remote::CredentialStore(path).save(key,record,r.error))r.pairing=key;
                record.fill('\0');return r;
            });
        });
        QObject::connect(testStart,&QPushButton::clicked,&dialog,[this]{
            if(dialog.configuration().pairingId.isNull()){status->setText("Save a PS5 pairing before starting the controller test.");return;}
            testBridge.setProfile(remote::Profile::None);testBridge.connect(dialog.configuration());testing=true;testElapsed.start();testTimer.start(100);testStart->setEnabled(false);testStop->setEnabled(true);saved->setEnabled(false);testStatus->setText("Connecting to your saved PS5. Scripts are off.");
        });
        QObject::connect(testStop,&QPushButton::clicked,&dialog,[this]{stopTest();});
        QObject::connect(done,&QPushButton::clicked,&dialog,[this]{
            if(!testing||!testBridge.status().hasControllerData){status->setText("Start the controller test and confirm the PS5 responds before marking it complete.");return;}
            stopTest();testStatus->setText("You confirmed the PS5 responded. Test stopped; scripts remain off.");status->setText("Ready to save. Connect your PS5, then choose a script in the main window.");
        });
        QObject::connect(&testTimer,&QTimer::timeout,&dialog,[this]{
            if(testElapsed.elapsed()>=120000){stopTest();testStatus->setText("Controller test finished after two minutes.");return;}
            const auto s=testBridge.status();testStatus->setText(s.hasControllerData?"Controller forwarding is active. Press D-pad left/right and check the PS5. Scripts are off.":s.detail);
            if(!s.receiverActive){stopTest();testStatus->setText(s.detail);}
        });
        QObject::connect(&watcher,&QFutureWatcher<SetupResult>::finished,&dialog,[this]{
            const auto result=watcher.result();busy=false;remotePanel->setEnabled(true);transport->setEnabled(true);save->setEnabled(true);
            if(closing){dialog.QDialog::reject();return;}
            if(!result.error.isEmpty()){status->setText(result.error);return;}
            if(result.kind==SetupResult::Search){discovered->clear();for(const auto& console:result.consoles)discovered->addItem(QString("%1 · %2%3").arg(console.name,console.address.toString(),console.power==remote::ConsolePower::Standby?" · Rest mode — wake first":""),console.address.toString());status->setText("Select your PS5, then continue to account setup.");}
            else if(result.kind==SetupResult::Account){account->setText(QString::fromLatin1(result.account.toBase64()));steps->setCurrentIndex(2);status->setText("PlayStation account ID received. Enter the Pair Device code from your PS5.");}
            else {loadSaved(result.pairing);steps->setCurrentIndex(3);status->setText("Pairing saved securely. Test your controller next; future connections reuse this pairing.");}
        });
    }
    std::shared_ptr<std::atomic_bool> prepare(){cancel=std::make_shared<std::atomic_bool>(false);return cancel;}
    template<class F> void startJob(const QString& text,F task){
        stopTest();busy=true;status->setText(text);remotePanel->setEnabled(false);transport->setEnabled(false);save->setEnabled(false);watcher.setFuture(QtConcurrent::run(std::move(task)));
    }
    QByteArray validAccount() const {const auto encoded=account->text().trimmed().toLatin1();const auto decoded=QByteArray::fromBase64Encoding(encoded,QByteArray::AbortOnBase64DecodingErrors);return decoded&&decoded.decoded.size()==8&&decoded.decoded.toBase64()==encoded?decoded.decoded:QByteArray{};}
    void showTransport(){const bool remote=transport->currentIndex()==1;titan->setVisible(!remote);remotePanel->setVisible(remote);}
    void stopTest(){testTimer.stop();if(testing)testBridge.disconnect();testing=false;if(testStart)testStart->setEnabled(true);if(testStop)testStop->setEnabled(false);if(saved)saved->setEnabled(true);if(testStatus)testStatus->setText("Controller test stopped. Scripts are off.");}
    void loadSaved(QUuid selected){
        saved->clear();int loaded=0;
        for(const auto& file:QDir(directory).entryList({"*.dpapi"},QDir::Files|QDir::NoSymLinks,QDir::Time)) {
            if(loaded>=32)break;const QUuid id(file.chopped(6));if(id.isNull())continue;QByteArray bytes;QString error;
            if(!remote::CredentialStore(directory).load(id,bytes,error))continue;
            auto c=remote::decodeCredentials(bytes);bytes.fill('\0');if(!c)continue;
            saved->addItem(QString("%1 · %2").arg(c->nickname.isEmpty()?"PS5":c->nickname.left(80),c->console.toString()),id);
            if(id==selected)saved->setCurrentIndex(loaded);++loaded;
        }
        if(!loaded)saved->addItem("No PS5 paired yet",QUuid{});
    }
};
ConnectionDialog::ConnectionDialog(bool remote,const remote::Configuration& config,QWidget* parent,QString path):QDialog(parent),impl_(std::make_unique<Impl>(*this,remote,config,std::move(path))) {}
ConnectionDialog::~ConnectionDialog(){if(impl_->cancel)*impl_->cancel=true;impl_->watcher.waitForFinished();impl_->stopTest();}
bool ConnectionDialog::remoteSelected() const{return impl_->transport->currentIndex()==1;}
remote::Configuration ConnectionDialog::configuration() const{return {impl_->saved->currentData().toUuid(),impl_->automatic->isChecked()};}
bool ConnectionDialog::connectRequested() const{return impl_->connectNow->isChecked();}
void ConnectionDialog::reject(){
    impl_->stopTest();impl_->callback->clear();impl_->pin->clear();
    if(impl_->busy){*impl_->cancel=true;impl_->closing=true;impl_->status->setText("Canceling setup…");return;}
    QDialog::reject();
}
}
