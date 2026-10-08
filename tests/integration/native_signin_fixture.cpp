#include "licensing/account_client.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QSslConfiguration>
#include <QTemporaryDir>
#include <QUuid>
#include <iostream>

// Private anonymous pipes carry ONLY synthetic test URLs. Never print a code,
// token, URL, password or Qt's raw network warnings to the test logs/artifacts.
static void send(const QJsonObject& value) {
    std::cout << QJsonDocument(value).toJson(QJsonDocument::Compact).constData() << std::endl;
}
namespace apollo::licensing {
struct AccountClientTestAccess {
    static bool start(AccountClient& c, const QString& origin) {
        c.signOut(); c.timer_.stop(); c.issuer_=origin;c.signInReference_=QUuid::createUuid().toString(QUuid::Id128);
        if(!c.key_->open("Apollo.AutomatedTest.NativeSignIn."+QUuid::createUuid().toString(),true))return false;
        c.keyReady_=true;c.publicSpki_=c.key_->publicSpki();c.keyId_=c.key_->id();c.protection_=c.key_->protection();
        c.oauth_.setAuthorizationUrl(QUrl(origin+"connect/authorize"));c.oauth_.setTokenUrl(QUrl(origin+"connect/token"));
        QObject::disconnect(&c.oauth_,&QAbstractOAuth::authorizeWithBrowser,&c,nullptr);
        QObject::connect(&c.oauth_,&QAbstractOAuth::authorizeWithBrowser,&c,[](const QUrl& url){send({{"authorize",url.toString(QUrl::FullyEncoded)}});});
        QObject::connect(&c.network_,&QNetworkAccessManager::finished,&c,[](QNetworkReply* r){
            send({{"path",r->url().path()},{"http",r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt()},{"networkError",int(r->error())}});
        });
        if(!c.callback_.listen(QHostAddress::LocalHost,0))return false;
        c.signingIn_=true;c.loginTimeout_.start();c.oauth_.grant();return true;
    }
    static void suppressCollection(AccountClient& c) {
        // No real machine diagnostics: isolated settings throttle collection.
        c.scannedThisSession_=true;
        if(!c.device_.isEmpty())c.settings_.setValue("lastProfileUtc/"+c.device_,QDateTime::currentSecsSinceEpoch());
    }
    static bool cleanup(AccountClient& c) {c.signOut();return c.key_->deleteTestKey();}
};
}
int main(int argc,char** argv) {
    QCoreApplication app(argc,argv);
    qInstallMessageHandler([](QtMsgType,const QMessageLogContext&,const QString&){});
    if(qEnvironmentVariable("APOLLO_TEST_DATABASE_IS_DISPOSABLE")!="true")return 2;
    std::string input;if(!std::getline(std::cin,input) || input.size()>16384)return 2;
    const auto config=QJsonDocument::fromJson(QByteArray::fromStdString(input)).object();
    const QUrl origin(config["origin"].toString());
    if(origin.scheme()!="https" || origin.host()!="127.0.0.1" || origin.port()<1024 || origin.path()!="/" || origin.hasQuery() || !origin.userInfo().isEmpty())return 2;
    const auto certs=QSslCertificate::fromData(config["certificate"].toString().toUtf8());
    if(certs.size()!=1)return 2;
    auto tls=QSslConfiguration::defaultConfiguration();tls.setCaCertificates(certs);tls.setPeerVerifyMode(QSslSocket::VerifyPeer);QSslConfiguration::setDefaultConfiguration(tls);
    QTemporaryDir settings;if(!settings.isValid())return 2;
    apollo::licensing::AccountClient client(settings.path());
    using Access=apollo::licensing::AccountClientTestAccess;
    bool reported=false;
    client.changed=[&]{
        Access::suppressCollection(client);
        if(client.signedIn() && !client.accountEmail().isEmpty() && !reported){
            reported=true;send({{"signedIn",true},{"email",client.accountEmail()},{"deviceId",client.deviceId()},{"executionAllowed",client.executionAllowed()}});
            QTimer::singleShot(0,&app,[&]{app.exit(0);});
        }else if(!client.signingIn() && !client.signedIn() && !reported && client.status().contains("failed",Qt::CaseInsensitive)){
            reported=true;send({{"signedIn",false},{"failure","oauth_failed"}});QTimer::singleShot(0,&app,[&]{app.exit(1);});
        }
    };
    if(!Access::start(client,origin.toString()))return 2;
    QTimer::singleShot(40000,&app,[&]{send({{"signedIn",false},{"failure","timeout"}});app.exit(1);});
    const int result=app.exec();client.changed={};
    if(!Access::cleanup(client))return 3;
    return result;
}
