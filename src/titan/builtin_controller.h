#pragma once
#include <QByteArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <optional>

namespace apollo::titan {
inline constexpr char builtinControllerMime[] = "application/x-apollo-builtin-controller";
struct BuiltinController {
    QString id, title, version;
    QByteArray bytecode;
    QString reference() const;
    QString sha256() const;
    QString displayTitle() const;
    QJsonObject receipt(const QString& action) const;
};
QStringList builtinControllerIds();
std::optional<BuiltinController> builtinController(const QString& id);
std::optional<BuiltinController> controllerFromReference(const QString& reference);
// Existing-file identity, rejecting links/reparse points but accepting Windows
// short/full aliases. Used to pin the native installer throughout review.
QString unredirectedFileHash(const QString& path);
}
