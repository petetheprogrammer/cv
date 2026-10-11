#pragma once
#include <QByteArray>
#include <QString>
#include <QUuid>

namespace apollo::remote {
// Opaque pairing records, encrypted for the current Windows user with DPAPI.
// Does not read/import Sony or Chiaki credentials, or create a PS5 pairing.
class CredentialStore final {
public:
    explicit CredentialStore(QString directory);
    static constexpr qsizetype RecordLimit = 16384;
    bool save(const QUuid& recordId, const QByteArray& plaintext, QString& error) const;
    bool load(const QUuid& recordId, QByteArray& plaintext, QString& error) const;
    bool remove(const QUuid& recordId, QString& error) const;
private:
    QString path(const QUuid& recordId) const;
    QString directory_;
};
}
