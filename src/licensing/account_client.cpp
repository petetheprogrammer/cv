#include "account_client.h"
#include "access_policy.h"
#include "account_overview.h"
#include "products.h"
#include "cv/worker_host.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QtConcurrent/QtConcurrentRun>
#include <QUuid>
#include <utility>
namespace apollo::licensing {
namespace {
qint64 mono(){return static_cast<qint64>(cv::WorkerHost::monotonicMs());}
qint64 utc(){return QDateTime::currentSecsSinceEpoch();}
const QByteArray authority=QByteArray::fromBase64(QByteArray(APOLLO_LEASE_SPKI));
const QByteArray publisher=QByteArray::fromBase64(QByteArray(APOLLO_PACKAGE_SPKI));
}
AccountClient::AccountClient(const QString& directory,QObject* parent):QObject(parent),issuer_(QStringLiteral(APOLLO_AUTH_ISSUER)),oauth_(&network_),callback_(QHostAddress::LocalHost,0),
    settings_(directory+"/account.ini",QSettings::IniFormat) {
    callback_.close();callback_.setCallbackPath("/callback");callback_.setCallbackHost("127.0.0.1");
    callback_.setCallbackText("<h1>Return to Apollo</h1><p>Your browser has sent the sign-in response to Apollo.</p><p>The app will show Signed in as, your email and license status when verification finishes. You can close this tab. If Apollo shows an error, start sign-in again from the app.</p>");
    oauth_.setReplyHandler(&callback_);oauth_.setClientIdentifier("apollo-desktop");
    oauth_.setAuthorizationUrl(QUrl(issuer_+"connect/authorize"));oauth_.setTokenUrl(QUrl(issuer_+"connect/token"));
    oauth_.setRequestedScopeTokens({"openid","apollo","offline_access"});oauth_.setPkceMethod(QOAuth2AuthorizationCodeFlow::PkceMethod::S256);oauth_.setAutoRefresh(true);
    oauth_.setModifyParametersFunction([this](QAbstractOAuth::Stage stage,QMultiMap<QString,QVariant>* values){
        if(stage==QAbstractOAuth::Stage::RequestingAuthorization){values->insert("device_key",keyId_);values->insert("prompt","login");}
    });
    network_.setTransferTimeout(15000);
    oauth_.setNetworkRequestModifier(this,[this](QNetworkRequest& request,QAbstractOAuth::Stage){request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);request.setRawHeader("X-Apollo-SignIn-Reference",signInReference_.toLatin1());});
    connect(&network_,&QNetworkAccessManager::finished,this,[this](QNetworkReply* reply){
        if(signInReference_.isEmpty() || reply->request().rawHeader("X-Apollo-SignIn-Reference")!=signInReference_.toLatin1())return;
        QString stage;
        const auto path=reply->url().path();
        if(path=="/connect/token")stage="token";else if(path=="/api/devices/challenge")stage="challenge";
        else if(path=="/api/devices/register")stage="registration";else if(path=="/api/account")stage="account";else return;
        signInChecks_.append(stage+": HTTP "+QString::number(reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt())+", network "+QString::number(int(reply->error())));
        while(signInChecks_.size()>8)signInChecks_.removeFirst();
        if(changed)changed();
    });
    connect(&oauth_,&QAbstractOAuth::authorizeWithBrowser,this,[this](const QUrl& url){if(!QDesktopServices::openUrl(url)){signOut();setStatus("Could not open your browser. Try sign-in again.");}});
    connect(&oauth_,&QAbstractOAuth::statusChanged,this,[this](QAbstractOAuth::Status status){
        if(signingIn_ && status==QAbstractOAuth::Status::TemporaryCredentialsReceived)
            setStatus("Browser response received. Verifying secure sign-in...");
    });
    connect(&oauth_,&QAbstractOAuth::granted,this,[this]{
        if(device_.isEmpty() && !loginTimeout_.isActive()){oauth_.setToken({});oauth_.setRefreshToken({});return;}
        loginTimeout_.stop();callback_.close();
        if(device_.isEmpty()){setStatus("Browser verified. Connecting this PC to your account...");registerDevice();}else renew();
    });
    connect(&oauth_,&QAbstractOAuth::requestFailed,this,[this](QAbstractOAuth::Error){callback_.close();loginTimeout_.stop();signingIn_=false;setStatus("Sign-in failed or cancelled. Try again from Apollo.");});
    loginTimeout_.setSingleShot(true);loginTimeout_.setInterval(180000);
    connect(&loginTimeout_,&QTimer::timeout,this,[this]{signOut();setStatus("Sign-in timed out. Try again when ready.");});
    timer_.setInterval(500);connect(&timer_,&QTimer::timeout,this,&AccountClient::tick);timer_.start();
    connect(&collector_,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),this,[this](int code,QProcess::ExitStatus){
        if(collectorEpoch_!=epoch_)return;
        if(code==0 && sharing_) {
            const auto output=collector_.readAllStandardOutput();
            if(output.size()<=32768) {
                pendingProfile_=QJsonDocument::fromJson(output).object();
                if(!pendingProfile_.isEmpty()){
                    pendingProfile_["deviceId"]=device_;pendingProfile_["collectedAt"]=QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
                    const auto context=profileContext?profileContext():QJsonObject{};
                    for(auto it=context.begin();it!=context.end();++it)if(pendingProfile_.contains(it.key()))pendingProfile_[it.key()]=it.value();
                    pendingProfile_["dependencyVersions"]=pendingProfile_["dependencyVersions"].toString()+"; Qt "+context["_qtVersion"].toString("unknown");
                    QJsonArray paths;
                    for(const auto& path:pendingProfile_["paths"].toArray()){
                        auto value=path.toString();value.replace(QRegularExpression("[A-Za-z]:[\\\\/]Users[\\\\/][^\\\\/]+",QRegularExpression::CaseInsensitiveOption),"%USERPROFILE%");
                        paths.append(value.left(1024));
                    }
                    pendingProfile_["paths"]=paths;
                    auto stable=pendingProfile_;stable.remove("collectedAt");stable.remove("events");
                    profileFingerprint_=QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(stable).toJson(QJsonDocument::Compact),QCryptographicHash::Sha256).toHex());
                    const auto last=settings_.value("lastProfileUtc/"+device_,0).toLongLong();
                    if(subject_.isEmpty() && utc()>=last && utc()-last<86400 && settings_.value("profileFingerprint/"+device_).toString()==profileFingerprint_){pendingProfile_={};return;}
                    if(subject_.isEmpty() && utc()>=last && utc()-last<3600){profileRetryAt_=mono()+(3600-(utc()-last))*1000;return;}
                    uploadProfile();return;
                }
            }
        }
        if(!subject_.isEmpty())sendTicket();
    });
    connect(&collector_,&QProcess::errorOccurred,this,[this](QProcess::ProcessError){if(collectorEpoch_==epoch_ && !subject_.isEmpty())sendTicket();});
}
AccountClient::~AccountClient(){
    changed={};authorizationLost={};swingMenuAccessChanged={};oauth_.disconnect(this);
    for(auto reply:network_.findChildren<QNetworkReply*>()){reply->disconnect(this);reply->abort();}
    collector_.disconnect(this);collector_.kill();collector_.waitForFinished(1000);
}
QString AccountClient::serverUrl() const{return issuer_;}
QString AccountClient::connectionDiagnostics() const{
    if(signInReference_.isEmpty())return {};
    return "Sign-in support reference: "+signInReference_+"\n"+signInChecks_.join('\n');
}
QString AccountClient::scriptVersion() const{return packageHash_.isEmpty()?QString("unknown"):packageHash_;}
QString AccountClient::licenseStatus() const{
    if(!signedIn())return "Sign in to check your license.";
    if(overview_.isEmpty())return accountOffline_?"Could not check your license. Reconnect and choose Check license status.":"Checking your license...";
    return (accountOffline_?QString("Offline — last known account status (not execution authorization):\n"):QString{})+accountLicenseSummary(overview_,utc());
}
bool AccountClient::executionAllowed() const{
    return lease_.valid(packageHash_,utc(),mono());
}
void AccountClient::selectProduct(const QString& product){
    if(product==product_||!paidProduct(product))return;
    if((protectedExecutionRunning()||wasValid_)&&authorizationLost)authorizationLost();stopPackage();
    menuLease_.clear();if(swingMenuAccessChanged)swingMenuAccessChanged(false);
    ++productEpoch_;product_=product;lease_.clear();leaseToken_.clear();packagePath_.clear();packageHash_.clear();
    renewing_=wasValid_=menuChecking_=menuWanted_=menuOpenRequested_=menuWasValid_=executionWanted_=false;
    renewAt_=menuRenewAt_=0;nativeError_.clear();nativeConfigurationError_.clear();nativeSettings_={};
}
void AccountClient::setStatus(const QString& value){status_=value;if(changed)changed();}
void AccountClient::signIn(){
    if(!issuer_.startsWith("https://") || !issuer_.endsWith('/') || authority.size()!=91){setStatus("This build has no trusted licensing server configured. Use an owner development build or a configured customer build.");return;}
    if(busy())return;
    signOut();signInReference_=QUuid::createUuid().toString(QUuid::Id128);signInChecks_.clear();signingIn_=true;setStatus("Preparing secure sign-in...");
    const auto generation=epoch_;auto watcher=new QFutureWatcher<bool>(this);const auto key=key_;
    // CNG/TPM IO is performed on a background thread, not the GUI or vision threads.
    connect(watcher,&QFutureWatcher<bool>::finished,this,[this,watcher,generation]{
        const bool ready=watcher->result();watcher->deleteLater();if(generation!=epoch_)return;
        keyReady_=ready;if(!ready){signingIn_=false;setStatus("Protected device key unavailable. No elevation is required; contact support.");return;}
        publicSpki_=key_->publicSpki();keyId_=key_->id();protection_=key_->protection();
        if(!callback_.listen(QHostAddress::LocalHost,52891)){signingIn_=false;setStatus("Sign-in callback port is busy. Close another Apollo sign-in and retry.");return;}
        setStatus("Waiting for the browser. Complete the email/password form and any remaining steps until it says Return to Apollo. A website-only sign-in does not connect the app.");loginTimeout_.start();oauth_.grant();
    });
    watcher->setFuture(QtConcurrent::run([key]{return key->open("Apollo.DeviceIdentity.v1");}));
}
void AccountClient::signOut(){
    ++epoch_;callback_.close();loginTimeout_.stop();oauth_.setToken({});oauth_.setRefreshToken({});lease_.clear();leaseToken_.clear();device_.clear();sharing_=false;
    for(auto reply:network_.findChildren<QNetworkReply*>())reply->abort();
    subject_.clear();message_.clear();email_.clear();pendingProfile_={};overview_={};renewing_=uploading_=false;wasValid_=false;
    signingIn_=redeeming_=activating_=checkingAccount_=accountOffline_=false;accountRefreshAt_=0;
    accountRefreshQueued_=accountActivateQueued_=false;
    scannedThisSession_=false;collector_.kill();
    menuLease_.clear();menuChecking_=menuWanted_=menuOpenRequested_=menuWasValid_=false;
    if(swingMenuAccessChanged)swingMenuAccessChanged(false);
    if(authorizationLost)authorizationLost();stopPackage();executionWanted_=false;setStatus("Signed out. Paid execution is stopped.");
}
void AccountClient::post(const QString& path,const QJsonObject& value,Done done){
    request(path,value,std::move(done),false);
}
void AccountClient::request(const QString& path,const QJsonObject& value,Done done,bool get){
    QNetworkRequest request{QUrl(issuer_+path)};request.setHeader(QNetworkRequest::ContentTypeHeader,"application/json");
    request.setRawHeader("X-Apollo-SignIn-Reference",signInReference_.toLatin1());
    request.setRawHeader("Authorization",("Bearer "+oauth_.token()).toUtf8());
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(15000);
    auto reply=get?network_.get(request):network_.post(request,QJsonDocument(value).toJson(QJsonDocument::Compact));reply->setReadBufferSize(131073);
    const auto generation=epoch_;
    connect(reply,&QNetworkReply::readyRead,this,[reply]{if(reply->bytesAvailable()>131072)reply->abort();});
    connect(reply,&QNetworkReply::finished,this,[this,reply,done=std::move(done),generation]{
        const auto status=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();const auto bytes=reply->read(131073);reply->deleteLater();
        if(generation!=epoch_)return;
        done(bytes.size()<=131072?status:0,QJsonDocument::fromJson(bytes).object());
    });
}
void AccountClient::signedPost(const QString& purpose,const QString& path,const QJsonObject& value,Done done){
    if(!keyReady_ || oauth_.token().isEmpty()){done(401,{});return;}
    const auto payload=QJsonDocument(value).toJson(QJsonDocument::Compact);
    post("api/devices/challenge",{{"purpose",purpose},{"payloadDigest",QString::fromLatin1(QCryptographicHash::hash(payload,QCryptographicHash::Sha256).toHex())}},
        [this,payload,path,purpose,done=std::move(done)](int status,const QJsonObject& challenge){
        if(purpose=="profile" && !sharing_){done(403,{});return;}
        if(status!=200){done(status,challenge);return;}
        const auto generation=epoch_;const auto key=key_;const auto message=challenge["message"].toString().toUtf8();
        if(message.size()>2048){done(400,{});return;}
        const auto fields=message.split('\n');
        const auto payloadHash=QCryptographicHash::hash(payload,QCryptographicHash::Sha256).toHex();
        const auto tokenHash=QCryptographicHash::hash(("Bearer "+oauth_.token()).toUtf8(),QCryptographicHash::Sha256).toHex();
        if(fields.size()!=8 || fields[0]!="apollo-proof-v1" || fields[1]!=challenge["id"].toString().toUtf8() ||
           fields[3]!=purpose.toUtf8() || fields[5]!=keyId_.toUtf8() || fields[6]!=payloadHash || fields[7]!=tokenHash){done(400,{});return;}
        auto watcher=new QFutureWatcher<QByteArray>(this);
        connect(watcher,&QFutureWatcher<QByteArray>::finished,this,[this,watcher,generation,payload,path,purpose,challenge,done]{
            const auto signature=watcher->result();watcher->deleteLater();if(generation!=epoch_)return;
            if(purpose=="profile" && !sharing_){done(403,{});return;}
            if(signature.size()!=64){done(400,{});return;}
            post(path,{{"challengeId",challenge["id"]},{"signature",QString::fromLatin1(signature.toBase64())},{"payload",QString::fromUtf8(payload)}},done);
        });watcher->setFuture(QtConcurrent::run([key,message]{return key->sign(message);}));
    });
}
void AccountClient::registerDevice(){
    signedPost("register","api/devices/register",{{"publicKeySpki",QString::fromLatin1(publicSpki_.toBase64())},{"displayName","Apollo Windows PC"},{"protection",protection_}},
        [this](int status,const QJsonObject& reply){
        signingIn_=false;
        if(status!=200){setStatus("Browser sign-in completed, but Apollo could not connect this PC: "+reply["error"].toString("network_unavailable")+". Try signing in again.");return;}
        device_=reply["id"].toString();sharing_=profileSharingAllowed(reply["sharingEnabled"].toBool(),reply["policyVersion"].toString(),settings_.value("sharingWithdrawn/"+keyId_,false).toBool());
        setStatus("Signed in successfully. Checking your account...");
        collectProfile();refreshAccount(true);
    });
}
void AccountClient::refreshAccount(bool activateIfEligible){
    if(!signedIn())return;
    if(checkingAccount_){accountRefreshQueued_=true;accountActivateQueued_|=activateIfEligible;return;}
    checkingAccount_=true;accountRefreshAt_=mono()+60000;
    request("api/account",{},[this,activateIfEligible](int status,const QJsonObject& reply){
        checkingAccount_=false;
        if(status==401 || status==403){signOut();setStatus("Your session ended. Sign in again to check your license.");return;}
        // Redemption/activation may finish while an older GET is in flight.
        // Never let its pre-mutation snapshot hide success for another 30 minutes.
        if(accountRefreshQueued_){const bool activate=activateIfEligible||accountActivateQueued_;accountRefreshQueued_=accountActivateQueued_=false;refreshAccount(activate);return;}
        if(status!=200 || reply["deviceId"].toString()!=keyId_){accountOffline_=true;if(changed)changed();return;}
        overview_=reply;email_=reply["email"].toString().left(320);accountOffline_=false;accountRefreshAt_=mono()+accountRefreshIntervalMs;
        // Remote withdrawal stops collection; status responses never re-enable it.
        if(!profileSharingAllowed(reply["sharingEnabled"].toBool(),reply["policyVersion"].toString(),false))stopSharing();
        if(activateIfEligible && accountHasAccess(reply,utc()) && !reply["needsTransfer"].toBool() && sharing_){activate();return;}
        if(activateIfEligible)setStatus("Signed in successfully. Enter your license key below, or check your saved license status.");
        else if(changed)changed();
    },true);
}
void AccountClient::redeemKey(const QString& key){
    if(!signedIn()){setStatus("Sign in first, then enter your license key.");return;}
    if(busy())return;
    const auto value=key.trimmed().toUpper();
    if(value.isEmpty() || value.size()>80){setStatus("Enter a valid access key.");return;}
    // Asynchronous, signed device-bound request. Never persist or log the key,
    // arm output, switch scripts, or interpret redemption as an execution lease.
    redeeming_=true;setStatus("Checking your license key securely...");
    signedPost("redeem-activate","api/keys/activate",{{"key",value},{"deviceId",device_}},[this](int status,const QJsonObject& reply){
        redeeming_=false;
        if(status!=200){
            const auto error=reply["error"].toString();
            if(error=="transfer_required")overview_["needsTransfer"]=true;
            setStatus(error=="transfer_required"?"Your license is linked to another PC. Choose Move my license to this PC in Account; this key has not been used.":
                error=="reauthentication_required"?"For security, sign in again and then enter the same key. It has not been used.":
                error=="profile_acceptance_required"?"Review your privacy settings and accept the current technical-profile policy before using a license key.":
                error=="key_unavailable"?"That key is invalid, expired or already used. Check your license status before entering another key.":
                "Could not confirm the key. Check license status when connected before trying another key.");
            refreshAccount();return;
        }
        setStatus("License accepted and linked to this PC. Account access is saved; you do not need to enter this key again.");
        refreshAccount();renewAt_=0;renew();
    });
}
void AccountClient::activate(bool transfer){
    if(device_.isEmpty()){setStatus("Sign in first.");return;}
    if(activating_)return;activating_=true;
    signedPost(transfer?"transfer":"activate",transfer?"api/devices/transfer":"api/devices/activate",{{"deviceId",device_}},[this](int status,const QJsonObject& reply){
        activating_=false;
        if(status!=200){if(reply["error"].toString()=="transfer_required")overview_["needsTransfer"]=true;setStatus("Could not link this PC: "+reply["error"].toString("network_unavailable")+". Your account license has not been removed.");return;}
        setStatus("Signed in successfully. Your license is linked to this PC.");refreshAccount();renewAt_=0;renew();
    });
}
void AccountClient::renew(){
    if(device_.isEmpty() || packageHash_.isEmpty() || renewing_ || settings_.value("sharingWithdrawn/"+keyId_,false).toBool())return;renewing_=true;renewAt_=mono()+60000;
    const auto requestedPackage=packageHash_;
    const auto generation=productEpoch_;
    signedPost("lease","api/leases",{{"deviceId",device_},{"product",product_},{"packageSha256",requestedPackage}},[this,requestedPackage,generation](int status,const QJsonObject& reply){
        if(generation!=productEpoch_)return;
        renewing_=false;
        if(settings_.value("sharingWithdrawn/"+keyId_,false).toBool())return;
        if(requestedPackage!=packageHash_)return;
        if(status==200 && lease_.accept(reply["token"].toString().toUtf8(),authority,issuer_,device_,keyId_,packageHash_,utc(),mono(),product_)){
            leaseToken_=reply["token"].toString().toUtf8();
            renewAt_=mono()+qBound(10,reply["renewAfterSeconds"].toInt(60),300)*1000;
            wasValid_=true;nativeError_.clear();
            if(protectedExecutionRunning()) {
                const auto error=native_->renew(leaseToken_,utc(),mono());
                if(!error.isEmpty()){if(authorizationLost)authorizationLost();stopPackage();}
            }
            if(executionWanted_)prepareNative();
            setStatus((QString("%1 license verified for this PC. Access valid until ").arg(productName(product_)))+QDateTime::fromSecsSinceEpoch(lease_.expiry()).toString(Qt::ISODate)+".");
        }else if(acceptanceRequired(status,reply["error"].toString())){
            stopSharing();setStatus("Technical-profile acceptance is required for new paid access. Any existing lease expires at its original deadline. Read and explicitly accept the current policy to resume.");
        }else if(invalidatesLease(status,reply["error"].toString())){lease_.clear();leaseToken_.clear();if(authorizationLost)authorizationLost();stopPackage();nativeError_=(QString("%1 access unavailable: ").arg(productName(product_)))+reply["error"].toString("sign_in_required");setStatus(nativeError_);}
        else {if(!executionAllowed())nativeError_=(QString("Could not verify %1 access. ").arg(productName(product_)))+reply["error"].toString("Check the connection and retry.");setStatus("Renewal unavailable. An existing valid lease remains usable until its expiry. "+reply["error"].toString());}
    });
}
bool AccountClient::swingMenuAllowed() const{return signedIn() && menuLease_.valid(utc(),mono());}
void AccountClient::requestSwingMenu(bool openWhenReady){
    menuWanted_=true;menuOpenRequested_|=openWhenReady;
    if(swingMenuAllowed() && openWhenReady){requestSwingExecution();menuOpenRequested_=false;if(swingMenuAccessChanged)swingMenuAccessChanged(true);return;}
    if(!signedIn()){menuOpenRequested_=false;setStatus(QString("Sign in and redeem a key for %1 to open its menu.").arg(productName(product_)));if(swingMenuAccessChanged)swingMenuAccessChanged(false);return;}
    if(settings_.value("sharingWithdrawn/"+keyId_,false).toBool()){
        menuOpenRequested_=false;menuRenewAt_=mono()+60000;
        if(openWhenReady)setStatus("Technical-profile sharing is disabled on this PC. This build has no in-app sharing controls; new menu access remains blocked.");
        return;
    }
    if(menuChecking_)return;
    menuChecking_=true;menuRenewAt_=mono()+60000;
    const auto nonce=QUuid::createUuid().toString(QUuid::WithoutBraces);
    const auto generation=productEpoch_;
    if(openWhenReady)setStatus((QString("Checking %1 license and registered PC...").arg(productName(product_))));
    signedPost("menu-access","api/menus/authorize",{{"deviceId",device_},{"product",product_},{"nonce",nonce}},[this,nonce,generation](int status,const QJsonObject& reply){
        if(generation!=productEpoch_)return;
        menuChecking_=false;
        if(settings_.value("sharingWithdrawn/"+keyId_,false).toBool()){menuOpenRequested_=false;return;}
        if(status==200 && menuLease_.accept(reply["token"].toString().toUtf8(),authority,issuer_,device_,keyId_,nonce,utc(),mono(),product_)){
            menuWasValid_=true;menuRenewAt_=mono()+120000;
            const bool open=std::exchange(menuOpenRequested_,false);
            if(open)setStatus((QString("%1 menu unlocked for this PC.").arg(productName(product_))));
            requestSwingExecution();
            if(swingMenuAccessChanged)swingMenuAccessChanged(open);
            return;
        }
        if(acceptanceRequired(status,reply["error"].toString()))stopSharing();
        if(status==200 || (status>=400 && status<500 && status!=429 && !acceptanceRequired(status,reply["error"].toString())))menuLease_.clear();
        const bool opening=std::exchange(menuOpenRequested_,false);
        if(opening)setStatus((QString("%1 menu locked: ").arg(productName(product_)))+reply["error"].toString("could_not_verify_access")+". Check your key, sign-in and PC assignment in My account.");
        if(!swingMenuAllowed() && swingMenuAccessChanged)swingMenuAccessChanged(false);
    });
}
void AccountClient::selectPackage(const QString& path){
    // Explicit commercial selection. Renaming cannot change the signed product
    // or route this native payload to the unrestricted custom Python runner.
    if((protectedExecutionRunning()||wasValid_)&&authorizationLost)authorizationLost();
    lease_.clear();leaseToken_.clear();wasValid_=false;stopPackage();packagePath_.clear();packageHash_.clear();
    const auto checked=ProtectedPackage::inspect(path,publisher,product_);
    if(!checked.package){nativeError_=(QString("%1 package rejected: ").arg(productName(product_)))+checked.error;setStatus(nativeError_);return;}
    packagePath_=path;packageHash_=checked.package->sha256();renewAt_=0;
    nativeError_.clear();setStatus((QString("Verified %1 package ").arg(productName(product_)))+checked.package->version()+". Checking access for this PC.");
}
void AccountClient::startPackage(){
    executionWanted_=true;prepareNative();
}
void AccountClient::requestSwingExecution(){
    executionWanted_=true;
    if(!signedIn())return;
    if(packagePath_.isEmpty()) {
        const auto path=QCoreApplication::applicationDirPath()+"/packages/"+product_+".apkg";
        if(!QFileInfo::exists(path)){nativeError_=(QString("This installation is missing its signed %1 package.").arg(productName(product_)));return;}
        selectPackage(path);
    }
    if(packagePath_.isEmpty())return;
    if(executionAllowed())prepareNative();else if(mono()>=renewAt_)renew();
}
QString AccountClient::swingExecutionError() const {
    if(!signedIn())return (QString("Sign in and activate your %1 license in Account.").arg(productName(product_)));
    if(!nativeError_.isEmpty())return nativeError_;
    if(packagePath_.isEmpty())return (QString("This installation is missing its signed %1 package.").arg(productName(product_)));
    if(!executionAllowed())return (QString("Checking %1 access for this PC. Wait for Account to finish, then retry Start vision.").arg(productName(product_)));
    if(!protectedExecutionRunning())return nativeStarting_?QString("Preparing the licensed %1 engine. Please wait.").arg(productName(product_)):QString("%1 engine is not ready. Reopen its controls to retry.").arg(productName(product_));
    return {};
}
void AccountClient::stopPackage(){++nativeEpoch_;nativeStarting_=false;if(native_)native_->stop();native_.reset();}
void AccountClient::prepareNative(){
    if(!executionWanted_ || !executionAllowed() || nativeStarting_ || protectedExecutionRunning())return;
    nativeStarting_=true;nativeError_.clear();
    const auto generation=nativeEpoch_,accountEpoch=epoch_;
    const auto path=packagePath_,hash=packageHash_;const auto token=leaseToken_;
    const ProtectedIdentity identity{publisher,authority,issuer_,device_,keyId_,product_};
    using Prepared=std::pair<std::shared_ptr<ProtectedExecution>,QString>;
    auto* watcher=new QFutureWatcher<Prepared>(this);
    connect(watcher,&QFutureWatcher<Prepared>::finished,this,[this,watcher,generation,accountEpoch,hash]{
        const auto result=watcher->result();watcher->deleteLater();
        if(generation!=nativeEpoch_ || accountEpoch!=epoch_ || hash!=packageHash_)return;
        nativeStarting_=false;
        if(!result.second.isEmpty() || !executionAllowed()){nativeError_=result.second.isEmpty()?QString("%1 authorization expired during startup.").arg(productName(product_)):QString("%1 could not start: ").arg(productName(product_))+result.second;return;}
        native_=result.first;
        if(!native_->renew(leaseToken_,utc(),mono()).isEmpty()){native_.reset();nativeError_=QString("%1 authorization changed during startup. Reopen its controls.").arg(productName(product_));return;}
        configureSwing(nativeSettings_);if(changed)changed();
    });
    // Package verification and TPM possession happen outside UI/capture loops.
    watcher->setFuture(QtConcurrent::run([identity,path,token]{auto runtime=std::make_shared<ProtectedExecution>(identity);const auto error=runtime->start(path,token,utc(),mono());return Prepared{std::move(runtime),error};}));
}
void AccountClient::configureSwing(const QJsonObject& settings){
    nativeSettings_=settings;
    if(protectedExecutionRunning())nativeConfigurationError_=native_->configure(settings);
}
mlb::Output AccountClient::processSwing(const cv::FrameResult& frame,const cv::ControllerInput& controller){
    if(!native_)return {{},swingExecutionError(),{}, {}};
    return native_->process(frame.feedback,frame.width,frame.height,static_cast<qint64>(frame.capturedNs),controller);
}
void AccountClient::tick(){
    if(menuWasValid_ && !swingMenuAllowed()) {menuWasValid_=false;if(swingMenuAccessChanged)swingMenuAccessChanged(false);}
    if(menuWanted_ && signedIn() && mono()>=menuRenewAt_)requestSwingMenu(false);
    const bool valid=lease_.valid(packageHash_,utc(),mono());
    if(wasValid_ && !valid){wasValid_=false;if(authorizationLost)authorizationLost();stopPackage();setStatus("Script access expired. Paid execution and scheduled output have stopped.");}
    if(!device_.isEmpty() && mono()>=renewAt_)renew();
    if(signedIn() && mono()>=accountRefreshAt_)refreshAccount();
    if(sharing_ && !uploading_ && mono()>=profileRetryAt_){if(!pendingProfile_.isEmpty())uploadProfile();else collectProfile();}
}
void AccountClient::collectProfile(bool ticketRefresh){
    if(!sharing_ || device_.isEmpty() || collector_.state()!=QProcess::NotRunning)return;
    const auto last=settings_.value("lastProfileUtc/"+device_,0).toLongLong();
    // Startup checks use a daily refresh; ticket submissions deliberately bypass this throttle.
    if(scannedThisSession_ && !ticketRefresh && utc()-last<86400 && utc()>=last){profileRetryAt_=mono()+60000;return;}
    QString path=QCoreApplication::applicationDirPath()+"/support/collect-profile.ps1";
    if(!QFileInfo::exists(path))path=QCoreApplication::applicationDirPath()+"/../tools/support/collect-profile.ps1";
    profileRetryAt_=mono()+60000;
    scannedThisSession_=true;collectorEpoch_=epoch_;
    const auto context=profileContext?profileContext():QJsonObject{};
    QStringList arguments{"-NoProfile","-NonInteractive","-ExecutionPolicy","Bypass","-File",path};
    for(const auto& pair:QList<QPair<QString,QString>>{{"-PythonPath","_pythonExecutable"},{"-ModelPath","_modelPath"},{"-CaptureName","_captureName"}}){
        const auto value=context[pair.second].toString();if(!value.isEmpty())arguments<<pair.first<<value;
    }
    collector_.start("powershell.exe",arguments);
    QTimer::singleShot(20000,&collector_,[this]{if(collector_.state()!=QProcess::NotRunning)collector_.kill();});
}
void AccountClient::uploadProfile(){
    if(uploading_ || !sharing_ || pendingProfile_.isEmpty())return;uploading_=true;
    signedPost("profile","api/support/profiles",pendingProfile_,[this](int status,const QJsonObject&){
        uploading_=false;profileRetryAt_=mono()+300000;
        if(status==200){settings_.setValue("lastProfileUtc/"+device_,utc());settings_.setValue("profileFingerprint/"+device_,profileFingerprint_);pendingProfile_={};}
        if(status==403){sharing_=false;pendingProfile_={};}
        if(status==400){pendingProfile_={};scannedThisSession_=false;}
        // Telemetry failure NEVER clears a lease or stops capture/controller processing.
        if(!subject_.isEmpty())sendTicket();
    });
}
void AccountClient::ticket(const QString& subject,const QString& message){
    if(device_.isEmpty()){setStatus("Sign in before submitting a ticket.");return;}
    if(subject.isEmpty() || subject.size()>160 || message.isEmpty() || message.size()>4000){setStatus("Ticket needs a subject (160 max) and message (4000 max).");return;}
    subject_=subject;message_=message;if(sharing_)collectProfile(true);else sendTicket();
}
void AccountClient::sendTicket(){
    if(subject_.isEmpty())return;const QJsonObject value{{"subject",subject_},{"message",message_}};subject_.clear();message_.clear();
    signedPost("ticket","api/support/tickets",value,[this](int status,const QJsonObject& reply){setStatus(status==200?"Support ticket created: "+reply["id"].toString()+". Latest available profile attached; its collection time is shown in the portal.":"Ticket not sent. Retry when connected.");});
}
void AccountClient::stopSharing(){
    sharing_=false;pendingProfile_={};collector_.kill();
    settings_.setValue("sharingWithdrawn/"+keyId_,true);
}
void AccountClient::revokeSharing(){
    // Respect the local withdrawal immediately, even if the server is offline.
    // Persist the intent across sign-in/restart; never silently re-enable it.
    stopSharing();
    signedPost("revoke-sharing","api/support/revoke-sharing",{},[this](int status,const QJsonObject&){if(status==200){sharing_=false;pendingProfile_={};setStatus("Acceptance withdrawn and uploaded reports deleted. New paid access is blocked until explicit acceptance. Existing leases expire at their original deadline.");}else setStatus("Sharing stopped locally, but server deletion was not confirmed. Retry or use the support portal.");});
}
void AccountClient::acceptSharing(){
    signedPost("accept-sharing","api/support/accept-sharing",{{"policyVersion",technicalProfilePolicy}},[this](int status,const QJsonObject&){
        if(status!=200){setStatus("Acceptance was not confirmed. Sharing remains stopped; retry when connected.");return;}
        settings_.setValue("sharingWithdrawn/"+keyId_,false);sharing_=true;scannedThisSession_=false;
        setStatus("Technical-profile policy accepted. You can now enter your license key.");collectProfile();renewAt_=0;refreshAccount(true);
    });
}
}
