#pragma once
#include <QByteArray>
#include <QString>
#include <QUrl>
#include <atomic>
#include <optional>

namespace apollo::remote {
// Browser authentication is separate from local PS5 pairing and Apollo licensing.
// No password UI, token persistence, third-party lookup service or URL logging.
QUrl psnAuthorizationUrl(const QString& state);
std::optional<QString> psnAuthorizationCode(const QString& callback,const QString& state,QString& error);
std::optional<QByteArray> psnAccountId(const QString& decimal);
std::optional<QByteArray> psnAccountFromCode(QString code,const std::atomic_bool& cancel,QString& error);
}
