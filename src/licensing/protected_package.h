#pragma once
#include "lease.h"
#include <functional>
#include <optional>
namespace apollo::licensing {
// A commercial package is a signed native payload, never a Python filename.
// Publication and native-engine execution are intentionally not implemented yet.
class VerifiedPackage {
public:
    const QString& product() const { return product_; }
    const QString& id() const { return id_; }
    const QString& version() const { return version_; }
    const QString& sha256() const { return sha256_; }
private:
    friend class ProtectedPackage;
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
    void stop(){lease_.clear();running_=false;}
    bool running() const{return running_;}
    static constexpr bool engineAvailable(){return false;}
private:
    ProtectedIdentity identity_;Lease lease_;bool running_{};
};
}
