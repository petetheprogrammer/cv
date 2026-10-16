#include "licensing/account_client.h"
#include "cv/worker_host.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QElapsedTimer>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QThread>
#include <array>
#include <cstdlib>
#include <iostream>
using namespace apollo::licensing;
void check(bool value,const char* message){if(!value){std::cerr<<message<<'\n';std::exit(1);}}
template<class P> bool until(P ready){QElapsedTimer timer;timer.start();while(!ready() && timer.elapsed()<5000){QCoreApplication::processEvents();QThread::msleep(1);}return ready();}
QByteArray digest(const QByteArray& bytes){return QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex();}
namespace apollo::licensing {
struct AccountClientTestAccess {
    static void setup(AccountClient& c,quint16 port) {
        c.timer_.stop();c.issuer_=QString("http://127.0.0.1:%1/").arg(port);
        check(c.key_->open("Apollo.AutomatedTest."+QUuid::createUuid().toString(QUuid::WithoutBraces),true),"throwaway CNG key");
        c.keyReady_=true;c.keyId_=c.key_->id();c.device_=QUuid::createUuid().toString(QUuid::WithoutBraces);c.sharing_=true;c.oauth_.setToken("synthetic-token");
        c.activity_.bind(c.device_);c.packageHash_=QString(64,'a');
        auto encode=[](const QByteArray& b){return b.toBase64(QByteArray::Base64UrlEncoding|QByteArray::OmitTrailingEquals);};
        auto now=QDateTime::currentSecsSinceEpoch();
        const auto h=encode(QJsonDocument(QJsonObject{{"alg","ES256"},{"typ","apollo-lease+jwt"}}).toJson(QJsonDocument::Compact));
        const auto b=encode(QJsonDocument(QJsonObject{{"iss",c.issuer_},{"aud","apollo-worker"},{"device",c.device_},{"device_key",c.keyId_},
            {"product","auto-swing"},{"package_sha256",c.packageHash_},{"iat",now},{"nbf",now},{"exp",now+900}}).toJson(QJsonDocument::Compact));
        c.leaseToken_=h+'.'+b+'.'+encode(c.key_->sign(h+'.'+b));
        check(c.lease_.accept(c.leaseToken_,c.key_->publicSpki(),c.issuer_,c.device_,c.keyId_,c.packageHash_,now,cv::WorkerHost::monotonicMs()),"isolated valid Auto Swing lease");
    }
    static void report(AccountClient& c){c.reportActivity();}
    static bool pending(AccountClient& c){return c.activity_.pending().has_value();}
    static void withdraw(AccountClient& c){c.stopSharing();}
    static void cleanup(AccountClient& c){check(c.key_->deleteTestKey(),"delete throwaway key");}
    static QByteArray publicKey(AccountClient& c){return c.key_->publicSpki();}
};
}
int main(int argc,char** argv){
    QCoreApplication app(argc,argv);app.setApplicationVersion("0.4.6-test");QTemporaryDir dir;QTcpServer server;
    check(server.listen(QHostAddress::LocalHost,0),"loopback sink");AccountClient c(dir.path());using Access=AccountClientTestAccess;Access::setup(c,server.serverPort());
    int uploads=0;bool fail=true;QByteArray challengeMessage;QJsonObject first;
    QObject::connect(&server,&QTcpServer::newConnection,[&]{
        while(server.hasPendingConnections()){
            auto socket=server.nextPendingConnection();QObject::connect(socket,&QTcpSocket::disconnected,socket,&QObject::deleteLater);
            QObject::connect(socket,&QTcpSocket::readyRead,[&,socket]{
                auto bytes=socket->property("bytes").toByteArray()+socket->readAll();socket->setProperty("bytes",bytes);
                const auto split=bytes.indexOf("\r\n\r\n");if(split<0)return;int length=0;
                for(auto line:bytes.left(split).split('\n'))if(line.toLower().startsWith("content-length:"))length=line.mid(15).trimmed().toInt();
                if(bytes.size()<split+4+length)return;
                const auto body=QJsonDocument::fromJson(bytes.mid(split+4,length)).object();QJsonObject response;int status=200;
                if(bytes.startsWith("POST /api/devices/challenge ")){
                    check(body["purpose"]=="activity","activity uses its own proof purpose");
                    const auto id=QUuid::createUuid().toString(QUuid::WithoutBraces);
                    challengeMessage="apollo-proof-v1\n"+id.toUtf8()+"\nnonce\nactivity\n"+QUuid::createUuid().toString(QUuid::WithoutBraces).toUtf8()+
                        '\n'+c.deviceId().toUtf8()+'\n'+body["payloadDigest"].toString().toUtf8()+'\n'+digest("Bearer synthetic-token");
                    response={{"id",id},{"message",QString::fromUtf8(challengeMessage)}};
                }else{
                    check(bytes.startsWith("POST /api/activity "),"trusted activity endpoint");
                    check(DeviceKey::verify(Access::publicKey(c),challengeMessage,QByteArray::fromBase64(body["signature"].toString().toUtf8())),"real device proof signature");
                    auto payload=QJsonDocument::fromJson(body["payload"].toString().toUtf8()).object();
                    check(payload["apolloVersion"]=="0.4.6-test" && payload["totalSwings"].toInteger()==1,"actual client payload reports version and deduplicated total");
                    check(!payload.contains("email") && payload["leaseDigest"].toString().size()==64,"no email or raw lease in report");
                    if(uploads==0)first=payload;else check(payload==first,"retry keeps original counter identity and total");
                    ++uploads;status=fail?500:200;response={{"acceptedTotal",1}};
                }
                const auto json=QJsonDocument(response).toJson(QJsonDocument::Compact);
                socket->write("HTTP/1.1 "+QByteArray::number(status)+" Result\r\nContent-Type: application/json\r\nContent-Length: "+QByteArray::number(json.size())+"\r\nConnection: close\r\n\r\n"+json);socket->disconnectFromHost();
            });
        }
    });
    std::array<std::uint8_t,36> p{};p[0]='A';p[1]='P';p[2]='S';p[3]='W';p[4]=3;p[5]=3;p[11]=1;p[17]=1;
    c.recordSwingTrigger(p);c.recordSwingTrigger(p);Access::report(c);
    check(until([&]{return uploads==1;}),"first report sent");check(c.executionAllowed() && Access::pending(c),"failed upload preserves lease and retry data");
    fail=false;Access::report(c);check(until([&]{return uploads==2 && !Access::pending(c);}),"signed retry acknowledged once");
    p[17]=2;c.recordSwingTrigger(p);Access::withdraw(c);check(!Access::pending(c),"withdrawal drops queued counters");Access::report(c);
    check(uploads==2 && c.executionAllowed(),"withdrawal blocks telemetry without extending or cancelling existing lease");
    Access::cleanup(c);std::cout<<"Signed activity upload, retry, count deduplication and licensing isolation passed.\n";
}
