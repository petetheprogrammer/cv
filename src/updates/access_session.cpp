#include "access_session.h"
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QtConcurrent>
#ifdef Q_OS_WIN
#include <windows.h>
#include <sddl.h>
#include <aclapi.h>
#endif

namespace apollo::updates {
bool validAccessSettings(const QUrl& feed, const AccessSettings& settings) {
    return feed.isValid() && feed.scheme()=="https" && !feed.host().isEmpty() &&
        feed.userInfo().isEmpty() && !feed.hasFragment() && !feed.hasQuery() && feed.port(443)==443 &&
        QRegularExpression("\\A[a-z0-9][a-z0-9-]{0,62}\\z").match(settings.team).hasMatch() &&
        QRegularExpression("\\A[a-f0-9]{64}\\z").match(settings.audience).hasMatch();
}
bool sameUpdateOrigin(const QUrl& feed,const QUrl& target) {
    return target.isValid() && target.scheme()=="https" && target.userInfo().isEmpty() &&
        !target.hasFragment() && !target.hasQuery() && feed.scheme()==target.scheme() &&
        !feed.host().isEmpty() && feed.host()==target.host() && feed.port(443)==target.port(443);
}
qint64 accessTokenExpiry(const QByteArray& token,const AccessSettings& settings,qint64 now) {
    if(token.isEmpty() || token.size()>16384 || !QRegularExpression("\\A[A-Za-z0-9_-]+\\.[A-Za-z0-9_-]+\\.[A-Za-z0-9_-]+\\z").match(QString::fromLatin1(token)).hasMatch())return 0;
    const auto parts=token.split('.');
    const auto header=QJsonDocument::fromJson(QByteArray::fromBase64(parts[0],QByteArray::Base64UrlEncoding)).object();
    const auto payload=QJsonDocument::fromJson(QByteArray::fromBase64(parts[1],QByteArray::Base64UrlEncoding)).object();
    if(header["alg"]!="RS256" || payload["iss"]!=QString("https://%1.cloudflareaccess.com").arg(settings.team))return 0;
    bool audience=payload["aud"].isString() && payload["aud"].toString()==settings.audience;
    for(const auto& item:payload["aud"].toArray())if(item.toString()==settings.audience)audience=true;
    const auto expiry=payload["exp"].toInteger();
    if(!audience || expiry<=now+30 || expiry>now+86400+300 || payload["nbf"].toInteger()>now+30 || payload["iat"].toInteger()>now+30)return 0;
    return expiry;
}
bool protectAccessDirectory(const QString& directory) {
#ifdef Q_OS_WIN
    const auto path=QDir::toNativeSeparators(QFileInfo(directory).absoluteFilePath());
    // Refuse redirected ancestors before any credential cache is created.
    for(auto at=path; !at.isEmpty();) {
        const auto attrs=GetFileAttributesW(reinterpret_cast<LPCWSTR>(at.utf16()));
        if(attrs==INVALID_FILE_ATTRIBUTES || (attrs&FILE_ATTRIBUTE_REPARSE_POINT))return false;
        const auto parent=QFileInfo(at).dir().absolutePath();
        if(QDir::toNativeSeparators(parent)==at)break;
        at=QDir::toNativeSeparators(parent);
    }
    HANDLE token{};if(!OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY,&token))return false;
    DWORD size{};GetTokenInformation(token,TokenUser,nullptr,0,&size);
    QByteArray user(size,0);const bool got=GetTokenInformation(token,TokenUser,user.data(),size,&size);CloseHandle(token);
    if(!got)return false;
    LPWSTR sid{};if(!ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(user.data())->User.Sid,&sid))return false;
    const auto sddl=QString("D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;%1)").arg(QString::fromWCharArray(sid));LocalFree(sid);
    PSECURITY_DESCRIPTOR descriptor{};
    if(!ConvertStringSecurityDescriptorToSecurityDescriptorW(reinterpret_cast<LPCWSTR>(sddl.utf16()),SDDL_REVISION_1,&descriptor,nullptr))return false;
    PACL acl{};BOOL present{},defaulted{};const bool gotAcl=GetSecurityDescriptorDacl(descriptor,&present,&acl,&defaulted);
    const auto result=gotAcl&&present ? SetNamedSecurityInfoW(const_cast<LPWSTR>(reinterpret_cast<LPCWSTR>(path.utf16())),SE_FILE_OBJECT,DACL_SECURITY_INFORMATION|PROTECTED_DACL_SECURITY_INFORMATION,nullptr,nullptr,acl,nullptr) : ERROR_INVALID_DATA;
    LocalFree(descriptor);return result==ERROR_SUCCESS;
#else
    Q_UNUSED(directory);return false;
#endif
}
AccessSession::AccessSession(QUrl feed,AccessSettings settings,QString helper,QObject* parent)
    :QObject(parent),feed_(std::move(feed)),settings_(std::move(settings)),helper_(std::move(helper)) {
    timeout_.setSingleShot(true);timeout_.setInterval(180000);
    connect(&timeout_,&QTimer::timeout,this,&AccessSession::cancel);
    connect(&helperCheck_,&QFutureWatcher<bool>::finished,this,[this]{
        if(!busy_)return;
        if(cancelled_ || !helperCheck_.result()){complete(false);return;}
        launch();
    });
    connect(&process_,&QProcess::readyReadStandardOutput,this,[this]{
        output_+=process_.readAllStandardOutput();
        if(output_.size()>16384)cancel();
    });
    // Browser-transfer URLs and diagnostic output can be sensitive. Never display/log them.
    connect(&process_,&QProcess::readyReadStandardError,this,[this]{process_.readAllStandardError();});
    connect(&process_,&QProcess::errorOccurred,this,[this](QProcess::ProcessError error){if(error==QProcess::FailedToStart)complete(false);});
    connect(&process_,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),this,[this](int code,QProcess::ExitStatus status){
        if(!busy_)return;
        output_+=process_.readAllStandardOutput();process_.readAllStandardError();
        const auto candidate=output_.trimmed();
        const auto now=QDateTime::currentSecsSinceEpoch();
        const auto expiry=cancelled_ ? 0 : accessTokenExpiry(candidate,settings_,now);
        if(code!=0 || status!=QProcess::NormalExit || !expiry){complete(false);return;}
        token_=candidate;expires_=expiry;deadline_=QDeadlineTimer((expiry-now)*1000);complete(true);
    });
}
AccessSession::~AccessSession(){
    busy_=false;timeout_.stop();process_.disconnect(this);helperCheck_.disconnect(this);
    if(process_.state()!=QProcess::NotRunning){process_.kill();process_.waitForFinished(2000);}
    helperCheck_.waitForFinished();forget();
}
bool AccessSession::valid() const{return !token_.isEmpty() && expires_>QDateTime::currentSecsSinceEpoch()+5 && !deadline_.hasExpired();}
QByteArray AccessSession::headerFor(const QUrl& target) const {return valid()&&sameUpdateOrigin(feed_,target) ? token_ : QByteArray{};}
void AccessSession::forget(){token_.fill('\0');token_.clear();expires_=0;}
void AccessSession::start(){
    if(busy_)return;
    forget();busy_=true;cancelled_=false;output_.clear();timeout_.start();
    if(!validAccessSettings(feed_,settings_)){complete(false);return;}
    const auto helper=helper_;
    helperCheck_.setFuture(QtConcurrent::run([helper]{
        if(!QFileInfo(helper).isAbsolute() || QFileInfo(helper).isSymLink())return false;
        QFile file(helper);QCryptographicHash hash(QCryptographicHash::Sha256);
        return file.open(QIODevice::ReadOnly)&&hash.addData(&file)&&hash.result().toHex()==accessHelperSha256;
    }));
}
void AccessSession::launch(){
    scratch_=std::make_unique<QTemporaryDir>(QDir::tempPath()+"/ApolloUpdateAccess-XXXXXX");
    if(!scratch_->isValid() || !protectAccessDirectory(scratch_->path())){complete(false);return;}
    // An allowlisted child environment prevents existing Cloudflare tokens, account
    // certificates, proxy credentials and unrelated cloud credentials being inherited.
    // Only this child's USERPROFILE changes; never change the owner's HOME/profile.
    QProcessEnvironment env;
    // Preserve browser cache locations: overriding these with the helper profile
    // can make the launched browser leave locked cache files in our token scratch.
    for(const auto* name:{"SystemRoot","WINDIR","SystemDrive","COMSPEC","LOCALAPPDATA","APPDATA","TEMP","TMP"})
        if(qEnvironmentVariableIsSet(name))env.insert(name,qEnvironmentVariable(name));
    env.insert("PATH",qEnvironmentVariable("SystemRoot")+"\\System32");
    env.insert("USERPROFILE",QDir::toNativeSeparators(scratch_->path()));
    process_.setProcessEnvironment(env);process_.setWorkingDirectory(scratch_->path());
#ifdef Q_OS_WIN
    process_.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* args){args->flags|=CREATE_NO_WINDOW;});
#endif
    process_.start(helper_,{"access","login","--no-verbose","--app",feed_.toString(QUrl::FullyEncoded)});
}
void AccessSession::cancel(){
    if(!busy_)return;cancelled_=true;timeout_.stop();forget();
    if(process_.state()!=QProcess::NotRunning){process_.kill();return;}
    if(!helperCheck_.isRunning())complete(false);
}
void AccessSession::complete(bool success){
    if(!busy_)return;
    timeout_.stop();busy_=false;
    if(!success)forget();
    output_.fill('\0');output_.clear();
    // Only the uniquely-created helper profile is removed, after its process exits.
    scratch_.reset();emit finished(success);
}
}
