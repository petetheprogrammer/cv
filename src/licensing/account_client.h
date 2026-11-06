#pragma once
#include "device_key.h"
#include "lease.h"
#include "menu_lease.h"
#include "protected_package.h"
#include "session_store.h"
#include "activity_journal.h"
#include <QObject>
#include <QNetworkAccessManager>
#include <QOAuth2AuthorizationCodeFlow>
#include <QOAuthHttpServerReplyHandler>
#include <QTimer>
#include <QSettings>
#include <QJsonArray>
#include <QProcess>
#include <functional>
#include <memory>
#include <vector>
namespace apollo::cv { struct FrameResult; }
namespace apollo::licensing {
class AccountClient final : public QObject {
public:
    AccountClient(const QString& settingsDirectory,QObject* parent=nullptr);
    ~AccountClient() override;
    // Local, memory-only startup scan; linking/upload still requires verified sign-in.
    void prepareDeviceProfile();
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
    QString rememberedSignInStatus() const;
    bool signedIn() const{return !device_.isEmpty() && !oauth_.token().isEmpty();}
    bool signingIn() const{return signingIn_;}
    bool restoringSignIn() const{return restoringSession_;}
    bool busy() const{return signingIn_ || redeeming_ || activating_;}
    bool transferNeeded() const{return overview_["needsTransfer"].toBool();}
    QString deviceId() const{return keyReady_?keyId_:QString("Not initialized");}
    QString serverUrl() const;
    QString scriptVersion() const;
    bool executionAllowed() const;
    QString currentProduct() const{return product_;}
    void selectProduct(const QString& product);
    void requestSwingMenu(bool openWhenReady=true);
    bool swingMenuAllowed() const;
    std::function<void(bool)> swingMenuAccessChanged;
    bool profileAcceptanceNeeded() const{return !device_.isEmpty() && !sharing_;}
    bool protectedExecutionRunning() const{return native_ && native_->running();}
    void requestSwingExecution();
    void requestModelKey(const QJsonObject& request,std::function<void(QByteArray,QString)> done);
    void requestModelAssignment(const QString& product,const QString& target,std::function<void(QJsonObject,QString)> done);
    void requestAimGames(std::function<void(QJsonArray,QString)> done);
    void configureSwing(const QJsonObject& settings);
    void stopPackage();
    void recordSwingTrigger(std::span<const std::uint8_t> packet);
    QString swingExecutionError() const;
    QString swingConfigurationError() const{return nativeConfigurationError_;}
    bool swingOutputReady() const{return executionAllowed() && native_ && native_->configured();}
    bool executionPreparing() const{return signedIn() && nativeError_.isEmpty() && (renewing_ || nativeStarting_);}
    mlb::Output processSwing(const cv::FrameResult& frame,const cv::ControllerInput& controller={});
    QString observeAssistedPitch(const QJsonObject& o){return native_?native_->observeAssistedPitch(o):swingExecutionError();}
    mlb::AssistedResult stepAssistedPitch(const practice::AssistInput& i){return native_?native_->stepAssistedPitch(i):mlb::AssistedResult{{{{},swingExecutionError()}},{}};}
    void stopAssistedPitch(){if(native_)native_->stopAssistedPitch();}
    void observePinpoint(const QImage& image,std::uint64_t capturedNs,std::uint64_t sequence){if(native_)native_->observePinpoint(image,capturedNs,sequence);}
    mlb::PinpointOutput stepPinpoint(const mlb::PinpointInput& input){return native_?native_->stepPinpoint(input):mlb::PinpointOutput{{},swingExecutionError()};}
    QJsonObject swingDiagnostic() const{return native_?native_->diagnostic():QJsonObject{};}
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
    void reportActivity();
    ActivityJournal activity_;
    bool activityUploading_{};
    qint64 activityRetryAt_{},versionReportAt_{};
    void ensureDeviceKey(std::function<void(bool)> done);
    void resetSession(bool preserveStartupProfile);
    void startProfileCollector(bool startup);
    void collectedProfile(int code,const QByteArray& output);
    void queueProfile(QJsonObject profile);
    bool useStartupProfile();
    void restoreSession();void resumeDevice();void finishDeviceSignIn(const QJsonObject& reply,bool resumed);
    void rememberSession(const QJsonObject& description);void persistSession();void failResume(bool retryable);
    std::shared_ptr<DeviceKey> key_=std::make_shared<DeviceKey>();
    bool keyReady_{},renewing_{},sharing_{},uploading_{},wasValid_{};
    bool scannedThisSession_{},signingIn_{},redeeming_{},activating_{},checkingAccount_{},accountOffline_{};
    bool accountRefreshQueued_{},accountActivateQueued_{};
    bool keyOpening_{},startupRequested_{},startupProfileEnabled_{},collectorStartup_{};
    bool restoringSession_{},resumeRetry_{},restoreAttempted_{};
    bool sessionSaved_{},sessionRejected_{};
    QString hardwareDigest_;
    SessionStore sessionStore_;
    std::optional<RememberedSession> remembered_;
    qint64 sessionDeadline_{};
    std::vector<std::function<void(bool)>> keyWaiters_;
    quint64 startupGeneration_{};
    QString device_,status_{"Sign in, then enter your license key."},subject_,message_,email_;
    QString keyId_,protection_;
    QString packagePath_,packageHash_;
    QString product_{"auto-swing"};
    quint64 productEpoch_{};
    QByteArray publicSpki_;
    quint64 epoch_{};
    quint64 collectorEpoch_{};
    quint64 collectionGeneration_{},collectorGeneration_{};
    QString profileFingerprint_;
    qint64 renewAt_{},profileRetryAt_{},accountRefreshAt_{};
    QJsonObject pendingProfile_,startupProfile_,overview_;
    // Compiled-in trust endpoint. Only the isolated test friend can replace it;
    // no settings/environment/server response can redirect customer credentials.
    QString issuer_;
    QString signInReference_;
    QStringList signInChecks_;
    QNetworkAccessManager network_;
    QOAuth2AuthorizationCodeFlow oauth_;
    QOAuthHttpServerReplyHandler callback_;
    QTimer timer_,loginTimeout_,collectorTimeout_;
    QSettings settings_;
    QProcess collector_;
    Lease lease_;
    MenuLease menuLease_;
    bool menuChecking_{},menuWanted_{},menuOpenRequested_{},menuWasValid_{};
    qint64 menuRenewAt_{};
    QByteArray leaseToken_;
    void prepareNative();
    std::shared_ptr<ProtectedExecution> native_;
    bool executionWanted_{},nativeStarting_{};
    quint64 nativeEpoch_{};
    QString nativeError_,nativeConfigurationError_;
    QJsonObject nativeSettings_;
};
}
