#pragma once
#include "release.h"
#include <QNetworkRequest>
#include <QStringList>
#include <atomic>
#include <functional>

namespace apollo::updates {
struct ReuseResult {
    enum Status { Fallback, Ready, Cancelled } status{Fallback};
    qint64 downloaded{}, reused{};
};
// An optimization only: cached ZIP records are untrusted until the COMPLETE
// reconstructed package matches the SHA-256 in the verified release manifest.
// Run on a worker thread. No partial file is committed on failure/cancellation.
ReuseResult reusePackage(const Release& release, QNetworkRequest request,
    const QStringList& bases, const QString& destination, const std::atomic_bool& cancelled,
    const std::function<void(qint64)>& progress = {}, bool loopbackTest = false);
QStringList installedPackageBases(const QString& binaryDirectory, const QString& version,
                                  const QString& channel, const QString& dataDirectory);
}
