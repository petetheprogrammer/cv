#include "licensing/account_client.h"
#include "licensing/profile_snapshot.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QThread>
#include <cstdlib>
#include <iostream>

namespace {
int checks{};
void check(bool value,const char* message){++checks;if(!value){std::cerr<<message<<'\n';std::exit(1);}}
template<class Predicate> bool until(Predicate ready,int timeoutMs=3000){
    QElapsedTimer timeout;timeout.start();
    while(!ready() && timeout.elapsed()<timeoutMs){QCoreApplication::processEvents();QThread::msleep(1);}
    return ready();
}
QByteArray fixture(){return R"({"schemaVersion":1,"cpu":"Synthetic CPU","gpu":"Synthetic GPU","ramBytes":1234,"deviceId":"untrusted","accountId":"untrusted","ip":"untrusted","password":"untrusted","paths":["C:\\Users\\SyntheticName\\models\\test.json"],"events":[]})";}
}
namespace apollo::licensing {
struct AccountClientTestAccess {
    static void isolate(AccountClient& c){c.timer_.stop();c.keyReady_=true;c.keyId_=QString(64,'a');}
    static void beginStartup(AccountClient& c){c.startupRequested_=c.startupProfileEnabled_=c.collectorStartup_=true;c.collectorEpoch_=c.epoch_;c.collectorGeneration_=++c.collectionGeneration_;}
    static void complete(AccountClient& c,const QByteArray& bytes,int code=0){c.collectedProfile(code,bytes);}
    static const QJsonObject& local(AccountClient& c){return c.startupProfile_;}
    static const QJsonObject& pending(AccountClient& c){return c.pendingProfile_;}
    static void beginSignIn(AccountClient& c){c.resetSession(true);}
    static void authenticate(AccountClient& c,bool sharing){c.device_="11111111-1111-4111-8111-111111111111";c.oauth_.setToken("synthetic-token");c.sharing_=sharing;}
    static bool link(AccountClient& c){return c.useStartupProfile();}
    static int requests(AccountClient& c){return c.network_.findChildren<QNetworkReply*>().size();}
    static void origin(AccountClient& c,quint16 port){c.issuer_=QString("http://127.0.0.1:%1/").arg(port);}
    static void withdraw(AccountClient& c){c.stopSharing();}
    static bool startupAllowed(AccountClient& c){return c.startupProfileEnabled_;}
    static void stale(AccountClient& c){c.startupProfile_["collectedAt"]=QDateTime::currentDateTimeUtc().addDays(-2).toString(Qt::ISODateWithMs);}
    static void throttle(AccountClient& c){c.settings_.setValue("lastProfileUtc/"+c.device_,QDateTime::currentSecsSinceEpoch());}
    static void process(AccountClient& c){
        beginStartup(c);c.collectorTimeout_.start();
        c.collector_.start(QCoreApplication::applicationFilePath(),{"--synthetic-collector"});
    }
    static bool stopped(AccountClient& c){return c.collector_.state()==QProcess::NotRunning;}
    static bool timeoutActive(AccountClient& c){return c.collectorTimeout_.isActive();}
};
}
int main(int argc,char** argv){
    QCoreApplication app(argc,argv);
    if(app.arguments().contains("--synthetic-collector")){QThread::msleep(60);std::cout<<fixture().constData();return 0;}
    using namespace apollo::licensing;using Access=AccountClientTestAccess;
    // Explicit local packaging check only, never part of the ordinary CTest run.
    // Read the real allowlisted hardware via the staged collector but use a
    // synthetic identity, temporary settings and no account/server connection.
    if(app.arguments().contains("--verify-local-collector")){
        QTemporaryDir dir;AccountClient c(dir.path());Access::isolate(c);c.prepareDeviceProfile();
        check(until([&]{return !Access::local(c).isEmpty();},25000),"staged first-launch collector completed");
        check(Access::stopped(c) && !Access::timeoutActive(c),"staged collector stopped normally");
        check(!Access::local(c).contains("deviceId") && Access::pending(c).isEmpty() && Access::requests(c)==0 && !c.signedIn(),"actual local scan remains unlinked and sends no profile requests");
        check(QDir(dir.path()).entryList(QDir::Files).isEmpty(),"local scan writes no profile payload to disk");
        c.signOut();check(Access::local(c).isEmpty(),"cancel discards actual local snapshot");
        std::cout<<"Staged local collector: "<<checks<<" checks passed; no account upload, no profile payload printed.\n";return 0;
    }
    const auto now=QDateTime::currentDateTimeUtc();
    auto snapshot=profileSnapshot(fixture(),{{"apolloVersion","test"},{"paths",QJsonArray{"C:/Users/SyntheticName/model.json","token=example-secret","test@example.com"}},{"deviceId","also-untrusted"}},now);
    check(snapshot["cpu"]=="Synthetic CPU" && snapshot["gpu"]=="Synthetic GPU","existing hardware allowlist is collected");
    check(!snapshot.contains("deviceId") && !snapshot.contains("accountId") && !snapshot.contains("ip") && !snapshot.contains("password"),"local snapshot cannot pre-bind an account, device or IP");
    const auto encoded=QJsonDocument(snapshot).toJson();
    check(!encoded.contains("SyntheticName") && !encoded.contains("example-secret") && !encoded.contains("test@example.com"),"user paths and credential/email patterns are redacted locally");
    check(snapshot["paths"].toArray()[0]=="%USERPROFILE%/model.json","selected path remains useful after redaction");
    check(profileSnapshot("not-json",{},now).isEmpty() && profileSnapshot(QByteArray(32769,'x'),{},now).isEmpty(),"invalid and oversized collector output rejected");
    check(freshProfileSnapshot(snapshot,now) && !freshProfileSnapshot(snapshot,now.addDays(2)) && !freshProfileSnapshot(snapshot,now.addSecs(-301)),"stale/future startup snapshots are not relinked");

    QTcpServer server;check(server.listen(QHostAddress::LocalHost,0),"isolated loopback upload sink");
    {
        QTemporaryDir dir;AccountClient c(dir.path());Access::isolate(c);Access::origin(c,server.serverPort());
        Access::beginStartup(c);Access::complete(c,fixture());
        check(!Access::local(c).isEmpty() && Access::pending(c).isEmpty() && Access::requests(c)==0,"first launch collects locally without registering or uploading");
        check(!c.signedIn() && !c.executionAllowed(),"hardware discovery does not authorize execution");
        Access::beginSignIn(c);
        check(!Access::local(c).isEmpty(),"beginning sign-in preserves the unlinked startup snapshot");
        Access::authenticate(c,false);
        check(!Access::link(c) && Access::requests(c)==0,"registration alone cannot bypass server sharing acceptance");
        Access::authenticate(c,true);
        check(Access::link(c) && Access::local(c).isEmpty(),"accepted sign-in consumes the startup snapshot once");
        check(Access::pending(c)["deviceId"]=="11111111-1111-4111-8111-111111111111","only the server-registered device is attached");
        check(!Access::link(c),"startup snapshot cannot be reused for another account");
        check(until([&]{return server.hasPendingConnections();}),"accepted sign-in starts the signed upload protocol");
        auto socket=server.nextPendingConnection();
        check(until([&]{return socket->bytesAvailable()>0;}),"loopback proof request received");
        const auto request=socket->readAll();
        check(request.startsWith("POST /api/devices/challenge ") && request.contains("\"purpose\":\"profile\"") && !request.contains("Synthetic CPU"),"upload first requests authenticated proof, without exposing the profile in the challenge");
        c.signOut();socket->deleteLater();
        check(Access::local(c).isEmpty() && Access::pending(c).isEmpty(),"sign-out discards collected and queued profiles");
        for(const auto& name:QDir(dir.path()).entryList(QDir::Files)){
            QFile file(dir.filePath(name));check(file.open(QIODevice::ReadOnly),"read isolated settings");
            const auto bytes=file.readAll();check(!bytes.contains("Synthetic CPU") && !bytes.contains("Synthetic GPU"),"profile payload never persists in settings");
        }
    }
    {
        QTemporaryDir dir;AccountClient c(dir.path());Access::isolate(c);
        Access::beginStartup(c);Access::beginSignIn(c);Access::complete(c,fixture());
        check(!Access::local(c).isEmpty(),"collector completing during browser sign-in retains its local result");
        c.signOut();Access::complete(c,fixture());
        check(Access::local(c).isEmpty() && Access::pending(c).isEmpty(),"late result after cancellation cannot restore a discarded profile");
    }
    {
        QTemporaryDir dir;AccountClient c(dir.path());Access::isolate(c);Access::beginStartup(c);
        Access::withdraw(c);Access::complete(c,fixture());
        check(Access::local(c).isEmpty() && Access::pending(c).isEmpty() && Access::requests(c)==0,"withdrawal blocks late collector results and upload");
        Access::authenticate(c,true);Access::complete(c,fixture());
        check(Access::local(c).isEmpty() && Access::pending(c).isEmpty(),"reacceptance cannot revive a result from a cancelled collector");
        AccountClient reopened(dir.path());Access::isolate(reopened);reopened.prepareDeviceProfile();
        check(!Access::startupAllowed(reopened) && Access::stopped(reopened),"previous withdrawal blocks first-launch collection on restart");
    }
    {
        QTemporaryDir dir;AccountClient c(dir.path());Access::isolate(c);Access::beginStartup(c);Access::complete(c,fixture());
        Access::authenticate(c,true);Access::stale(c);
        check(!Access::link(c) && Access::local(c).isEmpty() && Access::requests(c)==0,"old unlinked result is discarded for fresh recollection");
        Access::beginStartup(c);Access::complete(c,fixture(),1);
        check(Access::local(c).isEmpty() && Access::pending(c).isEmpty(),"collector failure never becomes a partial upload");
        Access::throttle(c);Access::complete(c,fixture());
        check(!Access::pending(c).isEmpty() && Access::requests(c)==0,"startup profile respects existing upload throttling");
    }
    {
        QTemporaryDir dir;AccountClient c(dir.path());Access::isolate(c);Access::process(c);Access::beginSignIn(c);
        check(until([&]{return !Access::local(c).isEmpty();}),"real subprocess survives sign-in reset and delivers its local snapshot");
        check(Access::stopped(c) && !Access::timeoutActive(c),"collector completion stops its timeout before any later collection");
    }
    std::cout<<"Profile collection: "<<checks<<" checks passed.\n";
}
