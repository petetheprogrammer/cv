#pragma once
#include <QFileInfo>
namespace apollo::cv {
// Keep original manifest bytes (and calibration identity) when shipping an
// encrypted sibling. Runtime authenticates its header, manifest and contents.
inline QString distributedModelPath(const QString& path) {
    const QFileInfo file(path);
    if (file.suffix().compare("onnx", Qt::CaseInsensitive)==0) {
        const auto encrypted=path.left(path.size()-5)+".ennx";
        if(QFileInfo(encrypted).isFile())return encrypted;
    }
    return path;
}
inline bool distributedModelFile(const QString& path) {
    const auto resolved=distributedModelPath(path); const QFileInfo info(resolved);
    return info.isFile() && (info.suffix().compare("onnx",Qt::CaseInsensitive)==0 || info.suffix().compare("ennx",Qt::CaseInsensitive)==0);
}
}
