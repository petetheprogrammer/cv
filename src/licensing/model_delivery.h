#pragma once
#include <QObject>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QSaveFile>
#include <QLockFile>
#include <QCryptographicHash>
#include <memory>
#include <functional>

namespace apollo::licensing {
// A signed assignment selects data, never grants execution or releases a key.
QJsonObject verifyModelAssignment(const QByteArray& token,const QByteArray& authority,const QString& issuer,
    const QString& device,const QString& key,const QString& product,const QString& target,const QString& nonce,qint64 now);
bool validModelBundle(const QJsonObject& bundle,const QString& product,const QString& target,const QString& clientVersion);

class ModelDelivery final:public QObject {
public:
    using Done=std::function<void(QJsonObject,QString)>;
    using Fetch=std::function<void(const QString&,const QString&,Done)>;
    ModelDelivery(const QString& root,const QString& issuer,QObject* parent=nullptr);
    ~ModelDelivery() override;
    void prepare(const QString& product,const QString& target,const QString& clientVersion,const Fetch& fetch);
    void cancel();
    bool ready() const{return ready_;}
    bool busy() const{return busy_;}
    QString detail() const{return detail_;}
    int bundlePercent() const;
    QString error() const{return error_;}
    QString manifest() const;
    QString calibration(const QString& context) const;
    // Called only after the worker actually reports this model loaded.
    // Deletes old owned cache directories, never arbitrary saved/user paths.
    bool confirmLoaded(const QString& manifest);
private:
    void next();void fail(const QString& error);bool verifyFiles() const;
    QString root_,issuer_,product_,target_,directory_,detail_,error_;
    QJsonObject bundle_;int nextFile_{};quint64 generation_{};
    bool busy_{},ready_{},requested_{},confirmed_{};
    QNetworkAccessManager network_;QNetworkReply* reply_{};
    std::unique_ptr<QSaveFile> output_;std::unique_ptr<QCryptographicHash> hash_;
    std::unique_ptr<QLockFile> lock_;
    qint64 received_{},expected_{};
};
}
