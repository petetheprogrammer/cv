#include "model_delivery.h"
#include "device_key.h"
#include "products.h"
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QVersionNumber>
#include <QUrl>
#include <QTimer>

namespace apollo::licensing {
namespace {
bool name(const QString& v){return v.size()<=100&&QRegularExpression("^[a-z0-9][a-z0-9._-]*$").match(v).hasMatch()&&!v.contains("..");}
bool digest(const QString& v){return QRegularExpression("^[a-f0-9]{64}$").match(v).hasMatch();}
bool plain(QString path){
    for(;;){QFileInfo f(path);if(f.isSymLink()||f.isJunction())return false;const auto parent=f.absolutePath();if(parent==path)break;path=parent;}
    return true;
}
bool matches(const QString& path,const QJsonObject& f){
    QFile file(path);if(!plain(path)||!file.open(QIODevice::ReadOnly)||file.size()!=f["bytes"].toInteger())return false;
    QCryptographicHash h(QCryptographicHash::Sha256);return h.addData(&file)&&h.result().toHex()==f["sha256"].toString().toLatin1();
}
QByteArray read(const QString& path,qint64 max){QFile file(path);if(!file.open(QIODevice::ReadOnly)||file.size()>max)return {};return file.readAll();}
}
bool validModelBundle(const QJsonObject& b,const QString& product,const QString& target,const QString& client){
    const auto files=b["files"].toArray();const auto manifest=b["manifest"].toString(),container=b["container"].toString();
    const auto minimum=QVersionNumber::fromString(b["minimumClient"].toString());
    if(b["schema"].toInt()!=1||!name(b["id"].toString())||!name(b["version"].toString())||b["product"]!=product||!paidProduct(product)||
       !name(target)||b["target"]!=target||minimum.isNull()||minimum>QVersionNumber::fromString(client)||
       !QRegularExpression("^[a-f0-9]{32}$").match(b["keyId"].toString()).hasMatch()||
       !name(manifest)||!manifest.endsWith(".json")||!name(container)||!container.endsWith(".ennx")||
       files.size()<2||files.size()>16||!b["calibrations"].isObject())return false;
    QSet<QString> names;int encrypted=0;qint64 total=0;
    for(const auto& value:files){const auto f=value.toObject();const auto n=f["name"].toString();const auto size=f["bytes"].toInteger();
        if(!name(n)||n=="bundle.json"||!(n.endsWith(".json")||n.endsWith(".ennx"))||names.contains(n.toLower())||
           !digest(f["sha256"].toString())||size<=0||size>256LL*1024*1024||(n.endsWith(".json")&&size>65536)||double(size)!=f["bytes"].toDouble())return false;
        names.insert(n.toLower());encrypted+=n.endsWith(".ennx");total+=size;
    }
    if(encrypted!=1||total>512LL*1024*1024||!names.contains(manifest)||!names.contains(container))return false;
    const auto c=b["calibrations"].toObject();if(c.size()>12)return false;
    for(auto it=c.begin();it!=c.end();++it)if(!name(it.key())||!it.value().isString()||!it.value().toString().endsWith(".json")||!names.contains(it.value().toString()))return false;
    return true;
}
QJsonObject verifyModelAssignment(const QByteArray& token,const QByteArray& authority,const QString& issuer,
    const QString& device,const QString& key,const QString& product,const QString& target,const QString& nonce,qint64 now){
    const auto parts=token.split('.');if(parts.size()!=3||token.size()>65536)return {};
    const auto decode=[](const QByteArray& v){return QByteArray::fromBase64(v,QByteArray::Base64UrlEncoding|QByteArray::AbortOnBase64DecodingErrors);};
    const auto header=QJsonDocument::fromJson(decode(parts[0])).object();const auto body=QJsonDocument::fromJson(decode(parts[1])).object();
    if(header["alg"]!="ES256"||header["typ"]!="apollo-model+jwt"||!DeviceKey::verify(authority,parts[0]+'.'+parts[1],decode(parts[2]))||
       body["iss"]!=issuer||body["aud"]!="apollo-model-cache"||body["device"]!=device||body["device_key"]!=key||body["nonce"]!=nonce||
       body["exp"].toInteger()<=now||body["iat"].toInteger()>now+30||body["exp"].toInteger()<=body["iat"].toInteger()||
       body["exp"].toInteger()-body["iat"].toInteger()>300)return {};
    const auto b=body["bundle"].toObject();return b["product"]==product&&b["target"]==target?b:QJsonObject{};
}
ModelDelivery::ModelDelivery(const QString& root,const QString& issuer,QObject* parent):QObject(parent),root_(QDir(root).absolutePath()),issuer_(issuer){network_.setTransferTimeout(30000);}
ModelDelivery::~ModelDelivery(){cancel();}
void ModelDelivery::cancel(){
    ++generation_;if(reply_){reply_->disconnect(this);reply_->abort();reply_->deleteLater();reply_=nullptr;}
    output_.reset();hash_.reset();lock_.reset();busy_=ready_=requested_=confirmed_=false;detail_.clear();error_.clear();bundle_={};directory_.clear();
}
void ModelDelivery::fail(const QString& value){
    if(reply_){reply_->disconnect(this);reply_->abort();reply_->deleteLater();reply_=nullptr;}
    output_.reset();hash_.reset();lock_.reset();busy_=ready_=false;error_=value;detail_=value;
}
void ModelDelivery::prepare(const QString& product,const QString& target,const QString& client,const Fetch& fetch){
    if(requested_&&product_==product&&target_==target)return;
    cancel();requested_=busy_=true;product_=product;target_=target;detail_="Checking the approved model...";
    if(!paidProduct(product)||!name(target)||!plain(root_)||!QDir().mkpath(root_)){fail("The model cache is unavailable.");return;}
    lock_=std::make_unique<QLockFile>(root_+"/cache.lock");lock_->setStaleLockTime(0);
    if(!lock_->tryLock(0)){fail("Another Apollo window is preparing models. Close it, then retry Start vision.");return;}
    const auto generation=generation_;
    QTimer::singleShot(600000,this,[this,generation]{if(generation==generation_&&busy_)fail("Model preparation timed out. Check the connection, then retry Start vision.");});
    fetch(product,target,[this,generation,client](QJsonObject bundle,QString error){
        if(generation!=generation_)return;
        if(!error.isEmpty()){fail(error);return;}
        if(!validModelBundle(bundle,product_,target_,client)){fail("The approved model is invalid or needs a newer Apollo version.");return;}
        bundle_=bundle;
        // Bundle identity includes all files/calibrations; reusing an ID cannot
        // silently reuse different bytes. All names come from a strict allowlist.
        const auto identity=QCryptographicHash::hash(QJsonDocument(bundle).toJson(QJsonDocument::Compact),QCryptographicHash::Sha256).toHex();
        directory_=root_+"/"+product_+"/"+target_+"/"+identity;
        if(!plain(directory_)||!QDir().mkpath(directory_)){fail("Could not prepare the model cache.");return;}
        QSaveFile marker(directory_+"/bundle.json");
        const auto bytes=QJsonDocument(bundle_).toJson(QJsonDocument::Compact);
        if(!marker.open(QIODevice::WriteOnly)||marker.write(bytes)!=bytes.size()||!marker.commit()){fail("Could not save the model inventory.");return;}
        nextFile_=0;next();
    });
}
int ModelDelivery::bundlePercent() const {
    const auto files = bundle_["files"].toArray();
    qint64 total = 0, available = 0;
    for (int i = 0; i < files.size(); ++i) {
        const auto size = files[i].toObject()["bytes"].toInteger();
        total += size;
        if (i < nextFile_) available += size;
        else if (i == nextFile_ && reply_) available += received_;
    }
    return total ? int(100 * available / total) : 0;
}
void ModelDelivery::next(){
    const auto files=bundle_["files"].toArray();
    while(nextFile_<files.size()){
        const auto f=files[nextFile_].toObject();const auto filename=f["name"].toString();const auto path=directory_+"/"+filename;
        if(matches(path,f)){++nextFile_;continue;}
        if(!plain(path)){fail("A redirected model cache path was refused.");return;}
        output_=std::make_unique<QSaveFile>(path);output_->setDirectWriteFallback(false);
        if(!output_->open(QIODevice::WriteOnly)){fail("Could not write the model download. Check free disk space.");return;}
        received_=0;expected_=f["bytes"].toInteger();hash_=std::make_unique<QCryptographicHash>(QCryptographicHash::Sha256);
        QNetworkRequest request{QUrl(issuer_+"api/models/files/"+bundle_["id"].toString()+"/"+filename)};
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
        request.setRawHeader("Accept-Encoding","identity");request.setTransferTimeout(30000);
        reply_=network_.get(request);reply_->setReadBufferSize(128*1024);
        connect(reply_,&QNetworkReply::readyRead,this,[this]{
            const auto bytes=reply_->readAll();received_+=bytes.size();
            if(received_>expected_||output_->write(bytes)!=bytes.size()){fail("Model download exceeded its approved size or could not be saved.");return;}
            hash_->addData(bytes);detail_=QString("Downloading model files: %1 of %2 (%3%)").arg(nextFile_+1).arg(bundle_["files"].toArray().size()).arg(int(100*received_/expected_));
        });
        connect(reply_,&QNetworkReply::finished,this,[this,f]{
            const bool ok=reply_->error()==QNetworkReply::NoError&&reply_->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt()==200&&
                received_==expected_&&hash_->result().toHex()==f["sha256"].toString().toLatin1();
            reply_->deleteLater();reply_=nullptr;
            if(!ok||!output_->commit()){fail("Model download could not be verified. Retry Start vision when connected.");return;}
            output_.reset();hash_.reset();++nextFile_;next();
        });return;
    }
    if(!verifyFiles()){fail("The downloaded model identity or calibration inventory did not match.");return;}
    busy_=false;ready_=true;detail_="Approved model ready.";
}
bool ModelDelivery::verifyFiles() const{
    for(const auto& f:bundle_["files"].toArray())if(!matches(directory_+"/"+f.toObject()["name"].toString(),f.toObject()))return false;
    const auto metadata=QJsonDocument::fromJson(read(manifest(),65536)).object();
    const auto container=bundle_["container"].toString();
    if(metadata["model"].toString()!=container.chopped(5)+".onnx")return false;
    QFile encrypted(directory_+"/"+container);if(!encrypted.open(QIODevice::ReadOnly)||encrypted.read(8)!="APENNX01")return false;
    const auto length=encrypted.read(4);if(length.size()!=4)return false;
    const auto* v=reinterpret_cast<const unsigned char*>(length.constData());const quint32 n=v[0]|(quint32(v[1])<<8)|(quint32(v[2])<<16)|(quint32(v[3])<<24);
    if(n==0||n>16384)return false;
    const auto header=QJsonDocument::fromJson(encrypted.read(n)).object();
    return header["version"].toInt()==1&&header["keyId"]==bundle_["keyId"]&&header["product"]==product_&&header["kind"]=="onnx"&&header["sha256"]==metadata["sha256"];
}
QString ModelDelivery::manifest() const{return directory_.isEmpty()?QString{}:directory_+"/"+bundle_["manifest"].toString();}
QString ModelDelivery::calibration(const QString& context) const{const auto n=bundle_["calibrations"].toObject()[context].toString();return n.isEmpty()?QString{}:directory_+"/"+n;}
bool ModelDelivery::confirmLoaded(const QString& path){
    if(confirmed_)return QFileInfo(path).absoluteFilePath()==manifest();
    if(!ready_||QFileInfo(path).absoluteFilePath()!=manifest()||!verifyFiles())return false;
    const auto parent=QFileInfo(directory_).absolutePath();
    if(!plain(parent))return false;
    // Cleanup is restricted to this dedicated product/target cache and only
    // content-addressed directories bearing our matching inventory marker.
    for(const auto& entry:QDir(parent).entryInfoList(QDir::Dirs|QDir::NoDotAndDotDot)){
        if(entry.absoluteFilePath()==directory_||!digest(entry.fileName())||!plain(entry.absoluteFilePath()))continue;
        const auto previous=QJsonDocument::fromJson(read(entry.filePath()+"/bundle.json",32768)).object();
        if(previous["product"]!=product_||previous["target"]!=target_)continue;
        bool safe=true;const auto expected=previous["files"].toArray();QSet<QString> names{"bundle.json"};
        for(const auto& f:expected)names.insert(f.toObject()["name"].toString());
        for(const auto& file:QDir(entry.absoluteFilePath()).entryInfoList(QDir::AllEntries|QDir::NoDotAndDotDot|QDir::Hidden))
            if(!file.isFile()||!plain(file.absoluteFilePath())||!names.contains(file.fileName()))safe=false;
        if(safe)QDir(entry.absoluteFilePath()).removeRecursively();
    }
    confirmed_=true;lock_.reset();return true;
}
}
