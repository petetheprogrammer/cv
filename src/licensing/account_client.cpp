#include "account_client.h"
#include "access_policy.h"
#include "account_overview.h"
#include "products.h"
#include "profile_snapshot.h"
#include "signin_callback_page.h"
#include "model_delivery.h"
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
AccountClient::AccountClient(const QString& directory,QObject* parent):QObject(parent),activity_(directory+"/activity"),sessionStore_(directory),issuer_(QStringLiteral(APOLLO_AUTH_ISSUER)),oauth_(&network_),callback_(QHostAddress::LocalHost,0),
    settings_(directory+"/account.ini",QSettings::IniFormat) {
    callback_.close();callback_.setCallbackPath("/callback");callback_.setCallbackHost("127.0.0.1");
    callback_.setCallbackText(signInCallbackPage());
    oauth_.setReplyHandler(&callback_);oauth_.setClientIdentifier("apollo-desktop");
    oauth_.setAuthorizationUrl(QUrl(issuer_+"connect/authorize"));oauth_.setTokenUrl(QUrl(issuer_+"connect/token"));
    oauth_.setRequestedScopeTokens({"openid","apollo","offline_access"});oauth_.setPkceMethod(QOAuth2AuthorizationCodeFlow::PkceMethod::S256);oauth_.setAutoRefresh(true);
    oauth_.setModifyParametersFunction([this](QAbstractOAuth::Stage stage,QMultiMap<QString,QVariant>* values){
        if(stage==QAbstractOAuth::Stage::RequestingAuthorization){values->insert("device_key",keyId_);values->insert("prompt","login");}
        if((stage==QAbstractOAuth::Stage::RequestingAccessToken || stage==QAbstractOAuth::Stage::RefreshingAccessToken) && !hardwareDigest_.isEmpty()){
            values->insert("apollo_profile",hardwareDigest_);values->insert("device_key",keyId_);
            // Capability negotiation preserves old clients and existing one-day
            // tokens. Only a fresh code exchange may establish the longer TTL.
            values->insert("apollo_session_days","7");
        }
    });
    network_.setTransferTimeout(15000);
    oauth_.setNetworkRequestModifier(this,[this](QNetworkRequest& request,QAbstractOAuth::Stage){request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);request.setRawHeader("X-Apollo-SignIn-Reference",signInReference_.toLatin1());});
    connect(&network_,&QNetworkAccessManager::finished,this,[this](QNetworkReply* reply){
        if(signInReference_.isEmpty() || reply->request().rawHeader("X-Apollo-SignIn-Reference")!=signInReference_.toLatin1())return;
        QString stage;
        const auto path=reply->url().path();
        if(path=="/connect/token")stage="token";else if(path=="/api/devices/challenge")stage="challenge";
        else if(path=="/api/devices/register")stage="registration";else if(path=="/api/devices/resume")stage="resume";else if(path=="/api/account")stage="account";else return;
        signInChecks_.append(stage+": HTTP "+QString::number(reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt())+", network "+QString::number(int(reply->error())));
        while(signInChecks_.size()>8)signInChecks_.removeFirst();
        // Qt can classify an HTTP 400 invalid_grant as NetworkError before
        // delivering an OAuth error. Never keep retrying that rejected cache.
        const auto http=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if(stage=="token" && http>=400 && http<500 && http!=429 && (restoringSession_||resumeRetry_||remembered_)){
            sessionRejected_=true;
            if(restoringSession_||resumeRetry_)failResume(false);
            else {signOut();setStatus("Your saved sign-in is no longer valid. Sign in again.");}
        }
        if(changed)changed();
    });
    connect(&oauth_,&QAbstractOAuth::authorizeWithBrowser,this,[this](const QUrl& url){if(!QDesktopServices::openUrl(url)){signOut();setStatus("Could not open your browser. Try sign-in again.");}});
    connect(&oauth_,&QAbstractOAuth2::refreshTokenChanged,this,[this](const QString& token){if(remembered_&&!token.isEmpty())persistSession();});
    connect(&oauth_,&QAbstractOAuth2::serverReportedErrorOccurred,this,[this](const QString& error,const QString&,const QUrl&){
        if(error=="invalid_grant" || error=="invalid_token" || error=="unauthorized_client" || error=="access_denied"){
            sessionRejected_=true;
            if(restoringSession_ || resumeRetry_)failResume(false);
            else if(remembered_){signOut();setStatus("Your saved sign-in is no longer valid. Sign in again.");}
            else {signOut();setStatus("Sign-in failed or cancelled. Try again from Apollo.");}
        }
    });
    connect(&oauth_,&QAbstractOAuth::statusChanged,this,[this](QAbstractOAuth::Status status){
        if(signingIn_ && status==QAbstractOAuth::Status::TemporaryCredentialsReceived)
            setStatus("Browser response received. Verifying secure sign-in...");
    });
    connect(&oauth_,&QAbstractOAuth::granted,this,[this]{
        if(device_.isEmpty() && !loginTimeout_.isActive()){oauth_.setToken({});oauth_.setRefreshToken({});return;}
        loginTimeout_.stop();callback_.close();
        if(restoringSession_){resumeDevice();return;}
        if(device_.isEmpty()){setStatus("Browser verified. Connecting this PC to your account...");registerDevice();}
        else {persistSession();renew();}
    });
    connect(&oauth_,&QAbstractOAuth::requestFailed,this,[this](QAbstractOAuth::Error error){
        if(sessionRejected_){sessionRejected_=false;return;}
        const bool retryable=error==QAbstractOAuth::Error::NetworkError || error==QAbstractOAuth::Error::ServerError;
        if(restoringSession_){failResume(retryable);return;}
        if(remembered_ && !retryable){signOut();setStatus("Your saved sign-in is no longer valid. Sign in again.");return;}
        callback_.close();loginTimeout_.stop();signingIn_=false;setStatus("Sign-in refresh unavailable. Try again from Account when connected.");
    });
    loginTimeout_.setSingleShot(true);loginTimeout_.setInterval(180000);
    connect(&loginTimeout_,&QTimer::timeout,this,[this]{if(restoringSession_){failResume(true);return;}signOut();setStatus("Sign-in timed out. Try again when ready.");});
    timer_.setInterval(500);connect(&timer_,&QTimer::timeout,this,&AccountClient::tick);timer_.start();
    collectorTimeout_.setSingleShot(true);collectorTimeout_.setInterval(20000);
    connect(&collectorTimeout_,&QTimer::timeout,&collector_,&QProcess::kill);
    connect(&collector_,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),this,[this](int code,QProcess::ExitStatus){
        collectorTimeout_.stop();collectedProfile(code,collector_.readAllStandardOutput());
    });
    connect(&collector_,&QProcess::errorOccurred,this,[this](QProcess::ProcessError){collectorTimeout_.stop();if(collectorEpoch_==epoch_ && !subject_.isEmpty())sendTicket();});
}
AccountClient::~AccountClient(){
    changed={};authorizationLost={};swingMenuAccessChanged={};oauth_.disconnect(this);
    for(auto reply:network_.findChildren<QNetworkReply*>()){reply->disconnect(this);reply->abort();}
    collector_.disconnect(this);collector_.kill();collector_.waitForFinished(1000);
}
QString AccountClient::serverUrl() const{return issuer_;}
QString AccountClient::rememberedSignInStatus() const{
    if(restoringSession_)return "Checking your saved sign-in, PC and connection...";
    if(remembered_ && signedIn())return (sessionSaved_?QString("Sign-in remembered until "):QString("Signed in until "))+QDateTime::fromSecsSinceEpoch(remembered_->expiresAt).toLocalTime().toString("MMM d, h:mm AP")+
        (sessionSaved_?". Each script still requires its own current license.":". Windows could not save this sign-in; reopening will require sign-in.");
    if(signedIn())return hardwareDigest_.isEmpty()?"This sign-in is not saved because matching PC details are unavailable.":
        "This sign-in is not saved. The licensing server must enable remembered sign-in before reopening can restore it.";
    return "Sign-in can be remembered for up to 7 days on the same PC and public IP. Sign out forgets it.";
}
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
void AccountClient::ensureDeviceKey(std::function<void(bool)> done){
    if(keyReady_){done(true);return;}
    keyWaiters_.push_back(std::move(done));if(keyOpening_)return;
    keyOpening_=true;auto watcher=new QFutureWatcher<bool>(this);const auto key=key_;
    connect(watcher,&QFutureWatcher<bool>::finished,this,[this,watcher]{
        keyOpening_=false;keyReady_=watcher->result();watcher->deleteLater();
        if(keyReady_){publicSpki_=key_->publicSpki();keyId_=key_->id();protection_=key_->protection();}
        auto waiting=std::move(keyWaiters_);keyWaiters_.clear();
        for(auto& callback:waiting)callback(keyReady_);
    });
    watcher->setFuture(QtConcurrent::run([key]{return key->open("Apollo.DeviceIdentity.v1");}));
}
void AccountClient::prepareDeviceProfile(){
    if(startupRequested_)return;
    startupRequested_=startupProfileEnabled_=true;const auto generation=startupGeneration_;
    ensureDeviceKey([this,generation](bool ready){
        if(!ready || generation!=startupGeneration_ || !startupProfileEnabled_)return;
        if(settings_.value("sharingWithdrawn/"+keyId_,false).toBool()){startupProfileEnabled_=false;return;}
        if(signedIn()){collectProfile();return;}
        startProfileCollector(true);
    });
}
void AccountClient::signIn(){
    if(!issuer_.startsWith("https://") || !issuer_.endsWith('/') || authority.size()!=91){setStatus("This build has no trusted licensing server configured. Use an owner development build or a configured customer build.");return;}
    if(busy())return;
    sessionRejected_=false;
    if(resumeRetry_){resumeRetry_=false;restoreSession();return;}
    sessionStore_.clear();remembered_.reset();sessionDeadline_=0;restoringSession_=false;
    resetSession(true);signInReference_=QUuid::createUuid().toString(QUuid::Id128);signInChecks_.clear();signingIn_=true;setStatus("Preparing secure sign-in...");
    const auto generation=epoch_;
    // CNG/TPM IO is performed on a background thread, not the GUI or vision threads.
    ensureDeviceKey([this,generation](bool ready){
        if(generation!=epoch_)return;
        if(!ready){signingIn_=false;setStatus("Protected device key unavailable. No elevation is required; contact support.");return;}
        if(!callback_.listen(QHostAddress::LocalHost,52891)){signingIn_=false;setStatus("Sign-in callback port is busy. Close another Apollo sign-in and retry.");return;}
        setStatus("Waiting for the browser. Complete the email/password form and any remaining steps until it says Return to Apollo. A website-only sign-in does not connect the app.");loginTimeout_.start(180000);oauth_.grant();
    });
}
void AccountClient::signOut(){sessionStore_.clear();remembered_.reset();sessionDeadline_=0;sessionSaved_=false;restoringSession_=resumeRetry_=false;resetSession(false);}
void AccountClient::resetSession(bool preserveStartupProfile){
    activity_.bind({});activityUploading_=false;activityRetryAt_=versionReportAt_=0;
    if(!preserveStartupProfile){++startupGeneration_;startupProfileEnabled_=false;startupProfile_={};}
    ++epoch_;callback_.close();loginTimeout_.stop();oauth_.setToken({});oauth_.setRefreshToken({});lease_.clear();leaseToken_.clear();device_.clear();sharing_=false;
    for(auto reply:network_.findChildren<QNetworkReply*>())reply->abort();
    subject_.clear();message_.clear();email_.clear();pendingProfile_={};overview_={};renewing_=uploading_=false;wasValid_=false;
    signingIn_=redeeming_=activating_=checkingAccount_=accountOffline_=false;accountRefreshAt_=0;
    accountRefreshQueued_=accountActivateQueued_=false;
    scannedThisSession_=false;
    if(!preserveStartupProfile || !collectorStartup_){++collectionGeneration_;collectorTimeout_.stop();collector_.kill();}
    menuLease_.clear();menuChecking_=menuWanted_=menuOpenRequested_=menuWasValid_=false;
    if(swingMenuAccessChanged)swingMenuAccessChanged(false);
    if(authorizationLost)authorizationLost();stopPackage();executionWanted_=false;setStatus("Signed out. Paid execution is stopped.");
}
void AccountClient::post(const QString& path,const QJsonObject& value,Done done){
    request(path,value,std::move(done),false);
}
void AccountClient::requestModelKey(const QJsonObject& request,std::function<void(QByteArray,QString)> done) {
    if(!signedIn() || !executionAllowed() || leaseToken_.isEmpty() || request["product"].toString()!=product_) {
        done({},"A current license and run lease for this script are required to load its model.");return;
    }
    const auto productGeneration=productEpoch_;
    const auto sessionGeneration=epoch_;
    const QJsonObject payload{{"keyId",request["keyId"]},{"product",product_},{"containerSha256",request["containerSha256"]},
        {"manifestSha256",request["manifestSha256"]},{"deviceId",device_},
        {"leaseDigest",QString::fromLatin1(QCryptographicHash::hash(leaseToken_,QCryptographicHash::Sha256).toHex())}};
    signedPost("model-key","api/models/key",payload,[this,payload,productGeneration,sessionGeneration,done=std::move(done)](int status,const QJsonObject& reply) {
        if(productGeneration!=productEpoch_ || sessionGeneration!=epoch_ || !executionAllowed()) {
            done({},"Script authorization changed while loading its model. Retry Start vision.");return;
        }
        if(status!=200) {
            done({},status==404?"Encrypted models need the updated licensing server and owner model registration.":
                "Model access was denied or unavailable. Check this script's license, active PC and connection.");return;
        }
        for(const auto& field:{"keyId","product","containerSha256","manifestSha256"})
            if(reply[field]!=payload[field]) {done({},"The model authorization identity did not match.");return;}
        const auto expiry=reply["expiresAt"].toInteger();
        auto key=QByteArray::fromBase64Encoding(reply["key"].toString().toLatin1(),QByteArray::AbortOnBase64DecodingErrors);
        if(!key || key.decoded.size()!=32 || expiry<=utc() || expiry>lease_.expiry()) {
            key.decoded.fill('\0');done({},"The model authorization response was invalid.");return;
        }
        done(std::move(key.decoded),{});
    });
}
void AccountClient::requestAimGames(std::function<void(QJsonArray,QString)> done){
    if(!signedIn()){done({},"Sign in to load available games.");return;}
    request("api/models/games?clientVersion="+QString::fromLatin1(QUrl::toPercentEncoding(QCoreApplication::applicationVersion())),{},[done=std::move(done)](int status,const QJsonObject& reply){
        if(status!=200){done({},"Could not load games. Check your connection, then click Refresh.");return;}
        if(!reply["games"].isArray()||reply["games"].toArray().size()>64){done({},"The game list is invalid. Retry Refresh.");return;}
        done(reply["games"].toArray(),{});
    },true);
}
void AccountClient::requestModelAssignment(const QString& product,const QString& target,std::function<void(QJsonObject,QString)> done){
    if(!signedIn()||!executionAllowed()||leaseToken_.isEmpty()||product!=product_){done({},"A current license for this script is required to prepare its model.");return;}
    const auto generation=productEpoch_,session=epoch_;const auto nonce=QUuid::createUuid().toString(QUuid::WithoutBraces);
    signedPost("model-assignment","api/models/assignment",{{"product",product},{"target",target},{"deviceId",device_},{"nonce",nonce},
        {"leaseDigest",QString::fromLatin1(QCryptographicHash::hash(leaseToken_,QCryptographicHash::Sha256).toHex())}},
        [this,generation,session,product,target,nonce,done=std::move(done)](int status,const QJsonObject& reply){
        if(generation!=productEpoch_||session!=epoch_||!executionAllowed()){done({},"Authorization changed. Retry Start vision.");return;}
        if(status!=200){done({},status==404?"No approved model is assigned for this game yet.":"Could not check the approved model. Check your license and connection, then retry Start vision.");return;}
        const auto bundle=verifyModelAssignment(reply["token"].toString().toLatin1(),authority,issuer_,device_,keyId_,product,target,nonce,utc());
        if(bundle.isEmpty()){done({},"The model assignment signature or identity could not be verified.");return;}
        done(bundle,{});
    });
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
        if((purpose=="profile" || purpose=="activity") && !sharing_){done(403,{});return;}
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
            if((purpose=="profile" || purpose=="activity") && !sharing_){done(403,{});return;}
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
        finishDeviceSignIn(reply,false);
    });
}
void AccountClient::finishDeviceSignIn(const QJsonObject& reply,bool resumed){
    if(reply["id"].toString().isEmpty() || reply["deviceId"].toString()!=keyId_){signOut();setStatus("Could not verify this registered PC. Sign in again.");return;}
    if(resumed && (reply["session"].toObject()["version"].toInt()!=1 || reply["session"].toObject()["profileDigest"].toString()!=hardwareDigest_)){failResume(false);return;}
    signingIn_=restoringSession_=resumeRetry_=false;loginTimeout_.stop();
    device_=reply["id"].toString();sharing_=profileSharingAllowed(reply["sharingEnabled"].toBool(),reply["policyVersion"].toString(),settings_.value("sharingWithdrawn/"+keyId_,false).toBool());
    if(!sharing_){startupProfileEnabled_=false;startupProfile_={};++collectionGeneration_;collectorTimeout_.stop();collector_.kill();}
    rememberSession(reply["session"].toObject());
    if(!signedIn())return;
    activity_.bind(device_);if(!sharing_)activity_.discard();
    setStatus(resumed?"Saved sign-in verified. Checking your current licenses...":"Signed in successfully. Checking your account...");
    if(!useStartupProfile())collectProfile();
    // Restoration cannot register/assign a new PC or transfer a license.
    refreshAccount(!resumed);
}
void AccountClient::restoreSession(){
    if(busy() || signedIn() || !keyReady_ || hardwareDigest_.isEmpty())return;
    sessionRejected_=false;
    auto saved=sessionStore_.load(issuer_,keyId_,hardwareDigest_,utc());
    if(!saved){sessionStore_.clear();remembered_.reset();return;}
    resetSession(true);remembered_=std::move(saved);restoringSession_=signingIn_=true;sessionSaved_=sessionStore_.save(*remembered_,utc());
    signInReference_=QUuid::createUuid().toString(QUuid::Id128);signInChecks_.clear();
    setStatus("Restoring sign-in. Verifying this PC and connection...");
    loginTimeout_.start(30000);oauth_.setRefreshToken(remembered_->refreshToken);oauth_.refreshTokens();
}
void AccountClient::resumeDevice(){
    loginTimeout_.start(30000);
    signedPost("resume","api/devices/resume",{{"profileDigest",hardwareDigest_}},[this](int status,const QJsonObject& reply){
        if(status!=200){failResume(status==0 || status>=500 || status==429);return;}
        finishDeviceSignIn(reply,true);
    });
}
void AccountClient::failResume(bool retryable){
    // A rotated refresh token may already have arrived before a temporary failure
    // of the device-proof request. Preserve that new token without extending TTL.
    if(retryable)persistSession();else sessionStore_.clear();
    remembered_.reset();sessionDeadline_=0;restoringSession_=false;resumeRetry_=retryable;
    resetSession(true);
    setStatus(retryable?"Could not verify saved sign-in while offline. Reconnect and click Sign in to retry.":"Saved sign-in expired or this PC/connection changed. Sign in again.");
}
void AccountClient::rememberSession(const QJsonObject& description){
    if(description["version"].toInt()!=1 || description["profileDigest"].toString()!=hardwareDigest_ || hardwareDigest_.isEmpty()){
        remembered_.reset();sessionDeadline_=0;sessionStore_.clear();return;
    }
    RememberedSession record{issuer_,keyId_,hardwareDigest_,oauth_.refreshToken(),description["authenticatedAt"].toInteger(),description["expiresAt"].toInteger(),utc()};
    if(!validRememberedSession(record,issuer_,keyId_,hardwareDigest_,utc()) ||
       (remembered_ && (record.authenticatedAt!=remembered_->authenticatedAt || record.expiresAt!=remembered_->expiresAt))){signOut();return;}
    remembered_=std::move(record);sessionDeadline_=mono()+qMax<qint64>(0,remembered_->expiresAt-utc())*1000;
    persistSession();
}
void AccountClient::persistSession(){
    if(!remembered_ || oauth_.refreshToken().isEmpty())return;
    remembered_->refreshToken=oauth_.refreshToken();
    sessionSaved_=sessionStore_.save(*remembered_,utc());if(!sessionSaved_)sessionStore_.clear();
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
    if(remembered_ && !restoringSession_ && (utc()>=remembered_->expiresAt || (sessionDeadline_ && mono()>=sessionDeadline_))){
        signOut();setStatus("Your saved sign-in has expired. Sign in again to continue.");return;
    }
    if(menuWasValid_ && !swingMenuAllowed()) {menuWasValid_=false;if(swingMenuAccessChanged)swingMenuAccessChanged(false);}
    if(menuWanted_ && signedIn() && mono()>=menuRenewAt_)requestSwingMenu(false);
    const bool valid=lease_.valid(packageHash_,utc(),mono());
    if(wasValid_ && !valid){wasValid_=false;if(authorizationLost)authorizationLost();stopPackage();setStatus("Script access expired. Paid execution and scheduled output have stopped.");}
    if(!device_.isEmpty() && mono()>=renewAt_)renew();
    if(signedIn() && mono()>=accountRefreshAt_)refreshAccount();
    if(sharing_ && !uploading_ && mono()>=profileRetryAt_){if(!pendingProfile_.isEmpty())uploadProfile();else collectProfile();}
    if(sharing_ && signedIn()){activity_.persist();if(!activityUploading_ && mono()>=activityRetryAt_)reportActivity();}
}
void AccountClient::recordSwingTrigger(std::span<const std::uint8_t> packet){
    if(sharing_ && signedIn() && product_=="auto-swing" && executionAllowed())activity_.observe(packet);
}
void AccountClient::reportActivity(){
    if(!sharing_ || !signedIn())return;
    const auto entry=(product_=="auto-swing" && executionAllowed())?activity_.pending():std::optional<ActivityJournal::Entry>{};
    activityRetryAt_=mono()+30'000;
    if(!entry && mono()<versionReportAt_)return;
    const auto version=QCoreApplication::applicationVersion();if(version.isEmpty())return;
    QJsonObject payload{{"deviceId",device_},{"apolloVersion",version},{"counterId",entry?entry->id:QUuid().toString(QUuid::WithoutBraces)},
        {"totalSwings",entry?entry->total:0}};
    if(entry)payload["leaseDigest"]=QString::fromLatin1(QCryptographicHash::hash(leaseToken_,QCryptographicHash::Sha256).toHex());
    activityUploading_=true;
    signedPost("activity","api/activity",payload,[this,entry](int status,const QJsonObject& reply){
        activityUploading_=false;if(!sharing_)return;
        if(status==200){if(entry)activity_.acknowledge(*entry,reply["acceptedTotal"].toInteger(-1));versionReportAt_=mono()+600'000;}
        else activityRetryAt_=mono()+((status==404 || status==400)?600'000:60'000);
        // Telemetry failure never alters a lease, signs out, or interrupts output.
    });
}
void AccountClient::collectProfile(bool ticketRefresh){
    if(!sharing_ || !signedIn() || collector_.state()!=QProcess::NotRunning)return;
    const auto last=settings_.value("lastProfileUtc/"+device_,0).toLongLong();
    // Startup checks use a daily refresh; ticket submissions deliberately bypass this throttle.
    if(scannedThisSession_ && !ticketRefresh && utc()-last<86400 && utc()>=last){profileRetryAt_=mono()+60000;return;}
    startProfileCollector(false);
}
void AccountClient::startProfileCollector(bool startup){
    if(collector_.state()!=QProcess::NotRunning)return;
    if(startup){if(!startupProfileEnabled_ || !keyReady_ || settings_.value("sharingWithdrawn/"+keyId_,false).toBool())return;}
    else if(!sharing_ || !signedIn())return;
    QString path=QCoreApplication::applicationDirPath()+"/support/collect-profile.ps1";
    if(!QFileInfo::exists(path))path=QCoreApplication::applicationDirPath()+"/../tools/support/collect-profile.ps1";
    profileRetryAt_=mono()+60000;
    scannedThisSession_=true;collectorEpoch_=epoch_;collectorStartup_=startup;collectorGeneration_=++collectionGeneration_;
    const auto context=profileContext?profileContext():QJsonObject{};
    QStringList arguments{"-NoProfile","-NonInteractive","-ExecutionPolicy","Bypass","-File",path};
    for(const auto& pair:QList<QPair<QString,QString>>{{"-PythonPath","_pythonExecutable"},{"-ModelPath","_modelPath"},{"-CaptureName","_captureName"}}){
        const auto value=context[pair.second].toString();if(!value.isEmpty())arguments<<pair.first<<value;
    }
    collectorTimeout_.start();collector_.start("powershell.exe",arguments);
}
void AccountClient::collectedProfile(int code,const QByteArray& output){
    if(collectorGeneration_!=collectionGeneration_)return;
    const bool startup=collectorStartup_ && startupProfileEnabled_;
    if(collectorEpoch_!=epoch_ && !startup)return;
    if(code==0 && (startup || sharing_)){
        auto profile=profileSnapshot(output,profileContext?profileContext():QJsonObject{},QDateTime::currentDateTimeUtc());
        if(!profile.isEmpty()){
            const auto digest=sessionProfileDigest(profile);
            if(remembered_ && !hardwareDigest_.isEmpty() && digest!=hardwareDigest_){signOut();setStatus("Your PC details changed. Sign in again.");return;}
            hardwareDigest_=digest;
            if(startup){startupProfile_=std::move(profile);useStartupProfile();}
            else queueProfile(std::move(profile));
            if(!restoreAttempted_ && !busy() && !signedIn()){
                restoreAttempted_=true;restoreSession();
            }
            return;
        }
    }
    if(!subject_.isEmpty())sendTicket();
}
bool AccountClient::useStartupProfile(){
    if(!sharing_ || !signedIn() || startupProfile_.isEmpty())return false;
    auto profile=std::exchange(startupProfile_,{});startupProfileEnabled_=false;
    if(!freshProfileSnapshot(profile,QDateTime::currentDateTimeUtc()))return false;
    scannedThisSession_=true;queueProfile(std::move(profile));return true;
}
void AccountClient::queueProfile(QJsonObject profile){
    if(!sharing_ || !signedIn() || profile.isEmpty())return;
    profile["deviceId"]=device_;pendingProfile_=std::move(profile);
    auto stable=pendingProfile_;stable.remove("collectedAt");stable.remove("events");
    profileFingerprint_=QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(stable).toJson(QJsonDocument::Compact),QCryptographicHash::Sha256).toHex());
    const auto last=settings_.value("lastProfileUtc/"+device_,0).toLongLong();
    if(subject_.isEmpty() && utc()>=last && utc()-last<86400 && settings_.value("profileFingerprint/"+device_).toString()==profileFingerprint_){pendingProfile_={};return;}
    if(subject_.isEmpty() && utc()>=last && utc()-last<3600){profileRetryAt_=mono()+(3600-(utc()-last))*1000;return;}
    uploadProfile();
}
void AccountClient::uploadProfile(){
    if(uploading_ || !sharing_ || !signedIn() || !keyReady_ || pendingProfile_.isEmpty())return;uploading_=true;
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
    activity_.discard();
    sessionStore_.clear();remembered_.reset();sessionDeadline_=0;
    ++startupGeneration_;startupProfileEnabled_=false;startupProfile_={};
    sharing_=false;pendingProfile_={};++collectionGeneration_;collectorTimeout_.stop();collector_.kill();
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
        activity_.bind(device_);activityRetryAt_=versionReportAt_=0;
        setStatus("Technical-profile policy accepted. You can now enter your license key.");collectProfile();renewAt_=0;refreshAccount(true);
    });
}
}
