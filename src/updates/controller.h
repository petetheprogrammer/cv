#pragma once
#include "installer.h"
#include "access_session.h"
#include "package_reuse.h"
#include <QObject>
#include <QNetworkAccessManager>
#include <QPointer>
#include <QSaveFile>
#include <QSettings>
#include <QTemporaryDir>
#include <QFutureWatcher>
#include <QCryptographicHash>
#include <functional>
class QNetworkReply;
namespace apollo::updates {
struct Config {
    QUrl manifestUrl;
    QByteArray spki;
    QString version, channel{"stable"}, binaryDirectory, dataDirectory;
    bool localTest{};
    AccessSettings access;
};
Config productionConfig(const QString& dataDirectory);
class Controller final:public QObject {
    Q_OBJECT
public:
    enum class State { Idle, SignInRequired, SigningIn, Checking, Available, Downloading, Verifying, Ready, Applying, Error };
    explicit Controller(Config config,QObject* parent=nullptr);
    ~Controller() override;
    void check();
    void signIn();
    void download();
    void cancel();
    bool apply(); // caller must first quiesce the app, then close it on success
    bool configured() const;
    // A previously verified newer release remains required through an outage.
    bool updateRequired() const{return updateRequired_;}
    QString requiredVersion() const{return requiredVersion_;}
    State state() const{return state_;}
    QString message() const{return message_;}
    QString currentVersion() const{return config_.version;}
    const Release& release() const{return release_;}
    int progress() const{return progress_;}
    std::function<QString()> restartBlockReason;
    std::function<void()> restartRequested;
signals:
    void changed();
private:
    void setState(State state,QString message);
    void fail(QString error);
    Trust trust() const;
    void restoreRequirement();
    void verifyDownload();
    void fullDownload();
    bool accessRequired() const;
    bool authorize(QNetworkRequest& request);
    Config config_;
    QSettings settings_;
    QNetworkAccessManager network_;
    std::unique_ptr<AccessSession> access_;
    QPointer<QNetworkReply> reply_;
    QFutureWatcher<QString> verification_;
    QFutureWatcher<ReuseResult> reuse_;
    std::shared_ptr<std::atomic_bool> reuseCancelled_;
    bool reusePending_{};
    int reuseGeneration_{};
    std::unique_ptr<QTemporaryDir> stage_;
    std::unique_ptr<QSaveFile> file_;
    std::shared_ptr<Installer> installer_;
    QCryptographicHash hash_{QCryptographicHash::Sha256};
    Release release_;
    QByteArray manifest_;
    State state_{State::Idle};
    QString message_;
    bool updateRequired_{};
    QString requiredVersion_;
    qint64 bytes_{};
    int progress_{},generation_{};
};
}
