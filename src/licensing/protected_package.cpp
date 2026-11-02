#include "protected_package.h"
#include <QCryptographicHash>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QtEndian>
#include <QDateTime>
#include <QRandomGenerator>
#include <cstring>
#include "cv/worker_host.h"
#include "mlb_build.h"
#include "paid_build.h"
#include "products.h"
namespace apollo::licensing {
namespace {
constexpr qsizetype maximumPackage=32*1024*1024;
const QByteArray magic=QByteArray::fromHex("41504b473100"); // APKG1 + NUL; not executable Python
QString hash(const QByteArray& data){return QString::fromLatin1(QCryptographicHash::hash(data,QCryptographicHash::Sha256).toHex());}
PackageCheck reject(const char* reason){return {{},QString::fromLatin1(reason)};}
}
PackageCheck ProtectedPackage::inspect(const QString& path,const QByteArray& publisher,const QString& product){
    QFile file(path);
    if(!file.open(QIODevice::ReadOnly) || file.size()>maximumPackage)return reject("package_missing_or_oversized");
    return verify(file.read(maximumPackage+1),publisher,product);
}
PackageCheck ProtectedPackage::verify(const QByteArray& bytes,const QByteArray& publisher,const QString& product){
    if(bytes.size()>maximumPackage || bytes.size()<74 || !bytes.startsWith(magic))return reject("invalid_package_container");
    const auto length=qFromBigEndian<quint32>(reinterpret_cast<const uchar*>(bytes.constData()+6));
    if(length<2 || length>8192 || bytes.size()<10+static_cast<qsizetype>(length)+64)return reject("invalid_package_manifest");
    const auto manifest=bytes.mid(10,length);
    if(publisher.size()!=91 || !DeviceKey::verify(publisher,QByteArray("apollo-package-v1\n")+manifest,bytes.mid(10+length,64)))
        return reject("invalid_package_signature");
    QJsonParseError parse;const auto document=QJsonDocument::fromJson(manifest,&parse);
    if(parse.error!=QJsonParseError::NoError || !document.isObject())return reject("invalid_package_manifest");
    const auto object=document.object();
    // Require the sole canonical representation: duplicate keys/noncanonical JSON
    // cannot produce different identities between publisher and consumer.
    if(QJsonDocument(object).toJson(QJsonDocument::Compact)!=manifest)return reject("noncanonical_package_manifest");
    const QSet<QString> expected{"schema","product","packageId","version","runtime","payloadSha256","payloadBytes"};
    const auto keys=object.keys();if(QSet<QString>(keys.begin(),keys.end())!=expected)return reject("invalid_package_fields");
    const auto payload=bytes.mid(10+length+64);
    if(object["schema"]!=1 || object["product"]!=product || !paidProduct(product) ||
       !QRegularExpression("^[a-z0-9][a-z0-9.-]{2,79}$").match(object["packageId"].toString()).hasMatch() ||
       !QRegularExpression("^[A-Za-z0-9][A-Za-z0-9.+_-]{0,63}$").match(object["version"].toString()).hasMatch())return reject("invalid_package_identity");
    if(object["runtime"]!="apollo-native-v1")return reject("editable_commercial_runtime_forbidden");
    if(payload.isEmpty() || object["payloadBytes"].toInteger(-1)!=payload.size() || object["payloadSha256"]!=hash(payload))return reject("package_integrity_failed");
    VerifiedPackage verified;verified.product_=product;verified.id_=object["packageId"].toString();verified.version_=object["version"].toString();
    verified.sha256_=hash(bytes);verified.payload_=payload;return {std::move(verified),{}};
}
QString ProtectedExecution::start(const QString& path,const QByteArray& token,qint64 utc,qint64 monotonic){
    stop();
    const auto checked=ProtectedPackage::inspect(path,identity_.publisher,identity_.product);
    if(!checked.package)return checked.error;
    if(!lease_.accept(token,identity_.leaseAuthority,identity_.issuer,identity_.device,identity_.deviceKey,checked.package->sha256(),utc,monotonic,identity_.product))
        return "paid_access_required_or_expired";
    if(checked.package->payload_!=nativeDescriptor(identity_.product)){stop();return "native_engine_package_mismatch";}
    // Derive possession here: caller identity strings cannot replace this key.
    DeviceKey device;
    if(!device.open(keyName_) || device.id()!=identity_.deviceKey){stop();return "native_device_key_mismatch";}
    QByteArray nonce(32,0);for(int i=0;i<32;i+=4){const auto n=QRandomGenerator::system()->generate();std::memcpy(nonce.data()+i,&n,4);}
    const auto challenge=QByteArray("apollo-native-device-v1\n")+nonce+checked.package->sha256().toLatin1()+QCryptographicHash::hash(token,QCryptographicHash::Sha256);
    if(!DeviceKey::verify(device.publicSpki(),challenge,device.sign(challenge))){stop();return "native_device_proof_failed";}
    hash_=checked.package->sha256();running_=true;return {};
}
QByteArray ProtectedExecution::nativeDescriptor(const QString& product){
    if(product=="aim-engine" || product=="auto-green")return QJsonDocument(QJsonObject{{"schema",1},
        {"engine",product=="aim-engine"?"apollo.aim.tracker/1":"apollo.green.planner/1"},
        {"implementationSha256",QStringLiteral(APOLLO_PAID_IMPLEMENTATION_SHA256)},
        {"input",product=="aim-engine"?"apollo.aim-detections/1":"apollo.meter-detections/1"},
        {"output",product=="aim-engine"?"APAI/1":"APMG/1"}}).toJson(QJsonDocument::Compact);
    if(product!="auto-swing")return {};
    return QJsonDocument(QJsonObject{{"schema",1},{"engine","apollo.mlb.calibrated/1"},{"implementationSha256",QStringLiteral(APOLLO_MLB_IMPLEMENTATION_SHA256)},
        {"input","apollo.ball-detections/1"},{"output","APSW/3"}}).toJson(QJsonDocument::Compact);
}
QString ProtectedExecution::renew(const QByteArray& token,qint64 utc,qint64 monotonic){
    if(!running_ || !lease_.valid(hash_,utc,monotonic) || !lease_.accept(token,identity_.leaseAuthority,identity_.issuer,identity_.device,identity_.deviceKey,hash_,utc,monotonic,identity_.product)){
        stop();return "paid_access_required_or_expired";
    }
    return {};
}
QString ProtectedExecution::configure(const QJsonObject& settings){
    configured_=previewConfigured_=false;
    // Ordinary swing settings preserve the already-confirmed strike zone.
    // Clear that engine only when crossing the exclusive pitching boundary.
    if(pinpointMode_ || assistedMode_ || settings.contains("assisted_pitch") || settings.contains("pinpoint_profile"))engine_.stop();
    pinpointMode_=assistedMode_=false;pinpoint_.stop();assisted_.stop();
    settings_.reset();calibration_.reset();modelHash_.clear();frameError_.clear();
    const auto utc=QDateTime::currentSecsSinceEpoch(),mono=static_cast<qint64>(cv::WorkerHost::monotonicMs());
    if(!running_ || !lease_.valid(hash_,utc,mono)){stop();return "paid_access_required_or_expired";}
    if(settings.contains("assisted_pitch")){
        if(identity_.product!="auto-swing")return "Assisted Pitching requires the matching Auto Swing license.";
        QString error;assistedMode_=configured_=assisted_.configure(settings["assisted_pitch"].toObject(),error);return error;
    }
    if(settings.contains("pinpoint_profile")){
        if(identity_.product!="auto-swing")return "Pinpoint requires the matching MLB license.";
        QString error;pinpointMode_=configured_=pinpoint_.configure(settings,error);return error;
    }
    if(identity_.product!="auto-swing"){
        const auto path=settings[identity_.product=="aim-engine"?"aim_model":"meter_model"].toString();
        QByteArray modelHash(32,0);
        if(!path.isEmpty()||identity_.product=="aim-engine"){
            QFile file(path);if(!file.open(QIODevice::ReadOnly)||file.size()>65536){paid_.stop();return "Choose a valid detection model.";}
            modelHash=QCryptographicHash::hash(file.readAll(),QCryptographicHash::Sha256);
        }
        QString error;configured_=previewConfigured_=paid_.configure(identity_.product,settings,modelHash,error);
        return error;
    }
    QString error;const auto config=mlb::Settings::read(settings,error);if(!config){engine_.stop();return error;}
    QFile model(settings["swing_model"].toString());
    if(!model.open(QIODevice::ReadOnly) || model.size()>65536){engine_.stop();return "Choose a ball model before enabling Auto Swing.";}
    const auto modelHash=QCryptographicHash::hash(model.readAll(),QCryptographicHash::Sha256);
    previewConfigured_=engine_.configurePreview(*config,modelHash,error);
    if(!previewConfigured_)return error;
    settings_=*config;modelHash_=modelHash;
    QFile calibration(settings["swing_contact_profile"].toString());
    if(!calibration.open(QIODevice::ReadOnly) || calibration.size()>256000)return "Import a reviewed timing calibration for this model and swing button.";
    const auto reference=mlb::Calibration::read(QJsonDocument::fromJson(calibration.readAll()).object(),QString::fromLatin1(modelHash.toHex()),error);
    if(!reference)return error;
    configured_=engine_.configure(*config,*reference,modelHash,error);
    if(configured_)calibration_=*reference;
    return error;
}
mlb::Output ProtectedExecution::process(const QByteArray& detections,int width,int height,qint64 capturedNs,const cv::ControllerInput& controller){
    return processAt(detections,width,height,capturedNs,static_cast<qint64>(cv::WorkerHost::monotonicNs()),QDateTime::currentSecsSinceEpoch(),static_cast<qint64>(cv::WorkerHost::monotonicMs()),controller);
}
mlb::Output ProtectedExecution::processAt(const QByteArray& detections,int width,int height,qint64 capturedNs,qint64 nowNs,qint64 utc,qint64 mono,const cv::ControllerInput& controller){
    // Mandatory check even when callers skip the GUI/account layer. No IO,
    // network, key-store access or signature verification in this frame path.
    if(!running_ || !lease_.valid(hash_,utc,mono)){stop();return {{},productName(identity_.product)+" license expired. Sign in and check your license.",{}, {}};}
    if(pinpointMode_ || assistedMode_)return {{},"Close Pinpoint practice before starting Auto Swing.",{}, {}};
    if(identity_.product!="auto-swing")return configured_?paid_.process(detections,width,height,capturedNs,nowNs,controller):mlb::Output{{},"Configure the licensed detector before starting output.",{}, {}};
    if(!previewConfigured_ && frameError_.isEmpty())return {{},"Auto Swing needs a ball model.",{}, {}};
    QString error;const auto frame=mlb::Frame::decode(detections,width,height,capturedNs,nowNs,error);
    if(!frame){
        engine_.stop();configured_=previewConfigured_=false;frameError_=error;
        if(settings_){settings_->enabled=false;settings_->pciEnabled=false;}
        return {{},error,{}, {}};
    }
    if(!frameError_.isEmpty()){
        if(!settings_ || !frame->fresh || !frame->newFrame || !frame->modelReady || frame->overflow ||
           frame->modelHash!=modelHash_ || frame->revision!=settings_->revision)
            return {{},"Waiting for fresh ball detections from the selected model. Auto Swing is off.",{}, {}};
        // Cancelled commands and tracking history stay discarded. A new engine
        // session may preview again; enabling output requires a settings change.
        if(calibration_)configured_=engine_.configure(*settings_,*calibration_,modelHash_,error);
        previewConfigured_=configured_ || engine_.configurePreview(*settings_,modelHash_,error);
        if(!previewConfigured_)return {{},error,{}, {}};
        frameError_.clear();
    }
    return engine_.step(*frame);
}
void ProtectedExecution::observePinpoint(const QImage& image,std::uint64_t captured,std::uint64_t sequence){
    if(!running_ || !lease_.valid(hash_,QDateTime::currentSecsSinceEpoch(),cv::WorkerHost::monotonicMs())){stop();return;}
    if(identity_.product=="auto-swing" && pinpointMode_ && configured_)
        pinpoint_.observe(image,captured,sequence,cv::WorkerHost::monotonicNs());
}
mlb::PinpointOutput ProtectedExecution::stepPinpoint(const mlb::PinpointInput& input){
    if(!running_ || !lease_.valid(hash_,QDateTime::currentSecsSinceEpoch(),cv::WorkerHost::monotonicMs())){
        stop();return {{},"MLB access ended. Pitching stopped."};
    }
    if(identity_.product!="auto-swing" || !pinpointMode_ || !configured_)return {{},"Save a valid Pinpoint practice calibration first."};
    auto current=input;current.nowNs=cv::WorkerHost::monotonicNs();
    return pinpoint_.step(current);
}
QString ProtectedExecution::observeAssistedPitch(const QJsonObject& observation){
    if(!running_ || !lease_.valid(hash_,QDateTime::currentSecsSinceEpoch(),cv::WorkerHost::monotonicMs())){
        stop();return "Auto Swing access ended. Assisted Pitching stopped.";
    }
    if(identity_.product!="auto-swing" || !assistedMode_ || !configured_)return "Start licensed Assisted Pitching first.";
    const auto error=assisted_.observe(observation,cv::WorkerHost::monotonicNs());
    if(!error.isEmpty())configured_=false;
    return error;
}
mlb::AssistedResult ProtectedExecution::stepAssistedPitch(const practice::AssistInput& input){
    if(!running_ || !lease_.valid(hash_,QDateTime::currentSecsSinceEpoch(),cv::WorkerHost::monotonicMs())){
        stop();return {{{{},"Auto Swing access ended. Assisted Pitching stopped."}}, {}};
    }
    if(identity_.product!="auto-swing" || !assistedMode_ || !configured_)
        return {{{{},"Start licensed Assisted Pitching first."}}, {}};
    auto current=input;current.now=cv::WorkerHost::monotonicNs();return assisted_.step(current);
}

}
