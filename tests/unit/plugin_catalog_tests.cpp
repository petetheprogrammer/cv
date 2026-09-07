#include "plugins/catalog.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>

#include <filesystem>
#include <iostream>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace {

int checks = 0;
int failures = 0;

void check(bool condition, const char* name)
{
    ++checks;
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << name << '\n';
    }
}

bool writeFile(const QString& path, const QByteArray& bytes)
{
    if (!QDir().mkpath(QFileInfo(path).absolutePath()))
        return false;
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}

QJsonObject example()
{
    return {
        {"id", "org.example.diagnostic"}, {"displayName", "Frame diagnostic"},
        {"version", "0.1.0"}, {"apiVersion", "1.0.0"},
        {"category", "processing"}, {"runtime", "python"}, {"entrypoint", "worker.py"},
        {"architectures", QJsonArray{"x86_64"}}, {"dependencies", QJsonArray{}},
        {"configurationSchema", QJsonObject{{"type", "object"}}},
        {"requiredDevices", QJsonArray{}}, {"capabilities", QJsonArray{}}
    };
}

apollo::plugins::Entry validate(const QString& directory, const QJsonObject& object)
{
    const auto path = QDir(directory).filePath("plugin.json");
    check(writeFile(path, QJsonDocument(object).toJson()), "fixture manifest is written");
    return apollo::plugins::validateFile(path);
}

void malformedManifests(const QString& directory)
{
    check(writeFile(QDir(directory).filePath("worker.py"), "# Never executed by these tests.\n"),
        "fixture entrypoint is written");
    check(validate(directory, example()).valid, "valid Python descriptor accepted for catalog only");
    const auto validManifest = example();
    for (auto it = validManifest.constBegin(); it != validManifest.constEnd(); ++it) {
        auto missing = validManifest;
        missing.remove(it.key());
        check(!validate(directory, missing).valid, "every declared field is mandatory");
        auto wrongType = validManifest;
        wrongType[it.key()] = 42;
        check(!validate(directory, wrongType).valid, "wrong mandatory field type rejected");
    }
    struct BadField { const char* field; QJsonValue value; };
    const BadField invalid[]{
        {"id", "Upper.Case.ID"}, {"id", "plugin"}, {"id", "apollo.third.party"},
        {"displayName", "\nInjected log message"}, {"displayName", "  Padded"},
        {"version", "1.2"}, {"version", "01.2.3"}, {"version", "1.0.0-01"},
        {"apiVersion", "2.0.0"}, {"apiVersion", "1.1.0"}, {"apiVersion", "1.0.0-preview"},
        {"category", "unknown"}, {"runtime", "shell"},
        {"architectures", QJsonArray{"arm64"}}, {"architectures", QJsonArray{"x86_64", "mystery"}},
        {"architectures", QJsonArray{"x86_64", "x86_64"}},
        {"dependencies", QJsonArray{"org.example.diagnostic"}},
        {"dependencies", QJsonArray{"bad-id"}},
        {"dependencies", QJsonArray{"org.example.other", "org.example.other"}},
        {"capabilities", QJsonArray{"network", "network"}},
        {"capabilities", QJsonArray{"private.system.access"}},
        {"requiredDevices", QJsonArray{true}},
        {"entrypoint", "../worker.py"}, {"entrypoint", "/worker.py"},
        {"entrypoint", "C:/worker.py"}, {"entrypoint", "worker.py:stream"},
        {"entrypoint", ".//worker.py"}, {"entrypoint", "folder/../worker.py"},
        {"entrypoint", "folder\\worker.py"}, {"entrypoint", "absent.py"},
        {"entrypoint", "folder./worker.py"}, {"entrypoint", "folder /worker.py"}
    };
    for (const auto& bad : invalid) {
        auto manifest = example();
        manifest[bad.field] = bad.value;
        const auto entry = validate(directory, manifest);
        check(!entry.valid && !entry.error.isEmpty(), "unsafe or incompatible value rejected with diagnostic");
    }
    auto manifest = example();
    manifest["unrecognized"] = true;
    check(!validate(directory, manifest).valid, "unknown schema field rejected");
    manifest = example();
    manifest["version"] = "2.0.0-alpha.1+build.012";
    manifest["apiVersion"] = "1.0.0+vendor";
    manifest["capabilities"] = QJsonArray{"network", "filesystem.read"};
    const auto network = validate(directory, manifest);
    check(network.valid && network.manifest.capabilities.contains("network"),
        "semver metadata and network declarations remain descriptive only");
    check(writeFile(QDir(directory).filePath("nested/worker.py"), "# nested entrypoint\n"),
        "nested fixture is written");
    manifest = example();
    manifest["entrypoint"] = "nested/worker.py";
    check(validate(directory, manifest).valid, "entrypoint confined beneath plugin directory accepted");
    manifest["entrypoint"] = "nested";
    check(!validate(directory, manifest).valid, "directory is not an executable entrypoint file");
    check(writeFile(QDir(directory).filePath("module.dll"), "not a real executable"),
        "native fixture is written");
    manifest = example();
    manifest["runtime"] = "native";
    manifest["entrypoint"] = "module.dll";
    check(validate(directory, manifest).valid, "native descriptor accepted without inspecting or loading binary");
    manifest["runtime"] = "python";
    check(!validate(directory, manifest).valid, "runtime entrypoint extension mismatch rejected");

    const auto path = QDir(directory).filePath("plugin.json");
    const QByteArray invalidJson[]{"", "[1,2,3]", "{", "{\"id\": NaN}", "null"};
    for (const auto& bytes : invalidJson) {
        check(writeFile(path, bytes), "malformed JSON fixture is written");
        check(!apollo::plugins::validateFile(path).valid, "malformed JSON/root rejected");
    }
    check(writeFile(path, QByteArray(64 * 1024 + 1, ' ')), "oversized fixture is written");
    check(!apollo::plugins::validateFile(path).valid, "manifest byte limit enforced");
    QJsonObject deep;
    for (int i = 0; i < 20; ++i)
        deep = QJsonObject{{"child", deep}};
    manifest = example();
    manifest["configurationSchema"] = deep;
    check(!validate(directory, manifest).valid, "manifest JSON depth limit enforced");
    QJsonArray wide;
    for (int i = 0; i < 4100; ++i)
        wide.append(QJsonValue::Null);
    manifest = example();
    manifest["configurationSchema"] = QJsonObject{{"values", wide}};
    check(!validate(directory, manifest).valid, "manifest JSON node limit enforced");
    check(!apollo::plugins::validateFile(QDir(directory).filePath("does-not-exist.json")).valid,
        "missing manifest rejected");
}

void builtinManifests(const QString& directory)
{
    auto manifest = example();
    manifest["id"] = "apollo.input.simulated";
    manifest["runtime"] = "builtin";
    manifest["category"] = "input";
    manifest["entrypoint"] = "apollo.input.simulated";
    manifest["capabilities"] = QJsonArray{"controller.input"};
    check(validate(directory, manifest).valid, "compiled-in simulation descriptor accepted");
    manifest["capabilities"] = QJsonArray{"controller.input", "network"};
    check(!validate(directory, manifest).valid, "builtin cannot request additional permissions");
    manifest["capabilities"] = QJsonArray{"controller.input"};
    manifest["entrypoint"] = "some-other-function";
    check(!validate(directory, manifest).valid, "builtin cannot substitute an entrypoint");
    manifest["entrypoint"] = "apollo.input.simulated";
    manifest["requiredDevices"] = QJsonArray{"physical controller"};
    check(!validate(directory, manifest).valid, "builtin simulation cannot acquire device requirement");
}

void directoryDiscovery(const QString& directory)
{
    const auto first = QDir(directory).filePath("one");
    const auto second = QDir(directory).filePath("two");
    check(writeFile(QDir(first).filePath("worker.py"), "# first\n"), "first discovery fixture written");
    check(writeFile(QDir(second).filePath("worker.py"), "# second\n"), "second discovery fixture written");
    check(validate(first, example()).valid, "first standalone manifest valid");
    check(validate(second, example()).valid, "second standalone manifest valid");
    auto entries = apollo::plugins::discover(directory);
    check(entries.size() == 2, "recursive discovery finds both manifests");
    check(entries.size() == 2 && !entries[0].valid && !entries[1].valid
        && entries[0].error.contains("Duplicate") && entries[1].error.contains("Duplicate"),
        "duplicate ID rejects every candidate, independent of scan order");
    auto unique = example();
    unique["id"] = "org.example.second";
    check(validate(second, unique).valid, "unique second descriptor valid");
    check(writeFile(QDir(directory).filePath("broken/plugin.json"), "{"), "broken plugin fixture written");
    entries = apollo::plugins::discover(directory);
    int validCount = 0;
    int invalidCount = 0;
    for (const auto& entry : entries) {
        if (entry.valid)
            ++validCount;
        else
            ++invalidCount;
    }
    check(validCount == 2 && invalidCount == 1, "one malformed manifest does not hide valid peers");
    const auto absent = apollo::plugins::discover(QDir(directory).filePath("absent"));
    check(absent.size() == 1 && !absent.front().valid && !absent.front().error.isEmpty(),
        "unavailable discovery directory produces diagnostic entry");
    const auto tooDeep = QDir(directory).filePath("a/b/c/d/e/f/g/h");
    check(writeFile(QDir(tooDeep).filePath("plugin.json"), "{}"), "deep discovery fixture written");
    entries = apollo::plugins::discover(directory);
    bool depthReported = false;
    for (const auto& entry : entries)
        depthReported = depthReported || entry.error.contains("Discovery limit");
    check(depthReported, "bounded directory traversal reports incomplete catalog");
}

void symlinkBoundary(const QString& directory)
{
    const auto plugin = QDir(directory).filePath("plugin");
    const auto outside = QDir(directory).filePath("outside");
    check(writeFile(QDir(outside).filePath("worker.py"), "# outside\n"), "outside boundary fixture written");
    check(QDir().mkpath(plugin), "boundary plugin directory created");
    const auto link = QDir(plugin).filePath("escape");
    std::error_code error;
#ifdef Q_OS_WIN
    // MinGW's std::filesystem symlink creation can be unimplemented even when
    // Windows supports it, so exercise the actual platform API when available.
    const auto nativeLink = QDir::toNativeSeparators(link).toStdWString();
    const auto nativeOutside = QDir::toNativeSeparators(outside).toStdWString();
    auto created = CreateSymbolicLinkW(nativeLink.c_str(), nativeOutside.c_str(),
        SYMBOLIC_LINK_FLAG_DIRECTORY | 0x2 /* allow unprivileged creation in Developer Mode */);
    if (!created && GetLastError() == ERROR_INVALID_PARAMETER)
        created = CreateSymbolicLinkW(nativeLink.c_str(), nativeOutside.c_str(), SYMBOLIC_LINK_FLAG_DIRECTORY);
    if (!created)
        error = std::error_code(static_cast<int>(GetLastError()), std::system_category());
#else
    std::filesystem::create_directory_symlink(std::filesystem::path(outside.toStdWString()),
        std::filesystem::path(link.toStdWString()), error);
#endif
    if (error) {
        std::cout << "SKIP: directory symlink creation unavailable: " << error.message() << '\n';
        return;
    }
    auto manifest = example();
    manifest["entrypoint"] = "escape/worker.py";
    check(!validate(plugin, manifest).valid, "canonical entrypoint rejects directory symlink escape");
    check(writeFile(QDir(outside).filePath("plugin.json"), QJsonDocument(example()).toJson()),
        "outside manifest fixture written");
    const auto entries = apollo::plugins::discover(plugin);
    check(entries.size() == 1, "discovery never follows a directory symlink");
#ifdef Q_OS_WIN
    if (!RemoveDirectoryW(nativeLink.c_str()))
        error = std::error_code(static_cast<int>(GetLastError()), std::system_category());
#else
    std::filesystem::remove(std::filesystem::path(link.toStdWString()), error);
#endif
    check(!error, "fixture symlink is removed without touching target");
}

} // namespace

int main(int argc, char** argv)
{
    QCoreApplication application(argc, argv);
    QTemporaryDir fixtures;
    check(fixtures.isValid(), "temporary directory is available");
    if (!fixtures.isValid())
        return 1;
    malformedManifests(fixtures.filePath("validation"));
    builtinManifests(fixtures.filePath("builtins"));
    directoryDiscovery(fixtures.filePath("discovery"));
    symlinkBoundary(fixtures.filePath("boundary"));
    std::cout << checks << " checks; " << failures << " failures\n";
    return failures == 0 ? 0 : 1;
}
