#pragma once

#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

namespace apollo::plugins {

// This API describes discovery only. Acceptance never grants permissions or runs code.
struct Manifest {
    QString id;
    QString displayName;
    QString version;
    QString apiVersion;
    QString category;
    QString runtime;
    QString entrypoint;
    QStringList architectures;
    QStringList dependencies;
    QStringList requiredDevices;
    QStringList capabilities;
    QJsonObject configurationSchema;
};

struct Entry {
    QString path;
    Manifest manifest;
    bool valid = false;
    QString error;
};

// The manifest must be a regular, non-symlink file, at most 64 KiB.
Entry validateFile(const QString& path);

// Finds plugin.json files beneath directory without following directory symlinks.
// Duplicate IDs reject every otherwise valid entry bearing that ID.
QList<Entry> discover(const QString& directory);

} // namespace apollo::plugins
