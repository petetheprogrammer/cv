#pragma once
#include <QByteArray>
#include <QDateTime>
#include <QJsonObject>

namespace apollo::licensing {
// A local snapshot has neither account/device binding nor an observed public IP.
QJsonObject profileSnapshot(const QByteArray& output,const QJsonObject& context,
                            const QDateTime& collectedAt);
bool freshProfileSnapshot(const QJsonObject& snapshot,const QDateTime& now);
}
