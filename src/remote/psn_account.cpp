#include "psn_account.h"
#include <QElapsedTimer>
#include <QEventLoop>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QTimer>
#include <QUrlQuery>
#include <QtEndian>

namespace apollo::remote {
namespace {
// Public native-client protocol identifiers, referenced from chiaki-ng v1.10.0
// gui/include/psnaccountid.h. Not an Apollo/customer secret or an Apollo OAuth
// application registration. See docs/apollo-native-remote-play.md provenance.
constexpr auto clientId="ba495a24-818c-472b-b12d-ff231c1b5745";
constexpr auto clientCredential="mvaiZkRsAsI1IBkY";
constexpr auto redirect="https://remoteplay.dl.playstation.net/remoteplay/redirect";
constexpr auto tokenEndpoint="https://auth.api.sonyentertainmentnetwork.com/2.0/oauth/token";
constexpr auto scope="psn:clientapp referenceDataService:countryConfig.read pushNotification:webSocket.desktop.connect sessionManager:remotePlaySession.system.update";
std::optional<QJsonObject> request(QNetworkAccessManager& manager,const QUrl& url,const QByteArray& body,
                                 const std::atomic_bool& cancel,QString& error) {
    if(cancel){error="PlayStation sign-in canceled.";return {};}
    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
    request.setHeader(QNetworkRequest::ContentTypeHeader,"application/x-www-form-urlencoded");
    request.setRawHeader("Authorization","Basic "+(QByteArray(clientId)+":"+clientCredential).toBase64());
    request.setTransferTimeout(15000);
    auto* reply=body.isEmpty()?manager.get(request):manager.post(request,body);
    reply->setReadBufferSize(65537);
    QEventLoop loop;QTimer poll;QElapsedTimer elapsed;elapsed.start();QByteArray bytes;bool bounded=false;
    QObject::connect(reply,&QNetworkReply::readyRead,&loop,[&]{
        bytes+=reply->readAll();if(bytes.size()>65536){bounded=true;reply->abort();}
    });
    QObject::connect(reply,&QNetworkReply::finished,&loop,&QEventLoop::quit);
    QObject::connect(&poll,&QTimer::timeout,&loop,[&]{if(cancel||elapsed.elapsed()>15000){reply->abort();loop.quit();}});
    poll.start(50);if(!reply->isFinished())loop.exec();poll.stop();bytes+=reply->readAll();
    const auto networkError=reply->error();const auto status=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const bool ok=!cancel&&!bounded&&bytes.size()<=65536&&networkError==QNetworkReply::NoError&&status==200;
    reply->deleteLater();
    auto document=ok?QJsonDocument::fromJson(bytes):QJsonDocument{};bytes.fill('\0');
    if(!ok||!document.isObject()){
        if(cancel)error="PlayStation sign-in canceled.";
        else if(networkError==QNetworkReply::SslHandshakeFailedError)error="Could not verify the secure PlayStation connection. Check the Mac's date/time and network, then retry.";
        else if(status==400||status==401)error="That PlayStation sign-in expired or was rejected. Start sign-in again and complete it once.";
        else if(networkError==QNetworkReply::HostNotFoundError||networkError==QNetworkReply::ConnectionRefusedError)error="This computer could not reach PlayStation's sign-in service. Check its internet connection and retry.";
        else error="PlayStation could not verify that sign-in. Start sign-in again; check your connection if it keeps failing.";
        return {};
    }
    return document.object();
}
}
QUrl psnAuthorizationUrl(const QString& state) {
    QUrl url("https://auth.api.sonyentertainmentnetwork.com/2.0/oauth/authorize");QUrlQuery query;
    for(const auto& item:QList<QPair<QString,QString>>{{"service_entity","urn:service-entity:psn"},{"response_type","code"},{"client_id",clientId},
        {"redirect_uri",redirect},{"scope",scope},{"request_locale","en_US"},{"ui","pr"},{"service_logo","ps"},{"layout_type","popup"},
        {"smcid","remoteplay"},{"prompt","always"},{"PlatformPrivacyWs1","minimal"},{"state",state}})query.addQueryItem(item.first,item.second);
    url.setQuery(query);return url;
}
std::optional<QString> psnAuthorizationCode(const QString& callback,const QString& state,QString& error) {
    error="Paste the final PlayStation redirect address from the sign-in opened here.";
    if(callback.size()>8192||state.isEmpty())return {};
    const QUrl url(callback,QUrl::StrictMode);
    if(!url.isValid()||url.scheme()!="https"||url.host()!="remoteplay.dl.playstation.net"||url.port(-1)!=-1||
        !url.userInfo().isEmpty()||url.path()!="/remoteplay/redirect"||url.hasFragment())return {};
    const QUrlQuery query(url);int codes=0,states=0;
    for(const auto& item:query.queryItems()){codes+=item.first=="code";states+=item.first=="state";}
    const auto code=query.queryItemValue("code",QUrl::FullyDecoded);
    if(codes!=1||states!=1||query.queryItemValue("state",QUrl::FullyDecoded)!=state||query.hasQueryItem("error")||code.isEmpty()||code.size()>2048)return {};
    for(auto c:code)if(c.unicode()<33||c.unicode()>126)return {};
    error.clear();return code;
}
std::optional<QByteArray> psnAccountId(const QString& decimal) {
    if(decimal.isEmpty()||decimal.size()>20)return {};
    for(auto c:decimal)if(c<'0'||c>'9')return {};
    bool ok=false;const auto number=decimal.toULongLong(&ok);if(!ok||!number)return {};
    QByteArray bytes(8,Qt::Uninitialized);qToLittleEndian<quint64>(number,bytes.data());return bytes;
}
std::optional<QByteArray> psnAccountFromCode(QString code,const std::atomic_bool& cancel,QString& error) {
    error.clear();QNetworkAccessManager manager;
    auto body=QByteArray("grant_type=authorization_code&code=")+QUrl::toPercentEncoding(code)+
        "&redirect_uri="+QUrl::toPercentEncoding(redirect)+"&scope="+QUrl::toPercentEncoding(scope);code.fill(QChar('\0'));
    auto token=request(manager,QUrl(tokenEndpoint),body,cancel,error);body.fill('\0');
    if(!token)return {};
    auto access=token->value("access_token").toString();token->remove("access_token");token->remove("refresh_token");
    if(access.isEmpty()||access.size()>4096){error="PlayStation returned no usable account token. Try signing in again.";return {};}
    QUrl info(QString(tokenEndpoint)+"/"+QString::fromLatin1(QUrl::toPercentEncoding(access)));access.fill(QChar('\0'));
    auto result=request(manager,info,{},cancel,error);info.clear();if(!result)return {};
    auto id=psnAccountId(result->value("user_id").toString());
    if(!id)error="PlayStation returned an invalid account ID. Try signing in again.";
    return id;
}
}
