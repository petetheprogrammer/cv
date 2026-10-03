#pragma once
#include <QByteArray>
#include <QString>
#include <memory>
namespace apollo::licensing {
// Per-Windows-user, persisted CNG key. Private material never leaves the KSP.
// Provider selection is a local protection claim, not remote attestation.
class DeviceKey {
public:
    DeviceKey(); ~DeviceKey();
    DeviceKey(const DeviceKey&) = delete;
    bool open(const QString& name, bool softwareOnly = false);
    QByteArray publicSpki() const;
    QByteArray sign(const QByteArray& message) const;
    QString id() const;
    QString protection() const;
    bool exportable() const;
    // Only for explicitly named throwaway keys in automated tests.
    bool deleteTestKey();
    static bool verify(const QByteArray& spki, const QByteArray& message, const QByteArray& signature);
private:
    struct Impl; std::unique_ptr<Impl> impl_;
};
}
