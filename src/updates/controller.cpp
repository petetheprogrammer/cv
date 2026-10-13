#include "controller.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QNetworkReply>
#include <QStorageInfo>
#include <QtConcurrent>
namespace apollo::updates {
Config productionConfig(const QString& dir) {
    return {QUrl(QStringLiteral(APOLLO_UPDATE_URL)),QByteArray::fromBase64(APOLLO_UPDATE_SPKI),
        QStringLiteral(APOLLO_VERSION),QStringLiteral(APOLLO_UPDATE_CHANNEL),QCoreApplication::applicationDirPath(),dir,false,
        {QStringLiteral(APOLLO_UPDATE_ACCESS_TEAM),QStringLiteral(APOLLO_UPDATE_ACCESS_AUD)}};
}
Controller::Controller(Config config,QObject* parent):QObject(parent),config_(std::move(config)),
    settings_(config_.dataDirectory+"/updates.ini",QSettings::IniFormat) {
    restoreRequirement();
    if(accessRequired()) {
        access_=std::make_unique<AccessSession>(config_.manifestUrl,config_.access,config_.binaryDirectory+"/cloudflared-access.exe");
        connect(access_.get(),&AccessSession::finished,this,[this](bool success){
            if(state_!=State::SigningIn)return;
            if(!success){setState(State::SignInRequired,"Update sign-in was cancelled, timed out or unavailable. Your installed version has not changed.");return;}
            setState(State::Idle,"Signed in to private updates.");check();
        });
    }
    message_=configured()?"Check for the latest Apollo release.":"Updates are not connected to a release server yet. This local build stays usable as usual.";
    connect(&verification_,&QFutureWatcher<QString>::finished,this,[this]{
        const auto error=verification_.result();
        if(!error.isEmpty()){installer_.reset();fail(error);return;}
        setState(State::Ready,"Ready. Restart Apollo to install this update. Your settings, models and projects stay in place.");
    });
    connect(&reuse_,&QFutureWatcher<ReuseResult>::finished,this,[this]{
        reusePending_=false;
        if(reuseGeneration_!=generation_||state_!=State::Downloading){emit changed();return;}
        if(reuse_.result().status==ReuseResult::Ready)verifyDownload();
        else if(reuse_.result().status==ReuseResult::Fallback)fullDownload();
    });
}
Controller::~Controller(){
    ++generation_;if(reply_){reply_->disconnect(this);reply_->abort();}
    if(reuseCancelled_)*reuseCancelled_=true;
    reuse_.waitForFinished(); // worker owns its temporary file until completion
    verification_.waitForFinished();installer_.reset(); // unlock before temporary cache cleanup
}
bool Controller::configured() const {
    const auto& u=config_.manifestUrl;
    return config_.spki.size()==91&&u.isValid()&&u.userInfo().isEmpty()&&!u.hasFragment()&&
        ((u.scheme()=="https"&&!u.host().isEmpty())||(config_.localTest&&u.isLocalFile()&&u.host().isEmpty())) &&
        (!accessRequired() || ((config_.channel=="staging"||config_.localTest)&&validAccessSettings(u,config_.access)));
}
bool Controller::accessRequired() const{return !config_.access.team.isEmpty()||!config_.access.audience.isEmpty();}
void Controller::signIn(){
    if(!configured()||!access_||access_->busy()||state_!=State::SignInRequired)return;
    setState(State::SigningIn,"Complete private-update sign-in in your browser. Do not paste login codes or tokens into Apollo.");access_->start();
}
bool Controller::authorize(QNetworkRequest& request){
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute,QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute,QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::AuthenticationReuseAttribute,QNetworkRequest::Manual);
    if(!access_)return true;
    if(!sameUpdateOrigin(config_.manifestUrl,request.url())){fail("Private update downloads must remain on the configured HTTPS origin.");return false;}
    const auto token=access_->headerFor(request.url());
    if(token.isEmpty()){setState(State::SignInRequired,"Sign in to the owner-only private update server to continue.");return false;}
    request.setRawHeader("cf-access-token",token);return true;
}
Trust Controller::trust() const {
    return {config_.spki,config_.channel,settings_.value("sequence",0).toLongLong(),
        QByteArray::fromHex(settings_.value("digest").toByteArray()),settings_.value("lastUtc",0).toLongLong(),config_.localTest};
}
void Controller::restoreRequirement(){
    if(!settings_.contains("confirmedManifest")&&!settings_.contains("confirmedUtc"))return;
    // Revalidate the historical observation, not permission to install today.
    // Expiry must not erase a requirement during an outage. Downloads and apply
    // still require a fresh manifest verified against the actual current time.
    updateRequired_=true; // damaged/incomplete saved state needs a fresh check
    auto savedTrust=trust();const auto confirmed=settings_.value("confirmedUtc",0).toLongLong();
    if(confirmed<=0||confirmed>savedTrust.lastUtc)return;
    savedTrust.lastUtc=confirmed;
    Release saved;QString error;
    if(!acceptRelease(settings_.value("confirmedManifest").toByteArray(),savedTrust,confirmed,saved,error)||
       saved.sequence!=savedTrust.sequence||saved.digest!=savedTrust.digest)return;
    updateRequired_=newerVersion(saved.version,config_.version);
    if(updateRequired_)requiredVersion_=saved.version;
}
void Controller::setState(State state,QString message){state_=state;message_=std::move(message);emit changed();}
void Controller::fail(QString error){file_.reset();setState(State::Error,std::move(error));}
void Controller::check(){
    if(reusePending_)return;
    if(!configured()||state_==State::SigningIn||state_==State::Checking||state_==State::Downloading||state_==State::Verifying||state_==State::Applying||state_==State::Ready)return;
    const int generation=++generation_;manifest_.clear();release_={};installer_.reset();stage_.reset();
    setState(State::Checking,"Checking for updates…");
    QNetworkRequest req(config_.manifestUrl);req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);req.setTransferTimeout(15000);
    if(!authorize(req))return;
    auto* reply=network_.get(req);reply_=reply;reply->setReadBufferSize(16385);
    connect(reply,&QNetworkReply::readyRead,this,[this,reply,generation]{
        if(generation!=generation_)return;
        manifest_+=reply->readAll();if(manifest_.size()>16384)reply->abort();
    });
    connect(reply,&QNetworkReply::finished,this,[this,reply,generation]{
        reply->deleteLater();if(generation!=generation_)return;reply_=nullptr;
        const auto status=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if(access_&&(status==401||status==403||(status>=300&&status<400))){
            access_->forget();setState(State::SignInRequired,"Private update access requires sign-in. Your installed version has not changed.");return;
        }
        if(reply->error()!=QNetworkReply::NoError||reply->attribute(QNetworkRequest::RedirectionTargetAttribute).isValid()){
            fail("Could not check for updates. Check your connection and try again.");return;
        }
        manifest_+=reply->readAll();QString error;const auto now=QDateTime::currentSecsSinceEpoch();
        if(!acceptRelease(manifest_,trust(),now,release_,error)){fail(error);return;}
        if(access_&&!sameUpdateOrigin(config_.manifestUrl,release_.url)){fail("Private update package points outside the configured HTTPS origin.");return;}
        const auto confirmed=std::max(now,trust().lastUtc);
        updateRequired_=newerVersion(release_.version,config_.version);
        requiredVersion_=updateRequired_?release_.version:QString{};
        settings_.setValue("sequence",release_.sequence);settings_.setValue("digest",release_.digest.toHex());
        settings_.setValue("lastUtc",confirmed);
        if(updateRequired_){settings_.setValue("confirmedManifest",manifest_);settings_.setValue("confirmedUtc",confirmed);}
        else {settings_.remove("confirmedManifest");settings_.remove("confirmedUtc");}
        settings_.sync();
        if(settings_.status()!=QSettings::NoError){fail("Cannot save update verification state. Check your disk permissions.");return;}
        if(!updateRequired_){setState(State::Idle,"You’re up to date.");return;}
        setState(State::Available,QString("Apollo %1 is available.").arg(release_.version));
    });
}
void Controller::download(){
    if(state_!=State::Available||reusePending_)return;
    if(!Installer::installed(config_.binaryDirectory)){fail("This is a development/ZIP copy. Install Apollo using its Setup launcher to enable updates.");return;}
    QString error;Release fresh;
    if(!acceptRelease(manifest_,trust(),QDateTime::currentSecsSinceEpoch(),fresh,error)){fail(error);return;}
    QNetworkRequest req(release_.url);req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);req.setTransferTimeout(30000);
    if(!authorize(req))return;
    const auto root=config_.dataDirectory+"/updates";QDir().mkpath(root);
    QStorageInfo disk(root);
    if(disk.isValid()&&disk.bytesAvailable()<release_.size*3+256*1024*1024LL){fail("Not enough free disk space to download and unpack the update.");return;}
    stage_=std::make_unique<QTemporaryDir>(root+"/download-XXXXXX");
    if(!stage_->isValid()){fail("Cannot create the update download folder.");return;}
    progress_=0;
    const auto bases=installedPackageBases(config_.binaryDirectory,config_.version,config_.channel,config_.dataDirectory);
    if(release_.url.scheme()=="https"&&!bases.isEmpty()) {
        reuseGeneration_=++generation_;reusePending_=true;
        reuseCancelled_=std::make_shared<std::atomic_bool>(false);
        const auto cancelled=reuseCancelled_;const auto release=release_;
        const auto destination=stage_->path()+"/"+release_.fileName;const auto generation=generation_;
        setState(State::Downloading,"Preparing update: reusing installed components and downloading changed files...");
        reuse_.setFuture(QtConcurrent::run([this,release,req,bases,destination,cancelled,generation]{
            return reusePackage(release,req,bases,destination,*cancelled,[this,generation,total=release.size](qint64 bytes){
                const int percent=int(bytes*100/total);
                QMetaObject::invokeMethod(this,[this,generation,percent]{
                    if(generation==generation_&&state_==State::Downloading&&percent!=progress_){progress_=percent;emit changed();}
                },Qt::QueuedConnection);
            });
        }));
    } else fullDownload();
}
void Controller::fullDownload(){
    QNetworkRequest req(release_.url);req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);req.setTransferTimeout(30000);
    if(!authorize(req))return;
    file_=std::make_unique<QSaveFile>(stage_->path()+"/"+release_.fileName);
    if(!file_->open(QIODevice::WriteOnly)){fail("Cannot write the update download.");return;}
    bytes_=0;progress_=0;hash_.reset();const int generation=++generation_;
    setState(State::Downloading,"Downloading update… You can keep using Apollo.");
    auto* reply=network_.get(req);reply_=reply;reply->setReadBufferSize(1024*1024);
    connect(reply,&QNetworkReply::readyRead,this,[this,reply,generation]{
        if(generation!=generation_)return;
        const auto bytes=reply->readAll();bytes_+=bytes.size();
        if(bytes_>release_.size||!file_||file_->write(bytes)!=bytes.size()){reply->abort();return;}
        hash_.addData(bytes);progress_=int(bytes_*100/release_.size);emit changed();
    });
    connect(reply,&QNetworkReply::finished,this,[this,reply,generation]{
        reply->deleteLater();if(generation!=generation_)return;reply_=nullptr;
        const auto status=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if(access_&&(status==401||status==403||(status>=300&&status<400))){
            file_.reset();access_->forget();setState(State::SignInRequired,"Private update session expired or was denied. Sign in again to retry.");return;
        }
        if(reply->error()!=QNetworkReply::NoError||reply->attribute(QNetworkRequest::RedirectionTargetAttribute).isValid()){
            fail("Download interrupted or redirected. Your installed version has not changed. Try again.");return;
        }
        if(bytes_!=release_.size||hash_.result().toHex()!=release_.sha256){fail("Update checksum mismatch. The download was discarded.");return;}
        if(!file_->commit()){fail("Could not save the verified download.");return;}file_.reset();verifyDownload();
    });
}
void Controller::verifyDownload(){
    setState(State::Verifying,"Verifying and preparing the update…");installer_=std::make_shared<Installer>();
    const auto installer=installer_;const auto dir=stage_->path();const auto binary=config_.binaryDirectory;const auto release=release_;
    verification_.setFuture(QtConcurrent::run([installer,dir,binary,release]{QString error;installer->prepare(binary,dir,release,error);return error;}));
}
void Controller::cancel(){
    if(state_==State::SigningIn){setState(State::Idle,"Sign-in cancelled. Your installed version has not changed.");access_->cancel();return;}
    if(state_!=State::Downloading&&state_!=State::Checking)return;
    ++generation_;if(reuseCancelled_)*reuseCancelled_=true;
    if(reply_){reply_->abort();reply_=nullptr;}file_.reset();
    setState(release_.version.isEmpty()?State::Idle:State::Available,"Cancelled. Your installed version has not changed.");
}
bool Controller::apply(){
    if(state_!=State::Ready||!installer_)return false;
    if(restartBlockReason){const auto reason=restartBlockReason();if(!reason.isEmpty()){message_=reason;emit changed();return false;}}
    Release validated;QString error;
    if(!acceptRelease(manifest_,trust(),QDateTime::currentSecsSinceEpoch(),validated,error)||!installer_->apply(error)){fail(error);return false;}
    stage_->setAutoRemove(false);setState(State::Applying,"Restarting to install the update…");return true;
}
}
