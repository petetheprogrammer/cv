#include "licensing/model_delivery.h"
#include "licensing/device_key.h"
#include "licensing/lease.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QTemporaryDir>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QThread>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QUuid>
#include <iostream>
#include <cstdlib>
using namespace apollo::licensing;
static int checks=0;
static void check(bool value,const char* message){++checks;if(!value){std::cerr<<"FAIL: "<<message<<'\n';std::exit(1);}}
static QByteArray json(const QJsonObject& value){return QJsonDocument(value).toJson(QJsonDocument::Compact);}
static void write(const QString& path,const QByteArray& bytes){QFile f(path);check(f.open(QIODevice::WriteOnly)&&f.write(bytes)==bytes.size(),"write fixture");}
static bool wait(const std::function<bool()>& done){QElapsedTimer t;t.start();while(!done()&&t.elapsed()<5000){QCoreApplication::processEvents();QThread::msleep(2);}return done();}
int main(int argc,char** argv){
    QCoreApplication app(argc,argv);QTemporaryDir temp;check(temp.isValid(),"temporary cache");
    if(app.arguments().contains("--contract")){
        QFile file(app.arguments().value(app.arguments().indexOf("--contract")+1));check(file.open(QIODevice::ReadOnly),"real server model contract exists");
        const auto f=QJsonDocument::fromJson(file.readAll()).object();
        const auto value=verifyModelAssignment(f["token"].toString().toLatin1(),QByteArray::fromBase64(f["spki"].toString().toLatin1()),f["issuer"].toString(),
            f["device"].toString(),f["deviceKey"].toString(),"auto-swing","default",f["nonce"].toString(),f["utc"].toInteger());
        check(!value.isEmpty()&&validModelBundle(value,"auto-swing","default","0.4.15"),"actual ASP.NET signed assignment validates in the native client");
        std::cout<<"Real server/native model contract passed.\n";return 0;
    }
    if(app.arguments().contains("--customer-bundle")){
        const auto root=app.arguments().value(app.arguments().indexOf("--customer-bundle")+1);QFile policy(root+"/distribution-policy.json");
        check(policy.open(QIODevice::ReadOnly),"customer policy exists");const auto p=QJsonDocument::fromJson(policy.readAll()).object();
        check(p["managedModels"].toBool()&&!p["ownerDevelopment"].toBool(),"customer model delivery enabled");
        check(QDir(root+"/models").entryList({"*.ennx","*.onnx","*.pt"},QDir::Files).isEmpty(),"customer weights are downloaded rather than bundled");
    }
    const auto payload=QString(64,'a');
    const auto metadata=json({{"schema","apollo.aim-model/1"},{"model","ball.onnx"},{"sha256",payload},{"classes",QJsonArray{"ball"}}});
    auto header=json({{"version",1},{"keyId",QString(32,'1')},{"product","auto-swing"},{"kind","onnx"},{"sha256",payload},{"size",4}});
    const auto n=quint32(header.size());QByteArray length;for(int i=0;i<4;++i)length.append(char(n>>(8*i)));
    auto cipher=QByteArray("APENNX01")+length+header+QByteArray(32,'x');
    QJsonArray files;for(const auto& pair:std::vector<std::pair<QString,QByteArray>>{{"ball.json",metadata},{"ball.ennx",cipher}})
        files.append(QJsonObject{{"name",pair.first},{"bytes",pair.second.size()},{"sha256",QString::fromLatin1(QCryptographicHash::hash(pair.second,QCryptographicHash::Sha256).toHex())}});
    QJsonObject bundle{{"schema",1},{"id","mlb-v1"},{"product","auto-swing"},{"target","default"},{"version","v1"},{"minimumClient","0.4.15"},
        {"keyId",QString(32,'1')},{"manifest","ball.json"},{"container","ball.ennx"},{"files",files},{"calibrations",QJsonObject{}}};
    check(validModelBundle(bundle,"auto-swing","default","0.4.15"),"approved bundle validates");
    check(!validModelBundle(bundle,"aim-engine","default","0.4.15"),"cross-script assignment refused");
    check(!validModelBundle(bundle,"auto-swing","default","0.4.14"),"minimum client enforced");
    auto bad=bundle;bad["manifest"]="../private.json";check(!validModelBundle(bad,"auto-swing","default","0.4.15"),"traversal refused");
    bad=bundle;auto duplicate=files;duplicate.append(files[0]);bad["files"]=duplicate;check(!validModelBundle(bad,"auto-swing","default","0.4.15"),"duplicate inventory refused");
    bad=bundle;bad["calibrations"]=QJsonObject{{"retro-titan-1","absent.json"}};check(!validModelBundle(bad,"auto-swing","default","0.4.15"),"unlisted calibration refused");
    DeviceKey key;const auto keyName="Apollo.AutomatedTest."+QUuid::createUuid().toString(QUuid::WithoutBraces);
    check(key.open(keyName,true),"create temporary signature key");
    const auto encode=[](const QByteArray& b){return b.toBase64(QByteArray::Base64UrlEncoding|QByteArray::OmitTrailingEquals);};
    const auto makeToken=[&](QString type="apollo-model+jwt",QString nonce="nonce",qint64 expires=1300){
        const auto h=encode(json({{"alg","ES256"},{"typ",type}}));const auto b=encode(json({{"iss","https://test/"},{"aud","apollo-model-cache"},{"device","device"},{"device_key",key.id()},
            {"nonce",nonce},{"iat",1000},{"exp",expires},{"bundle",bundle}}));const auto signedBytes=h+'.'+b;return signedBytes+'.'+encode(key.sign(signedBytes));
    };
    const auto verify=[&](QByteArray value,QString device="device"){return verifyModelAssignment(value,key.publicSpki(),"https://test/",device,key.id(),"auto-swing","default","nonce",1000);};
    check(!verify(makeToken()).isEmpty(),"pinned assignment signature verifies");
    check(verifyModelAssignment(makeToken(),key.publicSpki(),"https://test/","device",key.id(),"auto-swing","another-game","nonce",1000).isEmpty(),"a valid assignment cannot substitute another selected game");
    check(verify(makeToken(),"other-device").isEmpty(),"device binding enforced");
    check(verify(makeToken("apollo-model+jwt","replayed")).isEmpty(),"request nonce enforced");
    check(verify(makeToken("apollo-lease+jwt")).isEmpty(),"lease cannot substitute assignment");
    check(verify(makeToken("apollo-model+jwt","nonce",1301)).isEmpty(),"bounded assignment lifetime");
    check(verify(makeToken().chopped(1)).isEmpty(),"tampered signature rejected");
    Lease lease;check(!lease.accept(makeToken(),key.publicSpki(),"https://test/","device",key.id(),payload,1000,1000),"assignment cannot authorize output");
    QTcpServer server;check(server.listen(QHostAddress::LocalHost,0),"loopback download origin");
    int requests=0;bool corrupt=false,redirect=false;QStringList paths;
    QObject::connect(&server,&QTcpServer::newConnection,&server,[&]{while(auto socket=server.nextPendingConnection()){
        QObject::connect(socket,&QTcpSocket::readyRead,socket,[&,socket]{const auto data=socket->readAll();if(!data.contains("\r\n\r\n"))return;
            const auto path=QString::fromLatin1(data.split(' ').value(1));++requests;paths.append(path);
            check(!data.contains("Authorization:"),"download never carries account tokens");
            auto body=path.endsWith("ball.json")?metadata:cipher;if(corrupt&&path.endsWith("ball.ennx"))body[body.size()-1]^=1;
            if(redirect)socket->write("HTTP/1.1 302 Found\r\nLocation: http://127.0.0.1:1/private\r\nContent-Length: 0\r\n\r\n");
            else socket->write("HTTP/1.1 200 OK\r\nContent-Length: "+QByteArray::number(body.size())+"\r\nConnection: close\r\n\r\n"+body);
            socket->disconnectFromHost();});QObject::connect(socket,&QTcpSocket::disconnected,socket,&QObject::deleteLater);
    }});
    ModelDelivery cache(temp.path()+"/cache",QString("http://127.0.0.1:%1/").arg(server.serverPort()));
    const auto fetch=[&](const QString&,const QString&,ModelDelivery::Done done){done(bundle,{});};
    const auto prepare=[&]{cache.prepare("auto-swing","default","0.4.15",fetch);check(wait([&]{return !cache.busy();}),"download completes within deadline");};
    prepare();check(cache.ready()&&cache.error().isEmpty(),"downloaded encrypted bundle ready");check(requests==2,"only approved files requested");
    const auto first=cache.manifest();check(QFileInfo(first).isFile(),"public manifest cached");check(!QFileInfo(QFileInfo(first).dir().filePath("ball.onnx")).exists(),"no plaintext ONNX cached");
    check(!cache.confirmLoaded("other.json"),"unloaded candidate cannot prune cache");
    check(cache.confirmLoaded(first),"loaded candidate confirmed");cache.cancel();prepare();check(cache.ready()&&requests==2,"unchanged ciphertext reused after fresh assignment check");
    cache.confirmLoaded(cache.manifest());cache.cancel();bundle["id"]="mlb-v2";bundle["version"]="v2";prepare();
    check(QFileInfo(first).exists(),"old model survives until new version actually loads");
    const auto unrelated=QFileInfo(cache.manifest()).dir().absolutePath()+"/notes.txt";write(unrelated,"keep");
    check(cache.confirmLoaded(cache.manifest()),"replacement confirmed");check(!QFileInfo(first).exists(),"previous owned cache removed after successful load");check(QFileInfo(unrelated).exists(),"new directory notes preserved");
    const auto good=cache.manifest();cache.cancel();bundle["id"]="mlb-v3";bundle["version"]="v3";corrupt=true;prepare();
    check(!cache.ready()&&!cache.error().isEmpty(),"corrupt ciphertext rejected");check(QFileInfo(good).exists(),"failed replacement retains working model");
    cache.cancel();bundle["id"]="mlb-v4";bundle["version"]="v4";corrupt=false;redirect=true;prepare();check(!cache.ready(),"redirect not followed");
    redirect=false;cache.cancel();bundle["id"]="mlb-v5";bundle["version"]="v5";cache.prepare("auto-swing","default","0.4.15",fetch);cache.cancel();
    QCoreApplication::processEvents();check(!cache.ready()&&!cache.busy(),"stop cancels pending transfer");
    // Different Aim games share a script license, never a model selection or
    // cache directory. Returning to a game reuses verified bytes after a check.
    header=json({{"version",1},{"keyId",QString(32,'1')},{"product","aim-engine"},{"kind","onnx"},{"sha256",payload},{"size",4}});
    length.clear();for(int i=0;i<4;++i)length.append(char(quint32(header.size())>>(8*i)));
    cipher=QByteArray("APENNX01")+length+header+QByteArray(32,'x');
    auto encryptedFile=files[1].toObject();encryptedFile["bytes"]=cipher.size();encryptedFile["sha256"]=QString::fromLatin1(QCryptographicHash::hash(cipher,QCryptographicHash::Sha256).toHex());files[1]=encryptedFile;
    bundle["files"]=files;bundle["product"]="aim-engine";
    int assignmentChecks=0;
    const auto prepareGame=[&](QString game,QString version){
        cache.cancel();bundle["target"]=game;bundle["id"]=game+"-"+version;bundle["version"]=version;
        cache.prepare("aim-engine",game,"0.4.15",[&](const QString& product,const QString& target,ModelDelivery::Done done){
            ++assignmentChecks;check(product=="aim-engine"&&target==game,"selected game goes to assignment API");done(bundle,{});
        });
        check(wait([&]{return !cache.busy();})&&cache.ready(),"game model is ready");
    };
    prepareGame("overwatch","v1");const auto ow=cache.manifest();check(cache.confirmLoaded(ow),"Overwatch load acknowledged");
    prepareGame("bo7","v1");const auto bo=cache.manifest();check(cache.confirmLoaded(bo)&&ow!=bo&&QFileInfo(ow).exists(),"BO7 has a separate cache and preserves current Overwatch model");
    const auto afterDownloads=requests;prepareGame("overwatch","v1");
    check(cache.manifest()==ow&&requests==afterDownloads&&assignmentChecks==3,"returning to a game checks assignment but downloads no unchanged files");
    prepareGame("overwatch","v2");check(QFileInfo(ow).exists(),"new assigned version keeps old until real load");
    check(cache.confirmLoaded(cache.manifest())&&!QFileInfo(ow).exists()&&QFileInfo(bo).exists(),"replacement prunes only older version of that game");
    cache.cancel();ModelDelivery::Done stale;
    cache.prepare("aim-engine","overwatch","0.4.15",[&](const QString&,const QString&,ModelDelivery::Done done){stale=std::move(done);});
    prepareGame("bo7","v1");stale(bundle,{});check(cache.manifest()==bo&&cache.ready(),"late response from previous selection cannot replace current game");
    std::cout<<checks<<" managed model checks passed.\n";return 0;
}
