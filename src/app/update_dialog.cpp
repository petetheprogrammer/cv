#include "update_dialog.h"
#include <QLabel>
#include <QPushButton>
#include <QProgressBar>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QTimer>
#include <QApplication>
namespace apollo::app {
UpdateDialog::UpdateDialog(updates::Controller& c,QWidget* parent,Mode mode):QDialog(parent),controller_(c),mode_(mode){
    setObjectName("apolloUpdates");setWindowTitle("Apollo updates");setMinimumWidth(420);resize(460,270);
    auto* layout=new QVBoxLayout(this);layout->setSpacing(14);layout->setContentsMargins(24,24,24,24);
    auto* heading=new QLabel("Apollo updates");auto font=heading->font();font.setPointSize(17);font.setBold(true);heading->setFont(font);layout->addWidget(heading);
    layout->addWidget(new QLabel("Installed version "+c.currentVersion()));
    status_=new QLabel;notes_=new QLabel;blocked_=new QLabel;
    for(auto* label:{status_,notes_,blocked_}){label->setTextFormat(Qt::PlainText);label->setWordWrap(true);layout->addWidget(label);}
    status_->setObjectName("updateStatus");notes_->setObjectName("updateNotes");blocked_->setObjectName("updateBlockReason");
    progress_=new QProgressBar;progress_->setObjectName("updateProgress");layout->addWidget(progress_);
    auto* row=new QHBoxLayout;row->addStretch();cancel_=new QPushButton("Later");primary_=new QPushButton("Check for updates");
    primary_->setObjectName("updatePrimary");cancel_->setObjectName("updateLater");row->addWidget(cancel_);row->addWidget(primary_);layout->addLayout(row);
    primary_->setDefault(true);cancel_->setAutoDefault(false);
    connect(cancel_,&QPushButton::clicked,this,[this]{reject();});
    connect(primary_,&QPushButton::clicked,this,[this]{using S=updates::Controller::State;
        if(controller_.state()==S::Ready){if(controller_.restartRequested)controller_.restartRequested();}
        else if(controller_.state()==S::SignInRequired)controller_.signIn();
        else if(controller_.state()==S::Available)controller_.download();else controller_.check();
    });
    connect(&c,&updates::Controller::changed,this,[this]{refresh();});
    auto* timer=new QTimer(this);timer->setInterval(500);connect(timer,&QTimer::timeout,this,[this]{if(isVisible())refresh();});timer->start();refresh();
}
void UpdateDialog::openUpdates(){show();raise();activateWindow();if(controller_.state()==updates::Controller::State::Idle)controller_.check();}
bool UpdateDialog::runStartupCheck(){
    Q_ASSERT(mode_==Mode::Startup);
    const bool quitOnClose=QApplication::quitOnLastWindowClosed();
    QApplication::setQuitOnLastWindowClosed(false);
    QTimer::singleShot(0,this,[this]{if(closing_)return;started_=true;controller_.check();refresh();});
    const bool allowed=exec()==QDialog::Accepted;
    QApplication::setQuitOnLastWindowClosed(quitOnClose);
    return allowed;
}
void UpdateDialog::reject(){
    if(mode_==Mode::Startup){
        if(controller_.state()==updates::Controller::State::Applying)return;
        closing_=true;
    }
    controller_.cancel();QDialog::reject();
}
void UpdateDialog::refresh(){
    using S=updates::Controller::State;const auto s=controller_.state();status_->setText(controller_.message());
    QStringList bullets;for(const auto& note:controller_.release().notes)bullets<<QString("• %1").arg(note);notes_->setText(bullets.join("\n"));notes_->setVisible(!bullets.isEmpty());
    const auto reason=s==S::Ready&&controller_.restartBlockReason?controller_.restartBlockReason():QString{};blocked_->setText(reason);blocked_->setVisible(!reason.isEmpty());
    const bool busy=s==S::SigningIn||s==S::Checking||s==S::Downloading||s==S::Verifying||s==S::Applying;
    progress_->setVisible(busy);progress_->setRange(0,s==S::Downloading?100:0);progress_->setValue(controller_.progress());
    primary_->setText(s==S::SignInRequired?"Sign in for private updates":s==S::Ready?"Restart to update":s==S::Available?"Download update":s==S::Error?"Try again":"Check for updates");
    primary_->setEnabled(controller_.configured()&&!busy&&reason.isEmpty());
    cancel_->setText(s==S::SigningIn||s==S::Downloading||s==S::Checking?"Cancel":"Later");cancel_->setEnabled(s!=S::Applying);
    if(mode_!=Mode::Startup)return;
    cancel_->setText("Exit");
    primary_->setText(s==S::Available?"Update":s==S::SignInRequired?"Sign in for private updates":busy?"Updating…":"Try again");
    if(s==S::Checking)primary_->setText("Checking…");
    if(s==S::Available)status_->setText(QString("Apollo %1 is available. Update to continue.").arg(controller_.release().version));
    if(s==S::Downloading)status_->setText("Downloading the update. Apollo will restart when it is ready.");
    if(controller_.updateRequired()&&(s==S::Error||s==S::SignInRequired)){
        const auto version=controller_.requiredVersion();
        blocked_->setText(version.isEmpty()?"An update was previously confirmed. Reconnect and try again to continue.":
            QString("Apollo %1 is required before you can continue. Reconnect and try again.").arg(version));
        blocked_->show();
    }
    if(!started_||closing_)return;
    if((s==S::Idle||s==S::Error||s==S::SignInRequired)&&!controller_.updateRequired()){
        closing_=true;QDialog::accept();return;
    }
    if(s==S::Ready&&!applyQueued_){
        applyQueued_=true;
        QTimer::singleShot(0,this,[this]{
            applyQueued_=false;if(closing_)return;
            if(controller_.apply()){closing_=true;QDialog::done(QDialog::Rejected);}
        });
    }
}
}
