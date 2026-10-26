#include "licensing/session_store.h"
#include "licensing/account_client.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QThread>
#include <QUuid>
#include <cstdlib>
#include <iostream>
namespace {
int checks{};
void check(bool value,const char* message){++checks;if(!value){std::cerr<<message<<'\n';std::exit(1);}}
template<class F>bool until(F f){QElapsedTimer clock;clock.start();while(!f()&&clock.elapsed()<4000){QCoreApplication::processEvents();QThread::msleep(1);}return f();}
struct HttpRequest{QTcpSocket* socket;QByteArray headers,body;};
HttpRequest receive(QTcpServer& server,const char* context){
    check(until([&]{return server.hasPendingConnections();}),context);
    auto socket=server.nextPendingConnection();QByteArray bytes;int end=-1,length=0;
    check(until([&]{
        bytes+=socket->readAll();end=bytes.indexOf("\r\n\r\n");if(end<0)return false;
        for(const auto& line:bytes.first(end).split('\n'))if(line.toLower().startsWith("content-length:"))length=line.mid(15).trimmed().toInt();
        return bytes.size()>=end+4+length;
    }),"complete bounded local HTTP request");
    return {socket,bytes.first(end),bytes.mid(end+4,length)};
}
void respond(HttpRequest& request,const QJsonObject& value){
    const auto body=QJsonDocument(value).toJson(QJsonDocument::Compact);
    request.socket->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: "+QByteArray::number(body.size())+"\r\n\r\n"+body);
    request.socket->disconnectFromHost();
}
}
namespace apollo::licensing {
struct AccountClientTestAccess{
    static void key(AccountClient& c,const std::shared_ptr<DeviceKey>& key){c.key_=key;}
    static void skipIndependentProfileScan(AccountClient& c,qint64 now){c.scannedThisSession_=true;c.settings_.setValue("lastProfileUtc/session-test-device",now);}
    static void restore(AccountClient& c,const RememberedSession& record,quint16 port){
        c.timer_.stop();c.keyReady_=true;c.keyId_=record.deviceKey;c.hardwareDigest_=record.profileDigest;c.issuer_=record.issuer;
        c.oauth_.setTokenUrl(QUrl(QString("http://127.0.0.1:%1/connect/token").arg(port)));c.restoreSession();
    }
};
}
int main(int argc,char** argv){
    QCoreApplication app(argc,argv);using namespace apollo::licensing;
    const auto now=QDateTime::currentSecsSinceEpoch();
    QJsonObject profile{{"windowsVersion","10.0"},{"windowsBuild","test"},{"architecture","64-bit"},{"cpu","test cpu"},{"gpu","test gpu"},{"gpuDriver","test driver"},{"ramBytes",32000000000LL}};
    const auto fingerprint=sessionProfileDigest(profile);check(fingerprint.size()==64,"complete PC details yield a bounded fingerprint");
    profile["scriptId"]="aim-engine";profile["modelId"]="another-model";profile["captureConfiguration"]="1920x1080";
    check(sessionProfileDigest(profile)==fingerprint,"switching scripts, model and capture settings does not change PC identity");
    profile["gpuDriver"]="new driver";check(sessionProfileDigest(profile)!=fingerprint,"changed PC details require a new sign-in");
    profile["cpu"]="unknown";check(sessionProfileDigest(profile).isEmpty(),"unknown hardware cannot silently satisfy matching-details policy");
    RememberedSession session{"https://test.invalid/",QString(64,'a'),fingerprint,"fixture-refresh-secret",now,now+604800,now};
    check(validRememberedSession(session,session.issuer,session.deviceKey,fingerprint,now+3*86400),"saved session remains usable after the first day");
    check(validRememberedSession(session,session.issuer,session.deviceKey,fingerprint,now+604799),"valid until the original seven-day deadline");
    check(!validRememberedSession(session,session.issuer,session.deviceKey,fingerprint,now+604800),"expires at the exact week boundary");
    auto legacy=session;legacy.expiresAt=now+86400;
    check(validRememberedSession(legacy,legacy.issuer,legacy.deviceKey,fingerprint,now+86399)&&!validRememberedSession(legacy,legacy.issuer,legacy.deviceKey,fingerprint,now+86400),"older one-day caches keep their original deadline");
    auto excessive=session;++excessive.expiresAt;
    check(!validRememberedSession(excessive,excessive.issuer,excessive.deviceKey,fingerprint,now),"server metadata cannot exceed the seven-day cap");
    check(!validRememberedSession(session,session.issuer,QString(64,'c'),fingerprint,now),"different device key rejected");
    check(!validRememberedSession(session,session.issuer,session.deviceKey,QString(64,'c'),now),"different PC details rejected");
    check(!validRememberedSession(session,"https://other.invalid/",session.deviceKey,fingerprint,now),"different issuer rejected");
    check(!validRememberedSession(session,session.issuer,session.deviceKey,fingerprint,now-31),"clock rollback before original login rejected");
    {
        QTemporaryDir dir;SessionStore store(dir.path());check(store.save(session,now),"Windows protects remembered refresh token");
        QFile file(dir.filePath("sign-in.dpapi"));check(file.open(QIODevice::ReadOnly),"encrypted session file exists");const auto encoded=file.readAll();file.close();
        check(!encoded.contains("fixture-refresh-secret")&&!encoded.contains(fingerprint.toLatin1()),"token and PC fingerprint are not plaintext on disk");
        auto loaded=store.load(session.issuer,session.deviceKey,fingerprint,now+1);check(loaded&&loaded->refreshToken==session.refreshToken,"same Windows user/device can restore protected token");
        check(!store.load(session.issuer,QString(64,'c'),fingerprint,now+1),"device binding is also DPAPI entropy");
        check(!store.load("https://other.invalid/",session.deviceKey,fingerprint,now+1),"issuer binding is also DPAPI entropy");
        auto rotated=session;rotated.refreshToken="rotated-fixture-token";check(store.save(rotated,now+100),"refresh rotation is persisted atomically");
        loaded=store.load(session.issuer,session.deviceKey,fingerprint,now+101);check(loaded&&loaded->expiresAt==session.expiresAt&&loaded->authenticatedAt==session.authenticatedAt,"rotation never extends expiry");
        check(!store.load(session.issuer,session.deviceKey,fingerprint,now+30),"saved last-seen detects clock rollback between launches");
        check(file.open(QIODevice::WriteOnly|QIODevice::Truncate),"open isolated ciphertext for corruption test");auto corrupt=encoded;corrupt[corrupt.size()-1]^=1;file.write(corrupt);file.close();
        check(!store.load(session.issuer,session.deviceKey,fingerprint,now),"tampered cache fails closed");
        check(store.clear()&&!QFile::exists(dir.filePath("sign-in.dpapi")),"sign-out cache removal");
    }
    {
        QTemporaryDir dir;SessionStore store(dir.path());check(store.save(session,now),"prepare isolated restart session");
        QTcpServer sink;check(sink.listen(QHostAddress::LocalHost,0),"isolated token endpoint");
        AccountClient client(dir.path());AccountClientTestAccess::restore(client,session,sink.serverPort());
        check(client.restoringSignIn()&&!client.signedIn()&&!client.executionAllowed(),"cached refresh token alone neither signs in nor grants execution");
        check(until([&]{return sink.hasPendingConnections();}),"new Qt OAuth client refreshes without opening a browser");
        auto socket=sink.nextPendingConnection();QByteArray request;
        check(until([&]{request+=socket->readAll();return request.contains("fixture-refresh-secret")&&request.contains("apollo_profile=");}),"refresh includes saved credential and matching profile");
        check(request.contains("grant_type=refresh_token")&&request.contains("device_key="),"refresh proves intended device context rather than reusing an access token");
        check(request.contains("apollo_session_days=7"),"updated desktop advertises bounded seven-day capability");
        const QByteArray body=R"({"error":"invalid_grant","error_description":"fixture session rejected"})";
        socket->write("HTTP/1.1 400 Bad Request\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: "+QByteArray::number(body.size())+"\r\n\r\n"+body);socket->flush();
        check(until([&]{return !client.busy();}),"invalid grant exits restore state");
        check(!QFile::exists(dir.filePath("sign-in.dpapi"))&&!client.signedIn(),"rejected refresh forgets saved sign-in instead of retrying forever");
        for(const auto* product:{"auto-swing","aim-engine","auto-green"}){client.selectProduct(product);check(!client.executionAllowed()&&!client.swingMenuAllowed(),"remembered identity never unlocks a script");}
        socket->deleteLater();
    }
    {
        QTemporaryDir dir;QTcpServer server;check(server.listen(QHostAddress::LocalHost,0),"successful restore local endpoint");
        auto key=std::make_shared<DeviceKey>();check(key->open("Apollo.AutomatedTest."+QUuid::createUuid().toString(QUuid::WithoutBraces),true),"throwaway protected key for restore proof");
        auto saved=session;saved.issuer=QString("http://127.0.0.1:%1/").arg(server.serverPort());saved.deviceKey=key->id();
        SessionStore store(dir.path());check(store.save(saved,now),"prepare successful restart");
        for(int restart=0;restart<2;++restart){
            AccountClient client(dir.path());AccountClientTestAccess::key(client,key);AccountClientTestAccess::restore(client,saved,server.serverPort());
            AccountClientTestAccess::skipIndependentProfileScan(client,now);
            auto token=receive(server,"expected refresh request");check(token.headers.startsWith("POST /connect/token ")&&token.body.contains(saved.refreshToken.toUtf8()),"restart refreshes the latest protected credential");
            saved.refreshToken=QString("rotated-token-%1").arg(restart);
            respond(token,{{"access_token","test-access"},{"refresh_token",saved.refreshToken},{"id_token","fixture-id-token"},{"token_type","Bearer"},{"expires_in",1800}});
            auto challenge=receive(server,"expected resume challenge");const auto payloadHash=QJsonDocument::fromJson(challenge.body).object()["payloadDigest"].toString();
            check(challenge.headers.startsWith("POST /api/devices/challenge ")&&QJsonDocument::fromJson(challenge.body).object()["purpose"]=="resume","restoration requests resume proof, never registration or activation");
            const QByteArray message="apollo-proof-v1\nfixture-challenge\nfixture-account\nresume\nfixture-nonce\n"+key->id().toUtf8()+"\n"+payloadHash.toUtf8()+"\n"+QCryptographicHash::hash("Bearer test-access",QCryptographicHash::Sha256).toHex();
            respond(challenge,{{"id","fixture-challenge"},{"message",QString::fromUtf8(message)}});
            auto resume=receive(server,"expected signed resume");const auto proof=QJsonDocument::fromJson(resume.body).object();
            check(resume.headers.startsWith("POST /api/devices/resume "),"restored token proceeds to signed device resume");
            check(DeviceKey::verify(key->publicSpki(),message,QByteArray::fromBase64(proof["signature"].toString().toLatin1())),"restoration proves possession of protected device key");
            check(QCryptographicHash::hash(proof["payload"].toString().toUtf8(),QCryptographicHash::Sha256).toHex()==payloadHash.toUtf8(),"proof binds the exact resume profile payload");
            check(!client.signedIn()&&!client.executionAllowed(),"refresh and proof submission alone grant no account or script access");
            respond(resume,{{"id","session-test-device"},{"deviceId",key->id()},{"sharingEnabled",true},{"policyVersion","apollo-profile/2"},
                {"session",QJsonObject{{"version",1},{"authenticatedAt",saved.authenticatedAt},{"expiresAt",saved.expiresAt},{"serverTime",now},{"profileDigest",fingerprint}}}});
            auto account=receive(server,"expected account read");check(account.headers.startsWith("GET /api/account "),"successful resume reads account without assigning or redeeming");
            respond(account,{{"email","session@example.test"},{"deviceId",key->id()},{"sharingEnabled",true},{"policyVersion","apollo-profile/2"},{"needsTransfer",false}});
            check(until([&]{return client.accountEmail()=="session@example.test";}),"restored account is shown without browser interaction");
            check(client.signedIn()&&!client.busy()&&!client.restoringSignIn(),"successful proof finishes remembered sign-in");
            auto persisted=store.load(saved.issuer,key->id(),fingerprint,now);
            check(persisted&&persisted->refreshToken==saved.refreshToken&&persisted->expiresAt==session.expiresAt,"rotated credential persists with original deadline");
            for(const auto* product:{"auto-swing","aim-engine","auto-green"}){client.selectProduct(product);check(!client.executionAllowed()&&!client.swingMenuAllowed(),"successful restoration still requires each script's fresh signed authorization");}
            if(restart==1)client.signOut();
        }
        check(!QFile::exists(dir.filePath("sign-in.dpapi")),"sign out after successful resume forgets persisted session");
        check(key->deleteTestKey(),"remove throwaway restore key");
    }
    {
        QTemporaryDir dir;SessionStore store(dir.path());check(store.save(session,now),"prepare explicit sign-out test");AccountClient client(dir.path());client.signOut();
        check(!QFile::exists(dir.filePath("sign-in.dpapi")),"explicit sign-out forgets a cached session even before restoration");
    }
    std::cout<<"Remembered sign-in: "<<checks<<" checks passed.\n";
}
