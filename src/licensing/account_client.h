#pragma once
#include "device_key.h"
#include "lease.h"
#include <QObject>
#include <QNetworkAccessManager>
#include <QOAuth2AuthorizationCodeFlow>
#include <QOAuthHttpServerReplyHandler>
#include <QTimer>
#include <QSettings>
#include <QProcess>
#include <functional>
#include <memory>
namespace apollo::licensing {
class AccountClient final : public QObject {
public:
    AccountClient(const QString& settingsDirectory,QObject* parent=nullptr);
    ~AccountClient() override;
    void signIn(); void signOut(); void activate(bool transfer=false);
    void ticket(const QString& subject,const QString& message);
    void revokeSharing(); void collectProfile(bool ticketRefresh=false);
    QString blockReason(const QString& script) const;
    QString status() const{return status_;}
    QString deviceId() const{return keyReady_?keyId_:QString("Not initialized");}
    QString serverUrl() const;
    QString scriptVersion() const;
    bool executionAllowed() const;
    bool isPaidScript(const QString& script) const{return paid(script);}
    std::function<void()> changed;
    std::function<void()> authorizationLost;
    std::function<QJsonObject()> profileContext;
private:
    using Done=std::function<void(int,const QJsonObject&)>;
    void post(const QString& path,const QJsonObject& value,Done done);
    void signedPost(const QString& purpose,const QString& path,const QJsonObject& value,Done done);
    void registerDevice();void renew();void tick();void setStatus(const QString& value);
    void uploadProfile();void sendTicket();
    bool paid(const QString& script) const;
    std::shared_ptr<DeviceKey> key_=std::make_shared<DeviceKey>();
    bool keyReady_{},renewing_{},sharing_{},uploading_{},wasValid_{};
    bool scannedThisSession_{};
    QString device_,status_{"Sign in to activate paid scripts."},subject_,message_;
    QString keyId_,protection_;
    QByteArray publicSpki_;
    quint64 epoch_{};
    quint64 collectorEpoch_{};
    QString profileFingerprint_;
    qint64 renewAt_{},profileRetryAt_{};
    QJsonObject pendingProfile_;
    QNetworkAccessManager network_;
    QOAuth2AuthorizationCodeFlow oauth_;
    QOAuthHttpServerReplyHandler callback_;
    QTimer timer_,loginTimeout_;
    QSettings settings_;
    QProcess collector_;
    Lease lease_;
};
}
