#pragma once
#include "device_key.h"
#include "lease.h"
#include "menu_lease.h"
#include "protected_package.h"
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
    void redeemKey(const QString& key);
    void refreshAccount(bool activateIfEligible=false);
    void ticket(const QString& subject,const QString& message);
    void revokeSharing(); void acceptSharing(); void collectProfile(bool ticketRefresh=false);
    void selectPackage(const QString& path);
    void startPackage();
    QString status() const{return status_;}
    QString accountEmail() const{return email_;}
    QString connectionDiagnostics() const;
    QString licenseStatus() const;
    bool signedIn() const{return !device_.isEmpty() && !oauth_.token().isEmpty();}
    bool signingIn() const{return signingIn_;}
    bool busy() const{return signingIn_ || redeeming_ || activating_;}
    bool transferNeeded() const{return overview_["needsTransfer"].toBool();}
    QString deviceId() const{return keyReady_?keyId_:QString("Not initialized");}
    QString serverUrl() const;
    QString scriptVersion() const;
    bool executionAllowed() const;
    void requestSwingMenu(bool openWhenReady=true);
    bool swingMenuAllowed() const;
    std::function<void(bool)> swingMenuAccessChanged;
    bool profileAcceptanceNeeded() const{return !device_.isEmpty() && !sharing_;}
    bool protectedExecutionRunning() const{return false;} // Native engine not shipped.
    std::function<void()> changed;
    std::function<void()> authorizationLost;
    std::function<QJsonObject()> profileContext;
private:
    friend struct AccountClientTestAccess;
    using Done=std::function<void(int,const QJsonObject&)>;
    void post(const QString& path,const QJsonObject& value,Done done);
    void request(const QString& path,const QJsonObject& value,Done done,bool get);
    void signedPost(const QString& purpose,const QString& path,const QJsonObject& value,Done done);
    void registerDevice();void renew();void tick();void setStatus(const QString& value);
    void uploadProfile();void sendTicket();void stopSharing();
    std::shared_ptr<DeviceKey> key_=std::make_shared<DeviceKey>();
    bool keyReady_{},renewing_{},sharing_{},uploading_{},wasValid_{};
    bool scannedThisSession_{},signingIn_{},redeeming_{},activating_{},checkingAccount_{},accountOffline_{};
    bool accountRefreshQueued_{},accountActivateQueued_{};
    QString device_,status_{"Sign in, then enter your license key."},subject_,message_,email_;
    QString keyId_,protection_;
    QString packagePath_,packageHash_;
    QByteArray publicSpki_;
    quint64 epoch_{};
    quint64 collectorEpoch_{};
    QString profileFingerprint_;
    qint64 renewAt_{},profileRetryAt_{},accountRefreshAt_{};
    QJsonObject pendingProfile_,overview_;
    // Compiled-in trust endpoint. Only the isolated test friend can replace it;
    // no settings/environment/server response can redirect customer credentials.
    QString issuer_;
    QString signInReference_;
    QStringList signInChecks_;
    QNetworkAccessManager network_;
    QOAuth2AuthorizationCodeFlow oauth_;
    QOAuthHttpServerReplyHandler callback_;
    QTimer timer_,loginTimeout_;
    QSettings settings_;
    QProcess collector_;
    Lease lease_;
    MenuLease menuLease_;
    bool menuChecking_{},menuWanted_{},menuOpenRequested_{},menuWasValid_{};
    qint64 menuRenewAt_{};
    QByteArray leaseToken_;
};
}
