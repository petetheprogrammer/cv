#pragma once
#include <QByteArray>
#include <QJsonObject>
#include <QStringList>
#include <QUrl>
namespace apollo::updates {
inline constexpr auto packageId="ApolloProject.Apollo";
inline constexpr auto domain="apollo-update-v1\n";
struct Trust {
    QByteArray spki;
    QString channel{"stable"};
    qint64 sequence{};
    QByteArray digest;
    qint64 lastUtc{};
    bool localTest{}; // Only constructed by test executables; never a production UI setting.
};
struct Release {
    QString version, fileName, channel;
    QUrl url;
    QStringList notes;
    qint64 size{}, sequence{}, expires{};
    QByteArray sha256, sha1, digest;
    QJsonObject asset() const;
};
bool acceptRelease(const QByteArray& envelope, const Trust& trust, qint64 utc,
                   Release& release, QString& error);
bool newerVersion(const QString& candidate, const QString& current);
bool verifyFile(const QString& path, const Release& release, QString& error);
}
