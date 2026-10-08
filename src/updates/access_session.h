#pragma once
#include <QObject>
#include <QByteArray>
#include <QDeadlineTimer>
#include <QFutureWatcher>
#include <QProcess>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>
#include <memory>

namespace apollo::updates {
inline constexpr auto accessHelperSha256 = "f096265ec2fcbe9bb6e2d64268db167ced3fcbb83d894bdb9e2fcdb26f2ea7e2";
struct AccessSettings { QString team, audience; };
bool validAccessSettings(const QUrl& feed, const AccessSettings& settings);
bool sameUpdateOrigin(const QUrl& feed, const QUrl& target);
// Bounds/scope checking only. Cloudflare edge/connector validate the JWT signature;
// this parsing is never entitlement or update-package authenticity verification.
qint64 accessTokenExpiry(const QByteArray& token, const AccessSettings& settings, qint64 now);
bool protectAccessDirectory(const QString& directory);

class AccessSession final : public QObject {
    Q_OBJECT
public:
    AccessSession(QUrl feed, AccessSettings settings, QString helper, QObject* parent=nullptr);
    ~AccessSession() override;
    void start(); // explicit user action only; never called by an automatic update check
    void cancel();
    void forget();
    bool busy() const { return busy_; }
    bool valid() const;
    QByteArray headerFor(const QUrl& target) const;
signals:
    void finished(bool success);
private:
    void complete(bool success);
    void launch();
    QUrl feed_;
    AccessSettings settings_;
    QString helper_;
    QProcess process_;
    QFutureWatcher<bool> helperCheck_;
    QTimer timeout_;
    std::unique_ptr<QTemporaryDir> scratch_;
    QByteArray output_, token_;
    QDeadlineTimer deadline_;
    qint64 expires_{};
    bool busy_{}, cancelled_{};
};
}
