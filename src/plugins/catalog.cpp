#include "plugins/catalog.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QRegularExpression>
#include <QSet>
#include <QVector>

#include <algorithm>

namespace apollo::plugins {
namespace {

constexpr qint64 maximumManifestBytes = 64 * 1024;
constexpr int maximumJsonNodes = 4096;
constexpr int maximumJsonDepth = 16;
constexpr int maximumManifests = 256;
constexpr int maximumDirectories = 1024;
constexpr int maximumDirectoryDepth = 6;
constexpr int maximumDirectoryEntries = 8192;

const QSet<QString> categories{
    "input", "processing", "output", "capture", "scripting", "display", "utility"};
const QSet<QString> runtimes{"builtin", "python", "native"};
const QSet<QString> allowedCapabilities{
    "controller.input", "controller.output", "keyboard.input", "mouse.input",
    "video.capture", "audio.capture", "filesystem.read", "filesystem.write",
    "network", "gpu", "subprocess"};
const QSet<QString> fieldNames{
    "id", "displayName", "version", "apiVersion", "category", "runtime",
    "entrypoint", "architectures", "dependencies", "requiredDevices",
    "capabilities", "configurationSchema"};

Entry reject(Entry entry, const QString& reason)
{
    entry.valid = false;
    entry.error = reason;
    return entry;
}

bool boundedJson(const QJsonValue& value, int depth, int& nodes)
{
    if (++nodes > maximumJsonNodes || depth > maximumJsonDepth)
        return false;
    if (value.isArray()) {
        for (const auto& child : value.toArray()) {
            if (!boundedJson(child, depth + 1, nodes))
                return false;
        }
    } else if (value.isObject()) {
        const auto object = value.toObject();
        for (auto it = object.constBegin(); it != object.constEnd(); ++it) {
            if (!boundedJson(it.value(), depth + 1, nodes))
                return false;
        }
    }
    return true;
}

bool isIdentifier(const QString& value)
{
    static const QRegularExpression pattern(
        QStringLiteral("^[a-z][a-z0-9]*(?:\\.[a-z][a-z0-9-]*){2,}$"));
    return value.size() <= 128 && pattern.match(value).hasMatch();
}

bool isSemanticVersion(const QString& value)
{
    // SemVer 2.0: numeric prerelease identifiers may not have leading zeroes.
    static const QRegularExpression pattern(QStringLiteral(
        "^(0|[1-9][0-9]*)\\.(0|[1-9][0-9]*)\\.(0|[1-9][0-9]*)"
        "(?:-((?:0|[1-9][0-9]*|[0-9]*[A-Za-z-][0-9A-Za-z-]*)"
        "(?:\\.(?:0|[1-9][0-9]*|[0-9]*[A-Za-z-][0-9A-Za-z-]*))*))?"
        "(?:\\+[0-9A-Za-z-]+(?:\\.[0-9A-Za-z-]+)*)?$"));
    return value.size() <= 128 && pattern.match(value).hasMatch();
}

bool readString(const QJsonObject& object, const QString& name, QString& target)
{
    const auto value = object.value(name);
    if (!value.isString())
        return false;
    target = value.toString();
    if (target.isEmpty() || target.size() > 512 || target != target.trimmed())
        return false;
    for (const auto character : target) {
        if (character.unicode() < 0x20 || character.unicode() == 0x7f)
            return false;
    }
    return true;
}

bool readStrings(const QJsonObject& object, const QString& name, QStringList& target)
{
    const auto value = object.value(name);
    if (!value.isArray() || value.toArray().size() > 64)
        return false;
    QSet<QString> seen;
    for (const auto& element : value.toArray()) {
        if (!element.isString())
            return false;
        const auto text = element.toString();
        if (text.isEmpty() || text.size() > 256 || text != text.trimmed() || seen.contains(text))
            return false;
        for (const auto character : text) {
            if (character.unicode() < 0x20 || character.unicode() == 0x7f)
                return false;
        }
        seen.insert(text);
        target.append(text);
    }
    return true;
}

bool confinedEntrypoint(const QString& manifestPath, const QString& entrypoint)
{
    // Use a platform-independent portable relative path; colons and backslashes
    // are forbidden even on non-Windows hosts (drive paths, ADS, UNC ambiguity).
    if (QDir::isAbsolutePath(entrypoint) || entrypoint.contains(':') || entrypoint.contains('\\'))
        return false;
    const auto components = entrypoint.split('/');
    for (const auto& component : components) {
        if (component.isEmpty() || component == "." || component == ".."
            || component.endsWith('.') || component.endsWith(' '))
            return false;
    }
    const QFileInfo manifest(manifestPath);
    const auto root = manifest.dir().canonicalPath();
    if (root.isEmpty())
        return false;
    const QFileInfo candidate(QDir(root).filePath(entrypoint));
    if (!candidate.isFile() || candidate.isSymLink())
        return false;
    const auto canonical = candidate.canonicalFilePath();
    const auto prefix = QDir::fromNativeSeparators(root) + '/';
#ifdef Q_OS_WIN
    constexpr auto sensitivity = Qt::CaseInsensitive;
#else
    constexpr auto sensitivity = Qt::CaseSensitive;
#endif
    return !canonical.isEmpty()
        && QDir::fromNativeSeparators(canonical).startsWith(prefix, sensitivity);
}

} // namespace

Entry validateFile(const QString& path)
{
    Entry result;
    result.path = QFileInfo(path).absoluteFilePath();
    const QFileInfo info(result.path);
    if (!info.isFile() || info.isSymLink())
        return reject(result, "Manifest must be a regular, non-symlink file.");
    if (info.size() <= 0 || info.size() > maximumManifestBytes)
        return reject(result, "Manifest must contain between 1 byte and 64 KiB.");
    QFile file(result.path);
    if (!file.open(QIODevice::ReadOnly))
        return reject(result, "Manifest could not be opened for reading.");
    const auto bytes = file.read(maximumManifestBytes + 1);
    if (file.error() != QFileDevice::NoError || bytes.size() > maximumManifestBytes)
        return reject(result, "Manifest could not be read within the 64 KiB limit.");
    QJsonParseError parseError;
    const auto document = QJsonDocument::fromJson(bytes, &parseError);
    if (parseError.error != QJsonParseError::NoError)
        return reject(result, QString("Invalid JSON at byte %1: %2")
            .arg(parseError.offset).arg(parseError.errorString()));
    if (!document.isObject())
        return reject(result, "Manifest root must be an object.");
    int jsonNodes = 0;
    if (!boundedJson(document.object(), 0, jsonNodes))
        return reject(result, "Manifest exceeds the JSON depth or node limit.");
    const auto object = document.object();
    for (auto it = object.constBegin(); it != object.constEnd(); ++it) {
        if (!fieldNames.contains(it.key()))
            return reject(result, "Unknown manifest field: " + it.key());
    }
    auto& manifest = result.manifest;
    struct StringField { const char* name; QString* destination; };
    const StringField strings[]{
        {"id", &manifest.id}, {"displayName", &manifest.displayName},
        {"version", &manifest.version}, {"apiVersion", &manifest.apiVersion},
        {"category", &manifest.category}, {"runtime", &manifest.runtime},
        {"entrypoint", &manifest.entrypoint}};
    for (const auto& field : strings) {
        if (!readString(object, field.name, *field.destination))
            return reject(result, "Expected a nonempty bounded string: " + QString(field.name));
    }
    struct ListField { const char* name; QStringList* destination; };
    const ListField lists[]{
        {"architectures", &manifest.architectures}, {"dependencies", &manifest.dependencies},
        {"requiredDevices", &manifest.requiredDevices}, {"capabilities", &manifest.capabilities}};
    for (const auto& field : lists) {
        if (!readStrings(object, field.name, *field.destination))
            return reject(result, "Expected an array of unique bounded strings: " + QString(field.name));
    }
    if (!object.value("configurationSchema").isObject())
        return reject(result, "configurationSchema must be an object.");
    manifest.configurationSchema = object.value("configurationSchema").toObject();
    if (!isIdentifier(manifest.id))
        return reject(result, "id must be a lowercase dotted identifier with at least three components.");
    if (!isSemanticVersion(manifest.version) || !isSemanticVersion(manifest.apiVersion))
        return reject(result, "version and apiVersion must use semantic version syntax.");
    // This release implements stable API 1.0.0 only. Build metadata has no
    // precedence meaning, while prereleases or newer required APIs are rejected.
    if (manifest.apiVersion.section('+', 0, 0) != "1.0.0")
        return reject(result, "Required API is unavailable; this host provides stable API 1.0.0.");
    if (!categories.contains(manifest.category))
        return reject(result, "Unsupported plugin category.");
    if (!runtimes.contains(manifest.runtime))
        return reject(result, "Unsupported plugin runtime.");
    if (!manifest.architectures.contains("x86_64"))
        return reject(result, "Plugin does not support the x86_64 host architecture.");
    for (const auto& architecture : manifest.architectures) {
        if (architecture != "x86_64" && architecture != "arm64")
            return reject(result, "Unknown architecture name.");
    }
    for (const auto& dependency : manifest.dependencies) {
        if (!isIdentifier(dependency) || dependency == manifest.id)
            return reject(result, "Dependency must be another valid plugin identifier.");
    }
    for (const auto& capability : manifest.capabilities) {
        if (!allowedCapabilities.contains(capability))
            return reject(result, "Unknown capability: " + capability);
    }
    if (manifest.runtime == "builtin") {
        const bool input = manifest.id == "apollo.input.simulated"
            && manifest.category == "input"
            && manifest.capabilities == QStringList{"controller.input"};
        const bool output = manifest.id == "apollo.output.simulated"
            && manifest.category == "output"
            && manifest.capabilities == QStringList{"controller.output"};
        if ((!input && !output) || manifest.entrypoint != manifest.id || !manifest.dependencies.isEmpty()
            || !manifest.requiredDevices.isEmpty())
            return reject(result, "Builtin descriptor does not match a compiled-in simulation component.");
    } else {
        if (manifest.id.startsWith("apollo."))
            return reject(result, "The apollo namespace is reserved for compiled-in components.");
        if (!confinedEntrypoint(result.path, manifest.entrypoint))
            return reject(result, "Entrypoint must be an existing regular file confined to the plugin directory.");
        if (manifest.runtime == "python" && !manifest.entrypoint.endsWith(".py", Qt::CaseInsensitive))
            return reject(result, "Python entrypoint must have a .py extension.");
        if (manifest.runtime == "native" && !manifest.entrypoint.endsWith(".dll", Qt::CaseInsensitive))
            return reject(result, "Native Windows entrypoint must have a .dll extension.");
    }
    result.valid = true;
    return result;
}

QList<Entry> discover(const QString& directory)
{
    const QFileInfo root(directory);
    if (!root.isDir()) {
        Entry missing;
        missing.path = root.absoluteFilePath();
        return {reject(missing, "Plugin directory is unavailable.")};
    }
    struct Directory { QString path; int depth; };
    QVector<Directory> pending{{root.absoluteFilePath(), 0}};
    QStringList paths;
    int visited = 0;
    int inspected = 0;
    bool limitReached = false;
    while (!pending.isEmpty()) {
        const auto current = pending.takeLast();
        if (++visited > maximumDirectories) {
            limitReached = true;
            break;
        }
        QDirIterator children(current.path, QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot);
        while (children.hasNext()) {
            if (++inspected > maximumDirectoryEntries) {
                limitReached = true;
                break;
            }
            children.next();
            const auto child = children.fileInfo();
            if (child.isDir()) {
                if (!child.isSymLink()) {
                    if (current.depth < maximumDirectoryDepth
                        && pending.size() + visited < maximumDirectories)
                        pending.append({child.absoluteFilePath(), current.depth + 1});
                    else
                        limitReached = true;
                }
            } else if (child.fileName() == "plugin.json") {
                if (paths.size() >= maximumManifests) {
                    limitReached = true;
                    break;
                }
                paths.append(child.absoluteFilePath());
            }
        }
        if (inspected > maximumDirectoryEntries
            || (paths.size() >= maximumManifests && !pending.isEmpty())) {
            limitReached = true;
            break;
        }
    }
    std::sort(paths.begin(), paths.end());
    QList<Entry> entries;
    QHash<QString, QList<qsizetype>> ids;
    for (const auto& path : paths) {
        auto entry = validateFile(path);
        if (entry.valid)
            ids[entry.manifest.id].append(entries.size());
        entries.append(entry);
    }
    for (auto it = ids.constBegin(); it != ids.constEnd(); ++it) {
        if (it.value().size() > 1) {
            for (const auto index : it.value())
                entries[index] = reject(entries[index], "Duplicate plugin ID: " + it.key());
        }
    }
    if (limitReached) {
        Entry limit;
        limit.path = root.absoluteFilePath();
        entries.append(reject(limit, "Discovery limit reached; catalog is incomplete (256 manifests, 1024 directories, 8192 entries, depth 6)."));
    }
    return entries;
}

} // namespace apollo::plugins
