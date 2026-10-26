#pragma once
#include <QString>
#include <QJsonObject>
#include <optional>

namespace apollo::licensing {
inline constexpr qint64 rememberedSessionSeconds=7*24*60*60;
struct RememberedSession {
    QString issuer,deviceKey,profileDigest,refreshToken;
    qint64 authenticatedAt{},expiresAt{},lastSeenAt{};
};
QString sessionProfileDigest(const QJsonObject& profile);
bool validRememberedSession(const RememberedSession& session,const QString& issuer,
                            const QString& device,const QString& profile,qint64 now);
class SessionStore {
public:
    explicit SessionStore(QString directory):directory_(std::move(directory)){}
    bool save(const RememberedSession& session,qint64 now) const;
    std::optional<RememberedSession> load(const QString& issuer,const QString& device,const QString& profile,qint64 now) const;
    bool clear() const;
private:
    QString path() const;
    QString directory_;
};
}
