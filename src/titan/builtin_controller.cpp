#include "builtin_controller.h"
#include "program_protocol.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace apollo::titan {
namespace {
#include "controller_catalog.generated.h"
constexpr char prefix[] = "apollo-controller:";
}
QString BuiltinController::reference() const { return QString::fromLatin1(prefix) + id; }
QString BuiltinController::sha256() const {
    return QString::fromLatin1(QCryptographicHash::hash(bytecode,QCryptographicHash::Sha256).toHex());
}
QString BuiltinController::displayTitle() const { return title + " v" + version; }
QJsonObject BuiltinController::receipt(const QString& action) const {
    return {{"inputKind","embedded-controller"},{"controllerId",id},{"controllerTitle",displayTitle()},
        {"preparedSourcePath",reference()},{"sourceHash",sha256()},{"packageHash",sha256()},
        {"bytecodeHash",sha256()},{"bytecodeBytes",bytecode.size()},{"compileConfirmed",action=="Compile"}};
}
QStringList builtinControllerIds() {
    QStringList result; for(const auto& image:controllerImages) result.append(QString::fromLatin1(image.id)); return result;
}
std::optional<BuiltinController> builtinController(const QString& id) {
    for(const auto& entry:controllerImages) {
        if(id!=QString::fromLatin1(entry.id)) continue;
        const auto bytes=QByteArray::fromHex(entry.hex);
        const auto image=inspectProgramImage(std::span(reinterpret_cast<const std::uint8_t*>(bytes.constData()),bytes.size()));
        if(!image) return {};
        return BuiltinController{id,QString::fromStdString(image->metadata.title),
            QString("%1.%2").arg(image->metadata.majorVersion).arg(image->metadata.minorVersion,2,10,QChar('0')),bytes};
    }
    return {};
}
std::optional<BuiltinController> controllerFromReference(const QString& reference) {
    if(!reference.startsWith(QLatin1String(prefix))) return {};
    return builtinController(reference.mid(int(sizeof(prefix)-1)));
}
QString unredirectedFileHash(const QString& path) {
    if(QDir::fromNativeSeparators(path).split('/').contains("..")) return {};
    QFileInfo current(path);
    if(!current.isFile()) return {};
    for(;;) {
        if(current.isSymLink() || current.isJunction()) return {};
#ifdef _WIN32
        const auto attrs=GetFileAttributesW(reinterpret_cast<LPCWSTR>(current.absoluteFilePath().utf16()));
        if(attrs==INVALID_FILE_ATTRIBUTES || (attrs&FILE_ATTRIBUTE_REPARSE_POINT)) return {};
#endif
        const auto parent=current.absoluteDir().absolutePath();
        if(parent==current.absoluteFilePath()) break;
        current.setFile(parent);
    }
    QFile file(path); if(!file.open(QIODevice::ReadOnly)) return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if(!hash.addData(&file)) return {};
    return QString::fromLatin1(hash.result().toHex());
}
}
