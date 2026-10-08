#pragma once
#include <QDateTime>
#include <QJsonArray>
#include <QJsonObject>
#include <QStringList>
namespace apollo::licensing {
inline constexpr qint64 accountRefreshIntervalMs = 30 * 60 * 1000;
// Display data only. This must never replace package integrity or a signed lease.
inline QString accountLicenseSummary(const QJsonObject& account, qint64 now) {
    QStringList licenses;
    for(const auto& value:account["entitlements"].toArray()) {
        const auto item=value.toObject();const auto end=item["expiresAt"];
        const auto expiry=QDateTime::fromString(end.toString(),Qt::ISODateWithMs);
        if(!end.isNull() && (!expiry.isValid() || expiry.toSecsSinceEpoch()<=now))continue;
        if(item["product"].toString().isEmpty())continue;
        licenses<<item["product"].toString().left(80)+(end.isNull()?QString(" — no expiry"):QString(" — expires ")+expiry.toLocalTime().toString("MMM d, yyyy h:mm AP"));
    }
    if(licenses.isEmpty())return "No active license. Enter your license key below.";
    const auto executableAfter=QDateTime::fromString(account["executableAfter"].toString(),Qt::ISODateWithMs);
    const auto device=account["needsTransfer"].toBool()?QString("Linked to another PC. Open Privacy & device details to move your license."):
        account["activeHere"].toBool() && executableAfter.isValid() && executableAfter.toSecsSinceEpoch()>now?QString("Linked to this PC. Waiting for the previous PC's signed access to expire."):
        account["activeHere"].toBool()?QString("License linked to this PC."):QString("License saved to your account; this PC is not linked yet. Sign in again to link it.");
    return device+"\n"+licenses.join('\n');
}
inline bool accountHasAccess(const QJsonObject& account, qint64 now) {
    for(const auto& value:account["entitlements"].toArray()) {
        const auto item=value.toObject();const auto end=item["expiresAt"];
        const auto expiry=QDateTime::fromString(end.toString(),Qt::ISODateWithMs);
        if(!item["product"].toString().isEmpty() && (end.isNull() || (expiry.isValid() && expiry.toSecsSinceEpoch()>now)))return true;
    }
    return false;
}
}
