#pragma once
#include "lease.h"
#include <functional>
#include <optional>
#include "mlb/engine.h"
#include "mlb/pinpoint.h"
#include "mlb/assisted_session.h"
#include "paid/engine.h"
namespace apollo::licensing {
// A commercial package is a signed native payload, never a Python filename.
class VerifiedPackage {
public:
    const QString& product() const { return product_; }
    const QString& id() const { return id_; }
    const QString& version() const { return version_; }
    const QString& sha256() const { return sha256_; }
private:
    friend class ProtectedPackage;
    friend class ProtectedExecution;
    QString product_,id_,version_,sha256_;
    QByteArray payload_; // immutable verified snapshot, not a path to reread/load
};
struct PackageCheck { std::optional<VerifiedPackage> package; QString error; };
class ProtectedPackage {
public:
    static PackageCheck inspect(const QString& path,const QByteArray& publisher,const QString& expectedProduct);
    static PackageCheck verify(const QByteArray& bytes,const QByteArray& publisher,const QString& expectedProduct);
};
struct ProtectedIdentity {
    QByteArray publisher,leaseAuthority;
    QString issuer,device,deviceKey;
    QString product{"auto-swing"};
};
// Non-optional boundary used by direct/native entry and live package switching.
// No Python fallback, environment bypass, DLL loading, USB or capture calls.
class ProtectedExecution {
public:
    explicit ProtectedExecution(ProtectedIdentity identity):identity_(std::move(identity)){}
    QString start(const QString& path,const QByteArray& token,qint64 utc,qint64 monotonic);
    QString switchPackage(const QString& path,const QByteArray& token,qint64 utc,qint64 monotonic) {
        stop();return start(path,token,utc,monotonic);
    }
    QString renew(const QByteArray& token,qint64 utc,qint64 monotonic);
    // File IO is outside the frame path. No native code or lease enters Python.
    QString configure(const QJsonObject& settings);
    mlb::Output process(const QByteArray& detections,int width,int height,qint64 capturedNs,const cv::ControllerInput& controller={});
    void observePinpoint(const QImage&,std::uint64_t capturedNs,std::uint64_t sequence);
    mlb::PinpointOutput stepPinpoint(const mlb::PinpointInput&);
    QString observeAssistedPitch(const QJsonObject&);
    mlb::AssistedResult stepAssistedPitch(const practice::AssistInput&);
    void stopAssistedPitch(){assisted_.stop();if(assistedMode_)configured_=false;}
    void stop(){assisted_.stop();assistedMode_=false;lease_.clear();running_=configured_=previewConfigured_=pinpointMode_=false;hash_.clear();engine_.stop();pinpoint_.stop();paid_.stop();settings_.reset();calibration_.reset();modelHash_.clear();frameError_.clear();}
    bool running() const{return running_;}
    bool configured() const{return running_ && configured_;}
    QJsonObject diagnostic() const{return running_?engine_.diagnostic():QJsonObject{};}
    static constexpr bool engineAvailable(){return true;}
    static QByteArray nativeDescriptor(const QString& product="auto-swing");
private:
    friend struct ProtectedExecutionTestAccess;
    mlb::Output processAt(const QByteArray&,int,int,qint64,qint64,qint64,qint64,const cv::ControllerInput& controller={});
    ProtectedIdentity identity_;Lease lease_;bool running_{},configured_{},previewConfigured_{};
    QString hash_,keyName_{"Apollo.DeviceIdentity.v1"};
    mlb::Engine engine_;
    mlb::PinpointEngine pinpoint_;
    bool pinpointMode_{},assistedMode_{};
    mlb::AssistedSession assisted_;
    paid::Engine paid_;
    // Validated local setup survives a transient detector fault. Recovery uses
    // only these snapshots, requires fresh matching input, and never re-arms.
    std::optional<mlb::Settings> settings_;
    std::optional<mlb::Calibration> calibration_;
    QByteArray modelHash_;
    QString frameError_;
};
}
