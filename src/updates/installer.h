#pragma once
#include "release.h"
#include <memory>
namespace apollo::updates {
// Native Velopack C ABI, loaded only from the executable's own directory.
class Installer {
public:
    Installer(); ~Installer();
    static bool startup();
    static bool installed(const QString& binaryDirectory);
    // May hash a large file: call off the UI thread. Keeps a read-only Windows
    // handle that denies writes/deletes until this process exits or releases it.
    bool prepare(const QString& binaryDirectory,const QString& packageDirectory,
                 const Release& release,QString& error);
    bool apply(QString& error);
private:
    struct Impl;std::unique_ptr<Impl> impl_;
};
}
