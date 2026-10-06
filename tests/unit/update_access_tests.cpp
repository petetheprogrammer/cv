#include "updates/controller.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QTimer>
#include <iostream>
using namespace apollo::updates;
int checks=0;
void check(bool ok,const char* why){++checks;if(!ok){std::cerr<<why<<'\n';std::exit(1);}}
int main(int argc,char** argv){
    QCoreApplication app(argc,argv);QTemporaryDir temp;check(temp.isValid(),"isolated fixture");
    const QUrl feed("https://updates.example.test/manifest.json");const AccessSettings settings{"test-team",QString(64,'a')};
    check(validAccessSettings(feed,settings),"explicit HTTPS private origin");
    for(const auto* bad:{"http://updates.example.test/manifest.json","https://u:p@updates.example.test/manifest.json","https://updates.example.test:444/manifest.json","https://updates.example.test/manifest.json?token=x","https://updates.example.test/manifest.json#fragment"})
        check(!validAccessSettings(QUrl(bad),settings),"unsafe access URL rejected");
    check(!validAccessSettings(feed,{"../team",settings.audience}),"unsafe team rejected");
    check(!validAccessSettings(feed,{settings.team,"invalid"}),"invalid audience rejected");
    check(sameUpdateOrigin(feed,QUrl("https://updates.example.test:443/package.nupkg")),"same HTTPS origin");
    for(const auto* bad:{"https://other.example.test/package","http://updates.example.test/package","https://updates.example.test:444/package","https://updates.example.test.evil.test/package","https://updates.example.test@evil.test/package","https://updates.example.test/package?token=x","https://updates.example.test/package#x"})
        check(!sameUpdateOrigin(feed,QUrl(bad)),"no credential cross-origin/query/fragment forwarding");
    const auto now=QDateTime::currentSecsSinceEpoch();
    QJsonObject header{{"alg","RS256"}};
    QJsonObject claims{{"iss","https://test-team.cloudflareaccess.com"},{"aud",QJsonArray{settings.audience}},{"exp",now+3600},{"iat",now},{"nbf",now}};
    const auto encode=[](const QJsonObject& value){return QJsonDocument(value).toJson(QJsonDocument::Compact).toBase64(QByteArray::Base64UrlEncoding|QByteArray::OmitTrailingEquals);};
    // Synthetic scope-parser inputs ONLY. These are not signed or authentication
    // evidence; the actual Access edge verifies the real helper-issued session.
    const auto token=[&](const QJsonObject& value){return encode(header)+'.'+encode(value)+".dGVzdA";};
    check(accessTokenExpiry(token(claims),settings,now)==now+3600,"bounded session scope parsed");
    auto scalar=claims;scalar["aud"]=settings.audience;
    check(accessTokenExpiry(token(scalar),settings,now)==now+3600,"string audience parsed");
    const auto reject=[&](const char* field,QJsonValue value,const char* why){auto changed=claims;changed[field]=value;check(!accessTokenExpiry(token(changed),settings,now),why);};
    reject("iss","https://evil.test","wrong issuer rejected");reject("aud",QJsonArray{QString(64,'b')},"wrong app rejected");
    reject("exp",now,"expiry rejected");reject("exp",now+10,"about-to-expire rejected");reject("exp",now+90000,"excessive lifetime rejected");
    reject("exp","99999999999","non-numeric expiry rejected");reject("nbf",now+100,"future session rejected");reject("iat",now+100,"future issuance rejected");
    header["alg"]="none";check(!accessTokenExpiry(token(claims),settings,now),"unsigned algorithm rejected");header["alg"]="RS256";
    check(!accessTokenExpiry(QByteArray(16385,'a'),settings,now),"token size limit");
    check(!accessTokenExpiry(token(claims)+"\r\nHeader: value",settings,now),"header injection rejected");
    check(!accessTokenExpiry("not.a.token",settings,now),"malformed token rejected");
    check(protectAccessDirectory(temp.path()),"credential scratch ACL protected without elevation");
    check(!protectAccessDirectory(temp.filePath("absent")),"missing scratch rejected");
    Config config{feed,QByteArray(91,'x'),"1.0.0","staging",temp.path(),temp.path(),false,settings};
    Controller controller(config);check(controller.configured(),"staging private build configured");
    controller.check();check(controller.state()==Controller::State::SignInRequired,"no anonymous request or automatic browser sign-in");
    QEventLoop loop;bool failedSafely=false;
    QObject::connect(&controller,&Controller::changed,&loop,[&]{if(controller.state()==Controller::State::SignInRequired){failedSafely=true;loop.quit();}});
    controller.signIn();check(controller.state()==Controller::State::SigningIn,"asynchronous explicit sign-in");
    QTimer::singleShot(10000,&loop,&QEventLoop::quit);loop.exec();check(failedSafely,"missing helper fails closed without token/browser");
    controller.signIn();controller.cancel();check(controller.state()==Controller::State::Idle,"sign-in cancellation leaves installed app unchanged");
    config.channel="stable";Controller stable(config);check(!stable.configured(),"owner Access config rejected in stable release");
    config.channel="staging";config.access.audience.clear();Controller incomplete(config);check(!incomplete.configured(),"partial access configuration fails closed");
    QFile forged(temp.filePath("cloudflared-access.exe"));check(forged.open(QIODevice::WriteOnly)&&forged.write("not executable")>0,"write invalid helper fixture");forged.close();
    AccessSession session(feed,settings,forged.fileName());bool rejected=false;QEventLoop invalidLoop;
    QObject::connect(&session,&AccessSession::finished,&invalidLoop,[&](bool ok){rejected=!ok;invalidLoop.quit();});session.start();
    QTimer::singleShot(10000,&invalidLoop,&QEventLoop::quit);invalidLoop.exec();check(rejected,"modified helper rejected before execution");
    check(session.headerFor(feed).isEmpty()&&!session.valid(),"failed authentication never yields credentials");
    std::cout<<checks<<" private update access checks passed.\n";
}
