#include "input.h"
#include "player.h"
#include "psn_browser.h"
#include "remote/control.h"
#include "remote/credential_store.h"
#include "remote/discovery.h"
#include "remote/psn_account.h"
#include <QApplication>
#include <QCloseEvent>
#include <QDesktopServices>
#include <QDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QRegularExpressionValidator>
#include <QSettings>
#include <QShortcut>
#include <QSlider>
#include <QStandardPaths>
#include <QTimer>
#include <QVBoxLayout>
#include <SDL3/SDL.h>
#include <IOKit/pwr_mgt/IOPMLib.h>
#include <thread>
#include <functional>

using namespace apollo::remote;
namespace {
QString storeScope(){return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);}
QLabel* label(const QString& text,const QString& style={}){
    auto* v=new QLabel(text);v->setWordWrap(true);v->setTextFormat(Qt::PlainText);v->setStyleSheet(style);return v;
}
class PairDialog final:public QDialog {
    QLineEdit *address_,*callback_,*account_,*pin_;
    QPushButton *discover_,*signIn_,*external_,*verify_,*pair_;
    QLabel *status_;QString state_;QByteArray accountId_;
    PsnBrowser browser_;
    std::atomic_bool cancel_{};std::thread worker_;
    bool busy_{};
    void busy(bool value){
        busy_=value;
        for(auto* w:QList<QWidget*>{address_,callback_,account_,pin_,discover_,signIn_,external_,verify_,pair_})w->setEnabled(!value);
    }
    template<class Work> void run(const QString& status,Work work){
        if(busy_)return;if(worker_.joinable())worker_.join();cancel_=false;busy(true);status_->setText(status);
        worker_=std::thread([this,work=std::move(work)]()mutable{
            auto done=work();
            QMetaObject::invokeMethod(this,[this,done=std::move(done)]()mutable{
                if(worker_.joinable())worker_.join();busy(false);if(!cancel_)done();
            },Qt::QueuedConnection);
        });
    }
    void verifyCallback(QString callback){
        QString error;auto code=psnAuthorizationCode(callback,state_,error);callback.fill(QChar('\0'));callback_->clear();
        if(!code){status_->setText(error);return;}
        run("Verifying your PlayStation account…",[this,code=std::move(*code)]()mutable{
            QString error;auto id=psnAccountFromCode(std::move(code),cancel_,error);
            return [this,id,error]{if(id){accountId_=*id;account_->clear();signIn_->setText("✓ PlayStation account verified");status_->setText("Signed in. Enter the code from PS5 → Remote Play → Pair Device.");}else status_->setText(error);};
        });
    }
public:
    std::optional<PairingCredentials> credentials;
    explicit PairDialog(const QString& address,QWidget* parent):QDialog(parent){
        setWindowTitle("Pair your PS5 · Apollo");setMinimumSize(560,640);resize(560,640);
        auto* layout=new QVBoxLayout(this);layout->setContentsMargins(28,24,28,24);layout->setSpacing(14);
        layout->addWidget(label("Pair your PS5","font-size:25px;font-weight:600;color:#faf9ff"));
        layout->addWidget(label("Keep your Mac and PS5 on the same home network. On PS5, enable Settings → System → Remote Play.","color:#aaa9b9"));
        auto* form=new QFormLayout;form->setSpacing(12);
        auto* network=new QHBoxLayout;address_=new QLineEdit(address);address_->setPlaceholderText("PS5 IP address");address_->setAccessibleName("PS5 IP address");
        discover_=new QPushButton("Find PS5");network->addWidget(address_);network->addWidget(discover_);form->addRow("Console",network);
        signIn_=new QPushButton("Sign in with PlayStation");form->addRow("Account",signIn_);
        layout->addLayout(form);
        layout->addWidget(label("Sign in in the PlayStation window. Apollo will finish sign-in automatically when you return.","color:#aaa9b9;font-size:12px"));
        auto* advancedToggle=new QPushButton("Having trouble? Use an external browser or account ID");advancedToggle->setCheckable(true);layout->addWidget(advancedToggle);
        auto* advanced=new QWidget;auto* advancedLayout=new QVBoxLayout(advanced);advancedLayout->setContentsMargins(0,0,0,0);
        external_=new QPushButton("Open sign-in in my browser");advancedLayout->addWidget(external_);
        advancedLayout->addWidget(label("For an external browser, paste the final PlayStation address below and choose Finish sign-in.","color:#aaa9b9;font-size:12px"));
        auto* verifyRow=new QHBoxLayout;callback_=new QLineEdit;callback_->setEchoMode(QLineEdit::Password);callback_->setMaxLength(8192);callback_->setPlaceholderText("Final PlayStation redirect address");callback_->setAccessibleName("PlayStation redirect address");
        verify_=new QPushButton("Finish sign-in");verifyRow->addWidget(callback_);verifyRow->addWidget(verify_);advancedLayout->addLayout(verifyRow);
        account_=new QLineEdit;account_->setEchoMode(QLineEdit::Password);account_->setMaxLength(12);account_->setPlaceholderText("Optional: existing PSN account ID (base64)");account_->setAccessibleName("Existing PSN account ID");advancedLayout->addWidget(account_);layout->addWidget(advanced);advanced->hide();
        connect(advancedToggle,&QPushButton::toggled,advanced,&QWidget::setVisible);
        layout->addWidget(label("On your PS5, choose Remote Play → Pair Device. Enter the eight-digit code shown on the TV.","color:#aaa9b9"));
        pin_=new QLineEdit;pin_->setMaxLength(8);pin_->setEchoMode(QLineEdit::Password);pin_->setPlaceholderText("8-digit pairing code");pin_->setAccessibleName("PS5 pairing code");pin_->setValidator(new QRegularExpressionValidator(QRegularExpression("[0-9]{0,8}"),pin_));layout->addWidget(pin_);
        status_=label("Pairing is saved in your Mac login Keychain.","color:#bdb2f6");status_->setMinimumHeight(44);layout->addWidget(status_);
        auto* actions=new QHBoxLayout;auto* close=new QPushButton("Cancel");pair_=new QPushButton("Pair PS5");pair_->setObjectName("primary");actions->addStretch();actions->addWidget(close);actions->addWidget(pair_);layout->addLayout(actions);
        for(auto* widget:QList<QWidget*>{address_,discover_,signIn_,callback_,verify_,account_,pin_,pair_,close})widget->setMinimumHeight(38);
        connect(close,&QPushButton::clicked,this,&QDialog::reject);
        connect(discover_,&QPushButton::clicked,this,[this]{const auto address=QHostAddress(address_->text().trimmed());run("Looking for your PS5…",[this,address]{
            QString error;QList<DiscoveredConsole> consoles;
            if(privateConsoleAddress(address)){if(auto console=discoverConsole(address,error,3000))consoles.append(*console);}
            else consoles=discoverConsoles(cancel_,error,3000);
            return [this,consoles,error]{
                if(consoles.isEmpty())status_->setText(error.isEmpty()?"No PS5 found. Turn it on, or enter its IP from Settings → Network → Connection Status.":error);
                else {address_->setText(consoles.first().address.toString());status_->setText(QString("Found %1. %2").arg(consoles.first().name,consoles.first().power==ConsolePower::Standby?"Turn it on before pairing.":"Ready to pair."));}
            };});});
        connect(signIn_,&QPushButton::clicked,this,[this]{
            state_=QUuid::createUuid().toString(QUuid::WithoutBraces);accountId_.clear();callback_->clear();
            signIn_->setText("Sign in with PlayStation");busy(true);
            status_->setText("Finish signing in in the PlayStation window. Apollo will continue automatically.");
            if(!browser_.start(this,psnAuthorizationUrl(state_),[this](QString callback,QString error){busy(false);if(!error.isEmpty())status_->setText(error);else verifyCallback(std::move(callback));})){
                busy(false);status_->setText("Could not open the sign-in window. Use the external-browser option below.");
            }
        });
        connect(external_,&QPushButton::clicked,this,[this]{
            state_=QUuid::createUuid().toString(QUuid::WithoutBraces);accountId_.clear();callback_->clear();
            if(QDesktopServices::openUrl(psnAuthorizationUrl(state_)))status_->setText("After sign-in, paste the final browser address below and click Finish sign-in.");
            else status_->setText("Could not open your browser. Try again.");
        });
        connect(verify_,&QPushButton::clicked,this,[this]{verifyCallback(callback_->text());});
        connect(callback_,&QLineEdit::returnPressed,this,[this]{verifyCallback(callback_->text());});
        connect(pair_,&QPushButton::clicked,this,[this]{
            auto id=accountId_;
            if(!account_->text().trimmed().isEmpty()){
                const auto value=account_->text().trimmed().toLatin1();id=QByteArray::fromBase64(value,QByteArray::AbortOnBase64DecodingErrors);
                if(id.toBase64()!=value)id.clear();
            }
            const PairingInput input{QHostAddress(address_->text().trimmed()),id,pin_->text()};
            if(!privateConsoleAddress(input.console)||id.size()!=8||input.pin.size()!=8){status_->setText("Enter a local PS5 IP, verify your PlayStation account, and enter the eight-digit code.");return;}
            pin_->clear();run("Pairing with your PS5…",[this,input]{
                QString error;auto result=registerConsole(input,cancel_,error);
                return [this,result,error]{if(result){credentials=result;accept();}else status_->setText(error);};
            });
        });
    }
    ~PairDialog()override{browser_.cancel();cancel_=true;if(worker_.joinable())worker_.join();accountId_.fill('\0');}
    void reject()override{browser_.cancel();cancel_=true;QDialog::reject();}
};

class Canvas final:public QWidget {
    ScreenState& screen_;Input& input_;
public:
    QString title{"Your PS5. Anywhere at home."};
    QString subtitle{"Pair your console to start playing on your Mac."};
    Canvas(ScreenState& screen,Input& input):screen_(screen),input_(input){setFocusPolicy(Qt::StrongFocus);setMinimumSize(480,270);setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);setAccessibleName("PS5 video and controller input");}
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);p.fillRect(rect(),QColor("#090a10"));QImage frame;
        {std::lock_guard lock(screen_.mutex);frame=screen_.image;}
        if(!frame.isNull()){
            auto size=frame.size();size.scale(this->size(),Qt::KeepAspectRatio);
            p.drawImage(QRect(QPoint((width()-size.width())/2,(height()-size.height())/2),size),frame);return;
        }
        const QPixmap logo(":/branding/apollo-icon.png");const int y=height()/2-104;
        if(!logo.isNull())p.drawPixmap(QRect(width()/2-35,y,70,70),logo);
        auto font=p.font();font.setPointSize(22);font.setWeight(QFont::DemiBold);p.setFont(font);p.setPen(QColor("#eeeafa"));
        p.drawText(QRect(20,y+90,width()-40,46),Qt::AlignCenter,title);
        font.setPointSize(12);font.setWeight(QFont::Normal);p.setFont(font);p.setPen(QColor("#9391a7"));
        p.drawText(QRect(25,y+143,width()-50,70),Qt::AlignHCenter|Qt::AlignTop|Qt::TextWordWrap,subtitle);
    }
    void keyPressEvent(QKeyEvent* e)override{if(!e->isAutoRepeat())input_.key(e->key(),true);e->accept();}
    void keyReleaseEvent(QKeyEvent* e)override{if(!e->isAutoRepeat())input_.key(e->key(),false);e->accept();}
    void focusOutEvent(QFocusEvent* e)override{input_.releaseKeyboard();QWidget::focusOutEvent(e);}
    void mousePressEvent(QMouseEvent*)override{setFocus();}
};

class Window final:public QMainWindow {
    ScreenState screen_;Input input_;Canvas* canvas_;
    QLineEdit* address_;QPushButton *connect_,*pair_;QLabel *status_,*pad_,*stats_;
    std::atomic_bool cancel_{};std::thread worker_;bool running_{};quint64 lastFrames_{};
    IOPMAssertionID power_{};bool powerHeld_{};
    void power(bool enabled){
        if(enabled&&!powerHeld_)powerHeld_=IOPMAssertionCreateWithName(kIOPMAssertionTypePreventUserIdleDisplaySleep,kIOPMAssertionLevelOn,CFSTR("Apollo PS5 Remote Play"),&power_)==kIOReturnSuccess;
        if(!enabled&&powerHeld_){IOPMAssertionRelease(power_);powerHeld_=false;}
    }
    void start(){
        if(running_){cancel_=true;connect_->setEnabled(false);status_->setText("Releasing controls and disconnecting…");return;}
        QSettings settings;const QUuid id(settings.value("pairing/id").toString());
        QByteArray record;QString error;
        if(!CredentialStore(storeScope()).load(id,record,error)){status_->setText(error);return;}
        auto credentials=decodeCredentials(record);record.fill('\0');
        if(!credentials){status_->setText("Saved pairing is invalid. Pair your PS5 again.");return;}
        const QHostAddress host(address_->text().trimmed());
        if(!privateConsoleAddress(host)){status_->setText("Enter your PS5's local IP address.");return;}
        credentials->console=host;settings.setValue("pairing/address",host.toString());
        if(worker_.joinable())worker_.join();cancel_=false;running_=true;power(true);
        connect_->setText("Disconnect");pair_->setEnabled(false);address_->setEnabled(false);
        screen_.frames=0;screen_.audioFrames=0;screen_.lostFrames=0;lastFrames_=0;
        {std::lock_guard lock(screen_.mutex);screen_.image={};screen_.error.clear();}
        canvas_->title="Connecting to your PS5…";canvas_->subtitle="Keep the PS5 turned on and signed in.";canvas_->setFocus();
        worker_=std::thread([this,credentials=*credentials]{
            ControlProbeResult result;
            {
                Player player(screen_);PlaybackHooks hooks;
                hooks.controller=[this]{return input_.snapshot();};
                hooks.description=[&](const MediaDescription& d){player.configure(d);};
                hooks.video=[&](const QByteArray& data,int profile){player.video(data,profile);};
                hooks.audio=[&](const QByteArray& data){player.audio(data);};
                hooks.lostVideoFrame=[this]{++screen_.lostFrames;};
                result=probeControl(credentials,cancel_,[this](const QString& text){QMetaObject::invokeMethod(this,[this,text]{status_->setText(text);},Qt::QueuedConnection);},true,true,true,{},&hooks);
            }
            QMetaObject::invokeMethod(this,[this,result]{
                if(worker_.joinable())worker_.join();running_=false;power(false);connect_->setEnabled(true);connect_->setText("Connect");pair_->setEnabled(true);address_->setEnabled(true);
                status_->setText(cancel_?"Disconnected. Ready when you are.":result.error.isEmpty()?"The PS5 session ended.":result.error);
                {std::lock_guard lock(screen_.mutex);screen_.image={};}
                canvas_->title="Ready for another game?";canvas_->subtitle="Connect to your PS5 to continue.";input_.releaseKeyboard();canvas_->update();
            },Qt::QueuedConnection);
        });
    }
    void pair(){
        PairDialog dialog(address_->text(),this);
        if(dialog.exec()!=QDialog::Accepted||!dialog.credentials)return;
        QSettings settings;auto id=QUuid(settings.value("pairing/id").toString());if(id.isNull())id=QUuid::createUuid();
        auto data=encodeCredentials(*dialog.credentials);QString error;
        const bool saved=CredentialStore(storeScope()).save(id,data,error);data.fill('\0');
        if(!saved){status_->setText(error);return;}
        settings.setValue("pairing/id",id.toString(QUuid::WithoutBraces));settings.setValue("pairing/address",dialog.credentials->console.toString());
        address_->setText(dialog.credentials->console.toString());connect_->setEnabled(true);status_->setText("PS5 paired. Connect when you're ready.");
        canvas_->subtitle="Your PS5 is paired. Connect to start playing.";canvas_->update();
    }
public:
    Window(){
        setWindowTitle("Apollo Remote Play");resize(1100,760);setMinimumSize(760,570);
        auto* root=new QWidget;setCentralWidget(root);auto* layout=new QVBoxLayout(root);layout->setContentsMargins(24,20,24,18);layout->setSpacing(16);
        auto* header=new QHBoxLayout;auto* brand=label("APOLLO","font-size:21px;letter-spacing:4px;font-weight:700;color:#eee8ff");header->addWidget(brand);header->addWidget(label("REMOTE PLAY","font-size:10px;letter-spacing:2px;color:#8d879e"));header->addStretch();
        auto* fullscreen=new QPushButton("Full screen");header->addWidget(fullscreen);layout->addLayout(header);
        auto* row=new QHBoxLayout;address_=new QLineEdit(QSettings().value("pairing/address").toString());address_->setPlaceholderText("PS5 IP address");address_->setAccessibleName("PS5 IP address");address_->setMaximumWidth(210);
        pair_=new QPushButton("Pair PS5");connect_=new QPushButton("Connect");connect_->setObjectName("primary");connect_->setEnabled(!QSettings().value("pairing/id").toString().isEmpty());row->addWidget(label("PLAYSTATION 5","font-size:10px;letter-spacing:1px;color:#9b95ad"));row->addStretch();row->addWidget(address_);row->addWidget(pair_);row->addWidget(connect_);layout->addLayout(row);
        canvas_=new Canvas(screen_,input_);layout->addWidget(canvas_,1);
        auto* controls=new QHBoxLayout;pad_=label("Connect your controller over USB or Bluetooth","color:#a9a3b9;font-size:12px");controls->addWidget(pad_,1);
        controls->addWidget(label("Volume","font-size:12px;color:#a9a3b9"));auto* volume=new QSlider(Qt::Horizontal);volume->setRange(0,100);volume->setValue(70);volume->setFixedWidth(120);volume->setAccessibleName("Volume");controls->addWidget(volume);layout->addLayout(controls);
        status_=label("Pair your PS5 to get started.","color:#c5b6f5;font-size:12px");status_->setMinimumHeight(34);layout->addWidget(status_);
        auto* footer=new QHBoxLayout;auto* format=label("720p · 60 fps   |   Same home network","font-size:11px;color:#797589");format->setWordWrap(false);footer->addWidget(format);footer->addStretch();stats_=label("","font-size:11px;color:#797589");footer->addWidget(stats_);layout->addLayout(footer);
        connect(pair_,&QPushButton::clicked,this,[this]{pair();});connect(connect_,&QPushButton::clicked,this,[this]{start();});
        connect(volume,&QSlider::valueChanged,this,[this](int value){screen_.volume=float(value)/100;});
        const auto toggle=[this]{if(isFullScreen())showNormal();else showFullScreen();canvas_->setFocus();};
        connect(fullscreen,&QPushButton::clicked,this,toggle);auto* shortcut=new QShortcut(QKeySequence("Ctrl+Meta+F"),this);connect(shortcut,&QShortcut::activated,this,toggle);
        auto* escape=new QShortcut(QKeySequence(Qt::Key_Escape),this);connect(escape,&QShortcut::activated,this,[this]{if(isFullScreen())showNormal();});
        auto* poll=new QTimer(this);poll->setTimerType(Qt::PreciseTimer);poll->setInterval(8);connect(poll,&QTimer::timeout,this,[this]{input_.poll(running_&&isActiveWindow()&&canvas_->hasFocus());});poll->start();
        auto* draw=new QTimer(this);draw->setTimerType(Qt::PreciseTimer);draw->setInterval(16);connect(draw,&QTimer::timeout,this,[this]{canvas_->update();});draw->start();
        auto* info=new QTimer(this);info->setInterval(1000);connect(info,&QTimer::timeout,this,[this]{
            pad_->setText(input_.name()+ (running_&&!canvas_->hasFocus()?" · Click video to enable input":""));
            const auto frames=screen_.frames.load();stats_->setText(running_?QString("%1 fps · %2 dropped frames").arg(frames-lastFrames_).arg(screen_.lostFrames.load()):QString{});lastFrames_=frames;
            QString error;{std::lock_guard lock(screen_.mutex);error=screen_.error;}
            if(running_&&!error.isEmpty())status_->setText(error);
        });info->start();
        if(connect_->isEnabled()){status_->setText("Your PS5 is paired. Turn it on and connect.");canvas_->subtitle="Connect your controller, then connect to your PS5.";}
    }
    ~Window()override{cancel_=true;if(worker_.joinable())worker_.join();power(false);}
    void closeEvent(QCloseEvent* e)override{cancel_=true;input_.releaseKeyboard();QMainWindow::closeEvent(e);}
};
}

int main(int argc,char** argv){
    QApplication app(argc,argv);app.setOrganizationName("Apollo");app.setApplicationName("Apollo Remote Play");app.setApplicationVersion("0.1.2");
    app.setWindowIcon(QIcon(":/branding/apollo-icon.png"));
    app.setStyle("Fusion");app.setStyleSheet(
        "QWidget{background:#12121b;color:#e4dfee;font-family:'.AppleSystemUIFont';font-size:13px}"
        "QLineEdit{background:#1e1c29;border:1px solid #373143;border-radius:6px;padding:9px;selection-background-color:#7754c7}"
        "QPushButton{background:#252131;border:1px solid #40364e;border-radius:6px;padding:9px 16px}"
        "QPushButton:hover{background:#332a44}QPushButton:pressed{background:#46365e}"
        "QPushButton#primary{background:#8053d5;border-color:#a779f0;color:white;font-weight:600}"
        "QPushButton:disabled,QLineEdit:disabled{color:#665e75;border-color:#2c2636}"
        "QSlider::groove:horizontal{height:4px;background:#3c344b;border-radius:2px}"
        "QSlider::handle:horizontal{width:13px;margin:-5px 0;background:#bd9bff;border-radius:6px}");
    if(!SDL_Init(SDL_INIT_AUDIO|SDL_INIT_GAMEPAD)){QMessageBox::critical(nullptr,"Apollo",QString("Controller/audio initialization failed: %1").arg(SDL_GetError()));return 1;}
    int result;{Window window;window.show();if(app.arguments().contains("--smoke-test"))QTimer::singleShot(1800,&app,&QApplication::quit);result=app.exec();}SDL_Quit();return result;
}
