#include "app/model_library.h"
#include <QDesktopServices>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QMessageBox>
#include <QProcess>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QSet>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStandardPaths>
#include <QTextBrowser>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace apollo::app {
namespace {
constexpr qint64 maxMetadataBytes = 2 * 1024 * 1024;
enum class SavedProcessState { Unknown, Running, Ended };
SavedProcessState savedProcessState(const QJsonObject& status) {
#ifdef Q_OS_WIN
    const double savedPid = status.value("pid").toDouble();
    const double started = status.value("started_unix").toDouble();
    if (savedPid < 1 || savedPid > 0xffffffff || started <= 0) return SavedProcessState::Unknown;
    const HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, DWORD(savedPid));
    if (!process) return GetLastError() == ERROR_INVALID_PARAMETER ? SavedProcessState::Ended : SavedProcessState::Unknown;
    DWORD code{};
    FILETIME created{}, exited{}, kernel{}, user{};
    SavedProcessState result = SavedProcessState::Unknown;
    if (GetExitCodeProcess(process, &code)) {
        if (code != STILL_ACTIVE) result = SavedProcessState::Ended;
        else if (GetProcessTimes(process, &created, &exited, &kernel, &user)) {
            ULARGE_INTEGER ticks{};
            ticks.LowPart = created.dwLowDateTime;
            ticks.HighPart = created.dwHighDateTime;
            const double createdUnix = double(ticks.QuadPart) / 10000000.0 - 11644473600.0;
            // Match the process generation, not merely a possibly reused PID.
            // The trainer records started_unix shortly after Python starts.
            if (createdUnix > started + 2.0) result = SavedProcessState::Ended;
            else if (started - createdUnix <= 300.0) result = SavedProcessState::Running;
        }
    }
    CloseHandle(process);
    return result;
#else
    Q_UNUSED(status);
    return SavedProcessState::Unknown;
#endif
}
QByteArray readSmallFile(const QString& path) {
#ifdef Q_OS_WIN
    // Training writes status using atomic replacement. Readers must allow it.
    const auto native = QDir::toNativeSeparators(path).toStdWString();
    const HANDLE handle = CreateFileW(native.c_str(), GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return {};
    LARGE_INTEGER size{};
    QByteArray data;
    if (GetFileSizeEx(handle, &size) && size.QuadPart > 0 && size.QuadPart <= maxMetadataBytes) {
        data.resize(size.QuadPart);
        DWORD count{};
        if (!ReadFile(handle, data.data(), DWORD(data.size()), &count, nullptr)) data.clear();
        else data.resize(count);
    }
    CloseHandle(handle);
    return data;
#else
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > maxMetadataBytes) return {};
    return file.readAll();
#endif
}
QJsonObject readJson(const QString& path) {
    return QJsonDocument::fromJson(readSmallFile(path)).object();
}
QString key(const QString& path) {
    auto value = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
#ifdef Q_OS_WIN
    value = value.toCaseFolded();
#endif
    return value;
}
bool within(const QString& path, const QString& directory) {
    return !path.isEmpty() && !directory.isEmpty() &&
        (key(path) == key(directory) || key(path).startsWith(key(directory) + '/'));
}
QStringList modelRoots(const QStringList& explicitRoots) {
    if (!explicitRoots.isEmpty()) return explicitRoots;
    QStringList roots{QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + "/Apollo/Models",
        QDir::homePath() + "/Documents/Apollo/Models",
        QStandardPaths::writableLocation(QStandardPaths::DesktopLocation) + "/models"};
    roots.removeDuplicates();
    return roots;
}
bool redirectedDirectory(const QFileInfo& info) {
    if (info.isSymbolicLink() || info.isJunction()) return true;
#ifdef Q_OS_WIN
    const auto path = QDir::toNativeSeparators(info.absoluteFilePath()).toStdWString();
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_REPARSE_POINT);
#else
    return false;
#endif
}
QString basename(const QString& path) {
    return QFileInfo(QDir::fromNativeSeparators(path)).fileName();
}
QString resolved(const QString& directory, const QString& path) {
    return QFileInfo(path).isAbsolute() ? QDir::cleanPath(path) : QDir(directory).absoluteFilePath(path);
}
QString humanName(QString value) {
    value.replace('_', ' ').replace('-', ' ');
    if (!value.isEmpty()) value[0] = value[0].toUpper();
    return value;
}
QString text(const QString& value) { return value.toHtmlEscaped(); }
bool hasBallClass(const LocalModelRecord* model) {
    if(!model)return false;
    for(const auto& value:model->manifest["classes"].toArray()) {
        const auto name=value.toString().trimmed().toLower();
        if(name=="ball"||name=="baseball")return true;
    }
    return false;
}
QString unknown(const QJsonValue& value) {
    if (value.isString() && !value.toString().isEmpty()) return value.toString();
    if (value.isDouble()) return QString::number(value.toDouble());
    return "Not recorded";
}
QString number(const QJsonObject& object, const QString& field) {
    return object.contains(field) && object[field].isDouble() ?
        QLocale().toString(qint64(object[field].toDouble())) : "Not recorded";
}
QString classNames(const QJsonValue& value) {
    QStringList names;
    if (value.isArray()) {
        for (const auto& item : value.toArray()) if (item.isString()) names.append(item.toString());
    } else if (value.isObject()) {
        const auto object = value.toObject();
        for (auto item = object.begin(); item != object.end(); ++item) names.append(item.value().toString());
    }
    return names.isEmpty() ? "Not recorded" : names.join(", ");
}
QStringList modelClasses(const LocalModelRecord& model) {
    QStringList names;
    for (const auto& value : {model.manifest["classes"], model.receipt["classes"]}) {
        if (value.isArray()) {
            for (const auto& item : value.toArray()) if (item.isString()) names.append(item.toString());
        } else if (value.isObject()) {
            const auto object = value.toObject();
            for (auto item = object.begin(); item != object.end(); ++item) names.append(item.value().toString());
        }
    }
    names.removeAll(QString{});
    names.removeDuplicates();
    return names;
}
QString revisionLabel(const LocalModelRecord& model) {
    const auto version = model.receipt["model_data"].toObject()["version"];
    if (version.isDouble() && version.toDouble() >= 1 && std::floor(version.toDouble()) == version.toDouble())
        return "Revision " + QString::number(version.toDouble(), 'f', 0);
    return {};
}
QString row(const QString& title, const QString& value) {
    return "<tr><td width='155' style='color:#9cacc3'>" + text(title) + "</td><td>" + text(value) + "</td></tr>";
}
QString provenance(const QJsonObject& source) {
    QStringList names;
    for (const auto& entry : source["provenance"].toArray()) {
        const auto item = entry.toObject();
        auto name = item["project"].toString(item["name"].toString());
        if (item.contains("version")) name += " v" + unknown(item["version"]);
        if (!name.isEmpty()) names.append(name);
    }
    return names.join("; ");
}
QString sourceName(const QJsonObject& source) {
    auto name = source["name"].toString(source["project"].toString());
    if (name.isEmpty() || name == "dataset") {
        const auto origin = provenance(source);
        if (!origin.isEmpty()) name = origin;
    }
    if (name.isEmpty()) name = basename(QFileInfo(source["data"].toString()).absolutePath());
    return name.isEmpty() ? "Unnamed recorded dataset" : name;
}
bool finiteRange(const QJsonValue& value, double minimum, double maximum, bool integer = false) {
    if (!value.isDouble()) return false;
    const double number = value.toDouble();
    return std::isfinite(number) && number >= minimum && number <= maximum && (!integer || std::floor(number) == number);
}
QString modelFolder(const QString& runPath) {
    QString directory = QDir(runPath).absolutePath();
    static const QRegularExpression generatedRun("(?:^|[-_])\\d{8}[-_]\\d{6}(?:[-_][A-Za-z0-9]+)?$",
        QRegularExpression::CaseInsensitiveOption);
    if (generatedRun.match(QFileInfo(directory).fileName()).hasMatch()) directory = QFileInfo(directory).absolutePath();
    return QFileInfo(directory).fileName();
}
QString comparisonModelName(const QJsonObject& model, const QString& fallback) {
    const auto checkpoint = model["checkpoint"].toString();
    if (checkpoint.isEmpty()) return fallback;
    QString directory = QFileInfo(checkpoint).absolutePath();
    if (QFileInfo(directory).fileName() == "weights") {
        directory = QFileInfo(directory).absolutePath();
        if (QFileInfo(directory).fileName() == "training") directory = QFileInfo(directory).absolutePath();
    }
    return fallback + " · " + modelFolder(directory);
}
QString comparisonHtml(const LocalModelRecord& model) {
    const auto report = model.comparison;
    if (report["schema"].toString() != "apollo.team-model-comparison/2" ||
        !finiteRange(report["images"], 1, 1000000, true) || !finiteRange(report["confidence"], 0, 1) ||
        report["confidence"].toDouble() <= 0 || report["confidence"].toDouble() >= 1 ||
        !finiteRange(report["match_iou"], .5, .5)) return {};
    const auto audit = report["audit"].toObject();
    if (!finiteRange(audit["eligible_images"], 1, 1000000, true) || audit["eligible_images"] != report["images"] ||
        !finiteRange(audit["source_images"], report["images"].toDouble(), 1000000, true)) return {};
    const auto results = report["results"].toObject();
    const auto previous = results["previous"].toObject(), newer = results["new"].toObject();
    for (const auto& result : {previous, newer}) {
        if (!finiteRange(result["enemy_recall_at_iou_50"], 0, 1) || !finiteRange(result["ally_false_target_rate"], 0, 1) ||
            !finiteRange(result["total_enemies"], 1, 100000000, true) || !finiteRange(result["total_allies"], 1, 100000000, true) ||
            !finiteRange(result["unique_enemies_found"], 0, result["total_enemies"].toDouble(), true) ||
            !finiteRange(result["unique_allies_called_enemy"], 0, result["total_allies"].toDouble(), true) ||
            !result["team_classification_supported"].isBool()) return {};
        const double enemyRate = result["unique_enemies_found"].toDouble() / result["total_enemies"].toDouble();
        const double allyRate = result["unique_allies_called_enemy"].toDouble() / result["total_allies"].toDouble();
        if (std::abs(enemyRate - result["enemy_recall_at_iou_50"].toDouble()) > 1e-8 ||
            std::abs(allyRate - result["ally_false_target_rate"].toDouble()) > 1e-8) return {};
        if (!result["team_classification_supported"].toBool()) {
            const auto target = result["baseline_target_class"].toString();
            if (target.isEmpty() || result["target_mapping"].toObject()[target].toString() != "enemy_target_attempt") return {};
        }
    }
    if (previous["total_enemies"] != newer["total_enemies"] || previous["total_allies"] != newer["total_allies"]) return {};
    const auto recordedCheckpointHash = model.receipt["checkpoint_hashes"].toObject()["best.pt"].toString();
    if (!recordedCheckpointHash.isEmpty() && newer["sha256"].toString() != recordedCheckpointHash) return {};
    QString html = "<h3>Same-image comparison</h3><p><b>" + number(report, "images") + " shared test images</b> · Confidence " +
        QString::number(report["confidence"].toDouble() * 100, 'f', 0) + "% · Box overlap threshold 50%</p>";
    html += "<table><tr><td><b>Model</b></td><td><b>Enemies found<br>(higher is better)</b></td>"
        "<td><b>Teammates targeted<br>(lower is better)</b></td></tr>";
    for (const auto& entry : std::vector<std::pair<QString, QJsonObject>>{{"Previous model", previous}, {"New model", newer}}) {
        html += "<tr><td>" + text(comparisonModelName(entry.second, entry.first)) + "</td><td>" +
            QString::number(entry.second["enemy_recall_at_iou_50"].toDouble() * 100, 'f', 1) + "%</td><td>" +
            QString::number(entry.second["ally_false_target_rate"].toDouble() * 100, 'f', 1) + "%</td></tr>";
    }
    html += "</table><p class='muted'>Both models were scored against the same " + number(previous, "total_enemies") +
        " labeled enemies and " + number(previous, "total_allies") + " labeled teammates.</p>";
    for (const auto& entry : std::vector<std::pair<QString, QJsonObject>>{{"Previous model", previous}, {"New model", newer}}) {
        if (!entry.second["team_classification_supported"].toBool()) {
            html += "<p>" + text(entry.first) + ": its <b>" + text(entry.second["baseline_target_class"].toString()) +
                "</b> predictions were counted as target attempts. This is a generic target baseline; it does not classify enemies versus teammates.</p>";
        }
    }
    html += "<p class='muted'>Raw model predictions, before Apollo's blue-teammate filter, target tracking or aim settings. "
        "This limited test covers only the recorded test dataset. It does not establish performance on other sources, maps or matches.</p>";
    return html;
}
void readResults(LocalModelRecord& result) {
    const auto csv = readSmallFile(result.runDirectory + "/training/results.csv");
    const auto lines = csv.split('\n');
    if (lines.size() < 2) return;
    auto header = lines.front().trimmed().split(',');
    int epochIndex = -1, mapIndex = -1;
    for (int i = 0; i < header.size(); ++i) {
        const auto field = header[i].trimmed();
        if (field == "epoch") epochIndex = i;
        if (field == "metrics/mAP50-95(B)") mapIndex = i;
    }
    if (epochIndex < 0) return;
    for (int line = 1; line < lines.size(); ++line) {
        // Ignore a partially written final CSV row while a run is active.
        if (line == lines.size() - 1 && !csv.endsWith('\n')) continue;
        const auto values = lines[line].trimmed().split(',');
        if (values.size() != header.size()) continue;
        bool ok{};
        const int epoch = values[epochIndex].trimmed().toInt(&ok);
        if (!ok || epoch < 1) continue;
        result.completedEpochs = qMax(result.completedEpochs, epoch);
        if (mapIndex >= 0) {
            const auto map = values[mapIndex].trimmed().toDouble(&ok);
            if (ok && map > result.peakValidationMap) {
                result.peakValidationMap = map;
                result.peakValidationEpoch = epoch;
            }
        }
    }
}
LocalModelRecord inspectRun(const QString& directory) {
    LocalModelRecord result;
    result.runDirectory = QDir(directory).absolutePath();
    const QDir run(result.runDirectory);
    result.receipt = readJson(run.filePath("training-receipt.json"));
    result.comparison = readJson(run.filePath("comparison-30k.json"));
    if (result.receipt.isEmpty()) result.receipt = readJson(run.filePath("dataset-inspection.json"));
    result.status = readJson(run.filePath("final-status.json"));
    if (result.status.isEmpty()) {
        result.status = readJson(run.filePath("status.json"));
        result.lastSaved = QFileInfo(run.filePath("status.json")).lastModified();
    } else result.lastSaved = QFileInfo(run.filePath("final-status.json")).lastModified();
    const QString indicated = result.status.value("manifest").toString();
    QStringList candidates;
    if (!indicated.isEmpty()) candidates.append(resolved(directory, indicated));
    int files = 0;
    for (const auto& filename : run.entryList({"*.json"}, QDir::Files, QDir::Name)) {
        if (++files > 100) break;
        candidates.append(run.filePath(filename));
    }
    for (const auto& path : candidates) {
        const auto value = readJson(path);
        if (value["schema"].toString() != "apollo.aim-model/1") continue;
        result.manifestPath = QFileInfo(path).absoluteFilePath();
        result.manifest = value;
        result.modelPath = resolved(QFileInfo(path).absolutePath(), value["model"].toString());
        break;
    }
    result.checkpointPath = run.filePath("training/weights/best.pt");
    if (!QFileInfo(result.checkpointPath).isFile()) {
        result.checkpointPath.clear();
        const auto checkpoints = run.entryList({"*.pt"}, QDir::Files, QDir::Name);
        if (!checkpoints.isEmpty()) result.checkpointPath = run.filePath(checkpoints.front());
    }
    result.name = result.receipt.value("model_name").toString();
    if (result.name.isEmpty() && !result.manifestPath.isEmpty()) result.name = QFileInfo(result.manifestPath).completeBaseName();
    if (result.name.isEmpty()) result.name = run.dirName();
    result.name = humanName(result.name);
    result.context = modelFolder(result.runDirectory);
    const auto status = result.status.value("state").toString();
    const bool exportExists = !result.manifestPath.isEmpty() && QFileInfo(result.modelPath).isFile() &&
        result.modelPath.endsWith(".onnx", Qt::CaseInsensitive) && !result.manifest.value("classes").toArray().isEmpty();
    result.completedExport = exportExists && (status.isEmpty() || status == "complete");
    if (result.completedExport) result.state = status == "complete" ? "Ready" : "Export available";
    else if (status == "error") result.state = "Training failed";
    else if (status == "cancelled") result.state = "Stopped";
    else if (status == "complete") result.state = "Export files missing";
    else if (!status.isEmpty()) {
        const auto process = savedProcessState(result.status);
        if (process == SavedProcessState::Ended) {
            result.state = "Interrupted (last saved: " + status + ")";
            result.processNote = "The recorded training process is no longer running. Completed checkpoints are kept.";
        } else {
            result.state = humanName(status) + " (last saved)";
            result.processNote = process == SavedProcessState::Running ?
                "Progress shows the latest saved report. Refresh to read the newest progress." :
                "This is the last saved progress. Current training activity could not be confirmed.";
        }
    }
    else result.state = "Checkpoint only";
    const double started = result.status.value("started_unix").toDouble();
    if (started > 0) result.updated = QDateTime::fromSecsSinceEpoch(qint64(started)).toLocalTime();
    else {
        const QFileInfo receipt(run.filePath("training-receipt.json"));
        result.updated = receipt.exists() ? receipt.lastModified() : QFileInfo(directory).lastModified();
    }
    readResults(result);
    if (result.completedEpochs < 0) {
        if (result.receipt.value("completed_epochs").isDouble()) result.completedEpochs = result.receipt.value("completed_epochs").toInt();
        else if (result.status.value("completed_epochs").isDouble()) result.completedEpochs = result.status.value("completed_epochs").toInt();
    }
    const auto requested = result.receipt.contains("epochs") ? result.receipt.value("epochs") : result.status.value("epochs");
    const int epoch = result.status.value("epoch").toInt();
    if (!result.completedExport && epoch > 0) {
        result.progress = "Epoch " + QString::number(epoch);
        if (requested.isDouble()) result.progress += " / " + QString::number(requested.toInt());
        if (result.completedEpochs >= 0) result.progress += " · " + QString::number(result.completedEpochs) + " completed";
    } else if (result.completedEpochs >= 0) {
        result.progress = QString::number(result.completedEpochs);
        if (requested.isDouble()) result.progress += " / " + QString::number(requested.toInt());
        result.progress += " epochs completed";
    }
    return result;
}
QString runFromPath(const QString& path) {
    QFileInfo file(path);
    if (file.isDir()) return file.absoluteFilePath();
    if (!file.exists()) return {};
    QDir directory(file.absolutePath());
    if (file.suffix().compare("pt", Qt::CaseInsensitive) == 0 && directory.dirName() == "weights") {
        directory.cdUp();
        if (directory.dirName() == "training") directory.cdUp();
    }
    return directory.absolutePath();
}
} // namespace

bool savedTrainingProcessEnded(const QJsonObject& status){return savedProcessState(status)==SavedProcessState::Ended;}

std::vector<LocalModelRecord> discoverLocalModels(const QString& settingsDirectory, const QStringList& explicitRoots) {
    const auto roots = modelRoots(explicitRoots);
    QStringList exact;
    QSettings training(settingsDirectory + "/training.ini", QSettings::IniFormat);
    QSettings cv(settingsDirectory + "/cv.ini", QSettings::IniFormat);
    for (const auto& name : {"lastCompletedRun", "lastRun"}) {
        const auto path = training.value(name).toString();
        if (!path.isEmpty()) exact.append(path);
    }
    for (const auto& name : {"aim/model", "fishing/model", "meter/model", "swing/model"}) {
        const auto path = cv.value(name).toString();
        if (!path.isEmpty()) exact.append(path);
    }
    std::vector<LocalModelRecord> models;
    QSet<QString> seen;
    int visited{};
    auto add = [&](const QString& path) {
        const auto directory = runFromPath(path);
        if (directory.isEmpty() || seen.contains(key(directory))) return;
        seen.insert(key(directory));
        auto record = inspectRun(directory);
        if (!record.receipt.isEmpty() || !record.status.isEmpty() || !record.manifestPath.isEmpty() || !record.checkpointPath.isEmpty())
            models.push_back(std::move(record));
    };
    for (const auto& path : exact) add(path);
    std::function<void(const QString&, int)> scan = [&](const QString& path, int depth) {
        if (depth > 6 || ++visited > 750) return;
        const QFileInfo info(path);
        if (!info.exists() || info.isSymLink()) return;
        if (!info.isDir()) { add(path); return; }
        add(path);
        const QDir directory(path);
        for (const auto& child : directory.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks, QDir::Name)) {
            static const QSet<QString> excluded{"training", "evaluation", "images", "labels", "datasets", "dataset",
                "train", "valid", "val", "test", "cache", "ultralytics-settings", ".git"};
            if (!excluded.contains(child.fileName().toLower())) scan(child.absoluteFilePath(), depth + 1);
        }
    };
    for (const auto& root : roots) scan(root, 0);
    std::sort(models.begin(), models.end(), [](const auto& a, const auto& b) { return a.updated > b.updated; });
    return models;
}

ModelRemovalPlan planModelRemoval(const LocalModelRecord& model, const QString& settingsDirectory,
                                  const QStringList& roots, bool wholeFolder) {
    ModelRemovalPlan plan;
    const QFileInfo runInfo(model.runDirectory);
    const auto run = runInfo.canonicalFilePath();
    if (!runInfo.isDir() || run.isEmpty() || redirectedDirectory(runInfo)) {
        plan.error = "This model folder is missing or redirected. Refresh the library and check its location.";
        return plan;
    }
    QString root;
    for (const auto& candidate : modelRoots(roots)) {
        const QFileInfo info(candidate);
        const auto canonical = info.canonicalFilePath();
        if (canonical.isEmpty()) continue;
        if (key(run) == key(canonical)) {
            plan.error = "The model is stored directly in a library root. Use Open folder to manage its files individually.";
            return plan;
        }
        if (!redirectedDirectory(info) && within(run, canonical) && canonical.size() > root.size()) root = canonical;
    }
    if (root.isEmpty()) {
        plan.error = "This model is outside the library's model folders. Use Open folder to manage it.";
        return plan;
    }
    // Validate every directory between the original path and the allowed root.
    QDir cursor(runInfo.absoluteFilePath());
    while (true) {
        const QFileInfo info(cursor.absolutePath());
        if (redirectedDirectory(info) || !within(info.canonicalFilePath(), root)) {
            plan.error = "This path includes a redirected folder. Use Open folder to inspect it first.";
            return plan;
        }
        if (key(info.canonicalFilePath()) == key(root)) break;
        if (!cursor.cdUp()) { plan.error = "Could not verify the model folder location."; return plan; }
    }
    const auto relative = QDir(root).relativeFilePath(run);
    plan.targetPath = wholeFolder ? QDir(root).filePath(relative.section('/', 0, 0)) : run;
    if (key(plan.targetPath) == key(root) || !within(plan.targetPath, root)) {
        plan.error = "The library root cannot be deleted.";
        return plan;
    }
    const auto all = discoverLocalModels(settingsDirectory, roots);
    bool selectedExists = false;
    for (const auto& entry : all) {
        const auto entryRun = QFileInfo(entry.runDirectory).canonicalFilePath();
        if (key(entryRun) == key(run)) selectedExists = true;
        if (!within(entryRun, plan.targetPath)) continue;
        plan.runs.append(entry.runDirectory);
        const auto state = entry.status["state"].toString();
        if (state != "complete" && state != "error" && state != "cancelled" &&
            savedProcessState(entry.status) == SavedProcessState::Running) {
            plan.error = "A training process is still using this folder. Stop that job before deleting it.";
            return plan;
        }
    }
    if (!selectedExists) { plan.error = "This model is no longer in the library. Refresh and try again."; return plan; }
    plan.runs.sort();
    QSettings cv(settingsDirectory + "/cv.ini", QSettings::IniFormat);
    for (const auto& entry : std::vector<std::pair<QString, QString>>{{"aim/model", "Aim Engine"},
        {"swing/model", "MLB Vision"}, {"fishing/model", "Auto Fishing"}, {"meter/model", "Auto Green"}}) {
        if (within(cv.value(entry.first).toString(), plan.targetPath)) plan.selectedBy.append(entry.second);
    }
    return plan;
}

QString modelHistoryHtml(const LocalModelRecord& model) {
    const auto receipt = model.receipt;
    const auto history = receipt["model_data"].toObject();
    const auto parent = history["parent"].toObject();
    auto classes = receipt["classes"];
    if (classes.isUndefined()) classes = model.manifest["classes"];
    QString html = "<html><head><style>body{color:#e4ecf8;font-family:Segoe UI;font-size:10pt;}"
        "h2{font-size:17pt;margin-bottom:6px;}h3{font-size:12pt;color:#bad5fb;margin-top:20px;}"
        "td{padding:4px 9px 4px 0;}p{line-height:130%;}.muted{color:#9cacc3;}</style></head><body>";
    html += "<h2>" + text(model.name) + "</h2><p class='muted'>" + text(model.state) + " · " +
        text(model.updated.toString("MMM d, yyyy  h:mm AP")) + "</p>";
    html += "<p class='muted'>Folder: " + text(model.context) + "</p>";
    if (!revisionLabel(model).isEmpty()) html += "<p><b>" + text(revisionLabel(model)) + "</b></p>";
    html += "<p class='muted'>Run: " + text(QFileInfo(model.runDirectory).fileName()) + "</p>";
    if (!model.progress.isEmpty()) html += "<p><b>" + text(model.progress) + "</b></p>";
    if (!model.processNote.isEmpty()) {
        html += "<p class='muted'>" + text(model.processNote);
        if (model.lastSaved.isValid()) html += "<br>Report saved " + text(model.lastSaved.toString("MMM d, yyyy  h:mm:ss AP")) + ".";
        html += "</p>";
    }
    const auto images = receipt["images"].toObject();
    html += "<h3>Data used in this training run</h3><table>" + row("Training images", number(images, "train")) +
        row("Validation images", number(images, "val")) + row("Test images", number(images, "test")) +
        row("Classes", classNames(classes)) + "</table>";
    if (receipt.isEmpty()) html += "<p>No training receipt was found. A .pt or .onnx file does not reveal the images it was trained on.</p>";
    auto sources = history["sources"].toArray();
    if (sources.isEmpty()) sources = receipt["dataset_sources"].toArray();
    if (!sources.isEmpty()) {
        html += "<p><b>Recorded dataset sources</b></p>";
        int count{};
        for (const auto& value : sources) {
            if (++count > 60) { html += "<p>Additional sources are recorded in the run receipt.</p>"; break; }
            const auto source = value.toObject();
            auto role = source["role"].toString();
            if (role == "original") role = "Previous dataset reused in this run";
            else if (role == "added") role = "New data added in this run";
            else role = "Dataset in this run";
            html += "<p><b>" + text(sourceName(source)) + "</b><br><span class='muted'>" + text(role) + "</span>";
            const auto counts = source["images"].toObject();
            if (!counts.isEmpty()) html += "<br>Train " + text(number(counts, "train")) + " · Validation " +
                text(number(counts, "val")) + " · Test " + text(number(counts, "test"));
            if (source.contains("classes")) html += "<br>Classes: " + text(classNames(source["classes"]));
            const auto origin = provenance(source);
            if (!origin.isEmpty() && origin != sourceName(source)) html += "<br>Sources: " + text(origin);
            QStringList components;
            for (const auto& component : source["components"].toArray()) {
                if (components.size() >= 20) break;
                components.append(sourceName(component.toObject()));
            }
            if (!components.isEmpty()) html += "<br>Contains: " + text(components.join("; "));
            html += "</p>";
        }
        html += "<p class='muted'>Source counts describe the inputs before any overlap filtering. The run totals above are the recorded images actually retained for this version.</p>";
    } else if (!receipt.isEmpty()) html += "<p>Individual dataset names were not recorded.</p>";
    if (history.contains("duplicates_removed") || history.contains("overlap_removed"))
        html += "<p class='muted'>Duplicates removed: " + text(number(history, "duplicates_removed")) +
            " · Cross-split overlaps removed: " + text(number(history, "overlap_removed")) + "</p>";

    html += "<h3>Starting point and inherited history</h3>";
    if (!parent.isEmpty()) {
        html += "<p>Started from <b>" + text(parent["name"].toString(basename(parent["checkpoint"].toString()))) +
            "</b>" + (parent.contains("version") ? " (version " + text(unknown(parent["version"])) + ")" : QString{}) + ".</p>";
        html += "<p>That checkpoint carries learned weights from earlier training. Earlier images are part of this run only when listed in the data section above.</p>";
    } else if (!receipt["initial_weights"].toString().isEmpty()) {
        html += "<p>Starting weights: <b>" + text(basename(receipt["initial_weights"].toString())) + "</b>.</p>";
        html += "<p class='muted'>No Apollo parent relationship is recorded. This alone does not establish what data the starting weights saw.</p>";
    } else html += "<p>The starting weights were not recorded.</p>";
    const auto ancestors = history["ancestors"].toArray();
    if (!ancestors.isEmpty()) {
        html += "<p><b>Earlier model versions (inherited weights)</b></p><ul>";
        int count{};
        for (const auto& entry : ancestors) {
            if (++count > 30) break;
            const auto ancestor = entry.toObject();
            html += "<li>" + text(ancestor["name"].toString("Unnamed model")) + " · version " +
                text(unknown(ancestor["version"])) + "</li>";
        }
        html += "</ul>";
    }
    html += "<h3>How this model was trained</h3><table>";
    const auto requested = receipt.contains("epochs") ? receipt["epochs"] : model.status["epochs"];
    html += row("Architecture", unknown(receipt.contains("architecture") ? receipt["architecture"] : model.manifest["architecture"]));
    html += row("Requested epochs", unknown(requested));
    html += row("Completed epochs", model.completedEpochs >= 0 ? QString::number(model.completedEpochs) : "Not recorded");
    html += row("Early-stop patience", unknown(receipt["patience"]));
    html += row("Input image size", receipt["input_size"].isDouble() ? QString::number(receipt["input_size"].toInt()) + " px" : unknown(model.manifest["input_size"]));
    html += row("Batch size", unknown(receipt["batch"]));
    html += row("Data workers", unknown(receipt["workers"]));
    html += row("Training GPU", unknown(receipt["gpu"].isString() ? receipt["gpu"] : model.status["gpu"]));
    html += row("Preprocessing", unknown(receipt.contains("preprocessing") ? receipt["preprocessing"] : model.manifest["preprocessing"]));
    html += "</table>";
    if (model.completedEpochs >= 0 && requested.isDouble() && model.completedEpochs < requested.toInt())
        html += model.completedExport ? "<p>Completed before the requested limit. Early stopping is consistent with this result; the exact stop reason is not recorded.</p>" :
            "<p>The saved progress is below the requested limit. This run has no completed export.</p>";
    if (model.peakValidationEpoch > 0)
        html += "<p class='muted'>Peak validation mAP50–95 in the epoch log: " + QString::number(model.peakValidationMap * 100, 'f', 1) +
            "% at epoch " + QString::number(model.peakValidationEpoch) + ". This is validation history, not the final evaluation.</p>";

    html += comparisonHtml(model);
    html += "<h3>Recorded evaluation</h3>";
    const auto metrics = receipt["metrics"].toObject();
    if (metrics.isEmpty()) html += "<p>Final evaluation metrics were not recorded.</p>";
    else {
        auto split = receipt["evaluation_split"].toString(receipt["eval_split"].toString());
        html += "<p>" + (split.isEmpty() ? QString("The receipt does not identify the evaluation split. These results should not be labeled as an independent test.") :
            "Recorded split: <b>" + text(split) + "</b>.") + "</p><table>";
        for (const auto& metric : std::vector<std::pair<QString, QString>>{{"Precision", "metrics/precision(B)"}, {"Recall", "metrics/recall(B)"},
             {"mAP50", "metrics/mAP50(B)"}, {"mAP50–95", "metrics/mAP50-95(B)"}}) {
            if (metrics[metric.second].isDouble()) html += row(metric.first, QString::number(metrics[metric.second].toDouble() * 100, 'f', 1) + "%");
        }
        html += "</table><p class='muted'>These scores describe the recorded evaluation data. They do not measure accuracy in every live game scene.</p>";
    }
    html += "<h3>About this history</h3>";
    if (receipt.isEmpty()) html += "<p>Unknown training history. No data was inferred from the weights.</p>";
    else if (receipt["checkpoint_hashes"].toObject().isEmpty()) html += "<p>Legacy record: associated by its run folder. No checkpoint hash is recorded.</p>";
    else html += "<p>Recorded history with checkpoint hashes. This screen has not reverified file contents or dataset inventories.</p>";
    html += "<p class='muted'>Run folder: " + text(QDir::toNativeSeparators(model.runDirectory)) + "</p></body></html>";
    return html;
}

ModelLibrary::ModelLibrary(const QString& directory, QWidget* parent, const QStringList& roots)
    : QWidget(parent), directory_(directory), roots_(roots) {
    setObjectName("modelLibrary");
    setStyleSheet(R"(
        QWidget#modelLibrary { background: #222a36; color: #e4ecf8; }
        QTextBrowser#modelLibraryDetails { background: #161b24; color: #e4ecf8; border: 1px solid #364459; border-radius: 7px; padding: 10px; }
        QListWidget#modelLibraryList { background: #161b24; color: #e4ecf8; border: 1px solid #364459; border-radius: 7px; }
        QListWidget#modelLibraryList::item { padding: 8px; border-bottom: 1px solid #263141; }
        QListWidget#modelLibraryList::item:selected { background: #304767; color: #ffffff; }
        QWidget#modelLibrary QPushButton:disabled, QWidget#modelLibrary QPushButton[role='primary']:disabled,
        QWidget#modelLibrary QPushButton[role='primary']:disabled:hover { background: #29313d; color: #77869b; border-color: #354050; }
    )");
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(16, 16, 16, 16);
    auto* top = new QHBoxLayout;
    auto* title = new QLabel("Models & history");
    title->setProperty("role", "heading");
    top->addWidget(title, 1);
    auto* refresh = new QPushButton("Refresh");
    refresh->setObjectName("modelLibraryRefresh");
    top->addWidget(refresh);
    auto* recycleBin = new QPushButton("Recycle Bin");
    recycleBin->setObjectName("modelLibraryRecycleBin");
    recycleBin->setToolTip("Restore deleted folders in the Recycle Bin, then refresh this list.");
    top->addWidget(recycleBin);
    connect(recycleBin, &QPushButton::clicked, this, [this] {
#ifdef Q_OS_WIN
        const bool opened = QProcess::startDetached("explorer.exe", {"shell:RecycleBinFolder"});
#else
        const bool opened = QDesktopServices::openUrl(QUrl("trash:/"));
#endif
        if (!opened) status_->setText("Open the Recycle Bin from your desktop to restore a deleted folder.");
    });
    layout->addLayout(top);
    auto* searchRow = new QHBoxLayout;
    search_ = new QLineEdit;
    search_->setObjectName("modelLibrarySearch");
    search_->setAccessibleName("Search models");
    search_->setPlaceholderText("Search name, run, class, or dataset (e.g. retro)");
    search_->setClearButtonEnabled(true);
    searchRow->addWidget(search_, 1);
    auto* clear = new QPushButton("Clear filters");
    clear->setObjectName("modelLibraryClearFilters");
    searchRow->addWidget(clear);
    layout->addLayout(searchRow);
    auto* filters = new QHBoxLayout;
    const auto addFilter = [&](const QString& title, const QString& id) {
        auto* column = new QVBoxLayout;
        column->setSpacing(3);
        auto* caption = new QLabel(title);
        auto* combo = new QComboBox;
        combo->setObjectName(id);
        combo->setAccessibleName(title);
        combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        combo->setMinimumContentsLength(8);
        combo->setMinimumWidth(0);
        combo->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        caption->setBuddy(combo);
        column->addWidget(caption);
        column->addWidget(combo);
        filters->addLayout(column, 1);
        return combo;
    };
    folderFilter_ = addFilter("Folder", "modelLibraryFolderFilter");
    folderFilter_->addItem("All folders", "");
    classFilter_ = addFilter("Class", "modelLibraryClassFilter");
    classFilter_->addItem("All classes", "");
    availability_ = addFilter("Show", "modelLibraryAvailability");
    availability_->addItem("All models", "all");
    availability_->addItem("Can retrain", "retrain");
    availability_->addItem("Ready exports", "ready");
    availability_->addItem("No ready export", "unfinished");
    availability_->setToolTip("Can retrain means a local training checkpoint is present. The training runtime must also be installed.");
    sort_ = addFilter("Sort", "modelLibrarySort");
    sort_->addItem("Newest first", "newest");
    sort_->addItem("Oldest first", "oldest");
    sort_->addItem("Name A-Z", "name");
    layout->addLayout(filters);
    summary_ = new QLabel;
    summary_->setObjectName("modelLibrarySummary");
    summary_->setProperty("role", "muted");
    summary_->setWordWrap(true);
    layout->addWidget(summary_);
    auto* split = new QSplitter(Qt::Horizontal);
    split->setChildrenCollapsible(false);
    list_ = new QListWidget;
    list_->setObjectName("modelLibraryList");
    list_->setMinimumWidth(175);
    list_->setSelectionMode(QAbstractItemView::SingleSelection);
    list_->setWordWrap(true);
    list_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    detail_ = new QTextBrowser;
    detail_->setObjectName("modelLibraryDetails");
    detail_->setOpenExternalLinks(false);
    detail_->setOpenLinks(false);
    detail_->setMinimumWidth(240);
    split->addWidget(list_);
    split->addWidget(detail_);
    split->setStretchFactor(0, 0);
    split->setStretchFactor(1, 1);
    split->setSizes({260, 700});
    layout->addWidget(split, 1);
    auto* actions = new QHBoxLayout;
    use_ = new QPushButton("Use in Aim Engine");
    use_->setObjectName("modelLibraryUse");
    use_->setProperty("role", "primary");
    useSwing_ = new QPushButton("Use in MLB Vision");
    useSwing_->setObjectName("modelLibraryUseSwing");
    improve_ = new QPushButton("Improve model");
    improve_->setObjectName("modelLibraryImprove");
    folder_ = new QPushButton("Open folder");
    folder_->setObjectName("modelLibraryOpen");
    actions->addWidget(use_);
    actions->addWidget(useSwing_);
    actions->addStretch(1);
    layout->addLayout(actions);
    deleteModel_ = new QPushButton("Delete model...");
    deleteModel_->setObjectName("modelLibraryDeleteModel");
    deleteModel_->setToolTip("Move this run's folder, checkpoints, exports and history to the Recycle Bin.");
    deleteFolder_ = new QPushButton("Delete folder...");
    deleteFolder_->setObjectName("modelLibraryDeleteFolder");
    deleteFolder_->setToolTip("Move the entire model family folder, including all runs and data inside it, to the Recycle Bin.");
    auto* manage=new QHBoxLayout;manage->addWidget(improve_);manage->addWidget(folder_);manage->addStretch(1);
    manage->addWidget(deleteModel_);manage->addWidget(deleteFolder_);layout->insertLayout(4,manage);
    connect(deleteModel_, &QPushButton::clicked, this, [this] { removeSelected(false); });
    connect(deleteFolder_, &QPushButton::clicked, this, [this] { removeSelected(true); });
    status_ = new QLabel;
    status_->setObjectName("modelLibraryStatus");
    status_->setProperty("role", "muted");
    status_->setWordWrap(true);
    layout->insertWidget(5,status_);
    connect(refresh, &QPushButton::clicked, this, [this] { refreshModels(); });
    connect(list_, &QListWidget::currentRowChanged, this, [this] { updateSelection(); });
    connect(list_, &QListWidget::itemSelectionChanged, this, [this] {
        // Windows accessibility can select an item without moving Qt's current
        // index. Keep the highlighted model, details and actions in agreement.
        const auto items = list_->selectedItems();
        const int row = items.isEmpty() ? -1 : list_->row(items.front());
        if (list_->currentRow() != row) list_->setCurrentRow(row, QItemSelectionModel::NoUpdate);
        else updateSelection();
    });
    connect(use_, &QPushButton::clicked, this, [this] {
        const auto* model = selected();
        if (busy_ || !model || !model->completedExport) return;
        const QString name = model->name, manifest = model->manifestPath;
        if (onUseModel && onUseModel(manifest)) status_->setText("Selected " + name + " for Aim Engine. Running vision reloads automatically; stopped vision stays stopped. Enable Titan aiming again after loading.");
        else status_->setText("Could not select the model. Wait for any capture or script change to finish, then check the export and try again.");
    });
    connect(useSwing_, &QPushButton::clicked, this, [this] {
        const auto* model=selected();
        if(busy_||!model||!model->completedExport||!hasBallClass(model))return;
        const QString name=model->name,manifest=model->manifestPath;
        if(onUseSwingModel&&onUseSwingModel(manifest))status_->setText("Selected "+name+" for MLB Vision (Auto Swing). Running vision reloads automatically; stopped vision stays stopped. Enable Auto Swing again after loading.");
        else status_->setText("Could not select the ball model. Finish box adjustments or any capture/script change, then check the export and try again.");
    });
    connect(improve_, &QPushButton::clicked, this, [this] {
        const auto* model = selected();
        if (busy_ || !model || model->checkpointPath.isEmpty()) return;
        const QString checkpoint = model->checkpointPath;
        if (onImproveModel) onImproveModel(checkpoint);
        else status_->setText("Training setup is not available.");
    });
    connect(folder_, &QPushButton::clicked, this, [this] {
        const auto* model = selected();
        if (model && !QDesktopServices::openUrl(QUrl::fromLocalFile(model->runDirectory)))
            status_->setText("Could not open " + model->runDirectory);
    });
    QSettings saved(directory_ + "/model-library.ini", QSettings::IniFormat);
    search_->setText(saved.value("search").toString());
    availability_->setCurrentIndex(std::max(0, availability_->findData(saved.value("availability", "all"))));
    sort_->setCurrentIndex(std::max(0, sort_->findData(saved.value("sort", "newest"))));
    refreshModels();
    connect(search_, &QLineEdit::textChanged, this, [this] { applyFilters(); saveFilters(); });
    for (auto* combo : {folderFilter_, classFilter_, availability_, sort_})
        connect(combo, &QComboBox::currentIndexChanged, this, [this] { applyFilters(); saveFilters(); });
    connect(clear, &QPushButton::clicked, this, [this] { clearFilters(); });
}

const LocalModelRecord* ModelLibrary::selected() const {
    const int row = list_->currentRow();
    return row >= 0 && row < int(visibleModels_.size()) ? &models_[visibleModels_[row]] : nullptr;
}

QString ModelLibrary::selectedModelPath() const {
    const auto* model = selected();
    return model ? (model->manifestPath.isEmpty() ? model->checkpointPath : model->manifestPath) : QString{};
}

void ModelLibrary::refreshModels() {
    const auto* current = selected();
    const auto selectedRun = current ? current->runDirectory : QString{};
    QSettings saved(directory_ + "/model-library.ini", QSettings::IniFormat);
    const auto folder = folderFilter_->count() > 1 ? folderFilter_->currentData().toString() : saved.value("folder").toString();
    const auto targetClass = classFilter_->count() > 1 ? classFilter_->currentData().toString() : saved.value("class").toString();
    models_ = discoverLocalModels(directory_, roots_);
    visibleModels_.clear();
    searchTexts_.clear();
    QStringList folders, classes;
    for (const auto& model : models_) {
        folders.append(model.context);
        classes.append(modelClasses(model));
        searchTexts_.append((QStringList{model.name, model.context, QFileInfo(model.runDirectory).fileName(),
            revisionLabel(model), modelClasses(model).join(' '), model.receipt["architecture"].toString(),
            QString::fromUtf8(QJsonDocument(model.receipt["model_data"].toObject()).toJson(QJsonDocument::Compact)),
            QString::fromUtf8(QJsonDocument(model.receipt["dataset_sources"].toArray()).toJson(QJsonDocument::Compact))}).join(' '));
    }
    const auto populate = [](QComboBox* combo, QStringList values, const QString& all, const QString& previous) {
        const QSignalBlocker blocked(combo);
        values.removeDuplicates();
        values.removeAll(QString{});
        values.sort(Qt::CaseInsensitive);
        combo->clear();
        combo->addItem(all, "");
        for (const auto& value : values) combo->addItem(value, value);
        combo->setCurrentIndex(std::max(0, combo->findData(previous)));
    };
    populate(folderFilter_, folders, "All folders", folder);
    populate(classFilter_, classes, "All classes", targetClass);
    applyFilters(selectedRun.isEmpty() ? saved.value("selectedRun").toString() : selectedRun);
}

void ModelLibrary::applyFilters(const QString& preferredRun) {
    const auto* current = selected();
    const QString selectedRun = preferredRun.isEmpty() && current ? current->runDirectory : preferredRun;
    visibleModels_.clear();
    const auto words = search_->text().split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
    const auto folder = folderFilter_->currentData().toString();
    const auto targetClass = classFilter_->currentData().toString();
    const auto availability = availability_->currentData().toString();
    for (int index = 0; index < int(models_.size()); ++index) {
        const auto& model = models_[index];
        if (!folder.isEmpty() && model.context != folder) continue;
        if (!targetClass.isEmpty() && !modelClasses(model).contains(targetClass)) continue;
        if (availability == "retrain" && model.checkpointPath.isEmpty()) continue;
        if (availability == "ready" && !model.completedExport) continue;
        if (availability == "unfinished" && model.completedExport) continue;
        if (!std::all_of(words.begin(), words.end(), [&](const QString& word) {
            return searchTexts_[index].contains(word, Qt::CaseInsensitive);
        })) continue;
        visibleModels_.push_back(index);
    }
    const auto order = sort_->currentData().toString();
    std::sort(visibleModels_.begin(), visibleModels_.end(), [&](int left, int right) {
        const auto& a = models_[left];
        const auto& b = models_[right];
        if (order == "name") {
            const auto compared = QString::compare(a.name, b.name, Qt::CaseInsensitive);
            if (compared != 0) return compared < 0;
        }
        if (a.updated != b.updated) return order == "oldest" ? a.updated < b.updated : a.updated > b.updated;
        return a.runDirectory < b.runDirectory;
    });
    {
        const QSignalBlocker blocked(list_);
        list_->clear();
        for (const int index : visibleModels_) {
            const auto& model = models_[index];
            QString itemText = model.name + "\n";
            if (!revisionLabel(model).isEmpty()) itemText += revisionLabel(model) + " · ";
            itemText += model.updated.toString("MMM d, yyyy h:mm AP") + "\n" + model.context + "\n" + model.state;
            if (!model.progress.isEmpty()) itemText += "\n" + model.progress;
            auto* item = new QListWidgetItem(itemText);
            item->setToolTip(model.runDirectory);
            item->setData(Qt::UserRole, model.manifestPath);
            item->setData(Qt::UserRole + 1, model.runDirectory);
            item->setSizeHint(QSize(190, model.progress.isEmpty() ? 112 : 130));
            list_->addItem(item);
        }
    }
    summary_->setText(models_.empty() ? "No saved models found. Completed training exports will appear here." :
        visibleModels_.empty() ? QString("No matches among %1 models. Change or clear the filters.").arg(models_.size()) :
        QString("Showing %1 of %2 models and training runs.").arg(visibleModels_.size()).arg(models_.size()));
    if (!selectedRun.isEmpty() && selectVisibleModel(selectedRun)) return;
    if (selectedRun.isEmpty()) {
        QSettings settings(directory_ + "/cv.ini", QSettings::IniFormat);
        if (selectVisibleModel(settings.value("swing/model").toString())) return;
        if (selectVisibleModel(settings.value("aim/model").toString())) return;
        if (selectVisibleModel(settings.value("fishing/model").toString())) return;
    }
    if (!visibleModels_.empty()) list_->setCurrentRow(0);
    else updateSelection();
}

void ModelLibrary::saveFilters() {
    QSettings saved(directory_ + "/model-library.ini", QSettings::IniFormat);
    saved.setValue("search", search_->text());
    saved.setValue("folder", folderFilter_->currentData());
    saved.setValue("class", classFilter_->currentData());
    saved.setValue("availability", availability_->currentData());
    saved.setValue("sort", sort_->currentData());
}

void ModelLibrary::clearFilters() {
    {
        const QSignalBlocker searchBlock(search_), folderBlock(folderFilter_), classBlock(classFilter_), availabilityBlock(availability_);
        search_->clear();
        folderFilter_->setCurrentIndex(0);
        classFilter_->setCurrentIndex(0);
        availability_->setCurrentIndex(0);
    }
    applyFilters();
    saveFilters();
}

bool ModelLibrary::selectVisibleModel(const QString& path) {
    if (path.isEmpty()) return false;
    const auto wanted = key(path);
    for (int index = 0; index < int(visibleModels_.size()); ++index) {
        const auto& model = models_[visibleModels_[index]];
        for (const auto& candidate : {model.manifestPath, model.checkpointPath, model.modelPath, model.runDirectory}) {
            if (!candidate.isEmpty() && key(candidate) == wanted) {
                list_->setCurrentRow(index);
                updateSelection();
                return true;
            }
        }
    }
    return false;
}

bool ModelLibrary::selectModel(const QString& path) {
    if (selectVisibleModel(path)) return true;
    if (path.isEmpty()) return false;
    const auto wanted = key(path);
    for (const auto& model : models_) {
        for (const auto& candidate : {model.manifestPath, model.checkpointPath, model.modelPath, model.runDirectory}) {
            if (!candidate.isEmpty() && key(candidate) == wanted) {
                clearFilters();
                return selectVisibleModel(path);
            }
        }
    }
    return false;
}
void ModelLibrary::setBusy(bool busy) {
    if (busy_ == busy) return;
    busy_ = busy;
    const auto* model = selected();
    use_->setEnabled(!busy_ && model && model->completedExport);
    useSwing_->setEnabled(!busy_ && model && model->completedExport && hasBallClass(model));
    improve_->setEnabled(!busy_ && model && !model->checkpointPath.isEmpty());
    deleteModel_->setEnabled(!busy_ && model);
    deleteFolder_->setEnabled(!busy_ && model);
}

void ModelLibrary::removeSelected(bool wholeFolder) {
    const auto* current = selected();
    if (busy_ || !current) return;
    if (removalBlockReason) {
        const auto reason = removalBlockReason();
        if (!reason.isEmpty()) { status_->setText(reason); return; }
    }
    const auto model = *current;
    const auto plan = planModelRemoval(model, directory_, roots_, wholeFolder);
    if (!plan.error.isEmpty()) { status_->setText(plan.error); return; }
    if (!QFile::supportsMoveToTrash()) { status_->setText("The Recycle Bin is unavailable. No files were deleted."); return; }
    const auto name = wholeFolder ? QFileInfo(plan.targetPath).fileName() :
        model.name + (revisionLabel(model).isEmpty() ? QString{} : " - " + revisionLabel(model));
    QMessageBox confirm(QMessageBox::Warning, wholeFolder ? "Delete model folder" : "Delete model run",
        "Move " + name + " to the Recycle Bin?", QMessageBox::NoButton, this);
    confirm.setObjectName("modelLibraryDeleteConfirm");
    confirm.setTextFormat(Qt::PlainText);
    QString information = QDir::toNativeSeparators(plan.targetPath) + "\n\n";
    information += wholeFolder ?
        "The entire folder will be moved, including all versions, checkpoints, exports, training history and any datasets stored inside it.\n" :
        "This run's entire folder will be moved, including its checkpoints, exports, training history and any other files inside it.\n";
    information += QString("%1 listed model run(s) are inside this folder, including runs hidden by filters.\n").arg(plan.runs.size());
    if (!plan.selectedBy.isEmpty()) information += "Currently selected for: " + plan.selectedBy.join(", ") +
        ". Choose another model or restore this folder before using it again.\n";
    information += "You can restore it from the Recycle Bin, then Refresh. Deleting a parent checkpoint or retained dataset can affect later retraining.";
    confirm.setInformativeText(information);
    confirm.setDetailedText("Model run folders included:\n" + plan.runs.join('\n'));
    auto* remove = confirm.addButton("Move to Recycle Bin", QMessageBox::DestructiveRole);
    auto* cancel = confirm.addButton(QMessageBox::Cancel);
    confirm.setDefaultButton(cancel);
    confirm.setEscapeButton(cancel);
    confirm.exec();
    if (confirm.clickedButton() != remove) return;
    // A dialog can stay open while a job starts or the filesystem changes.
    if (busy_) { status_->setText("Wait for the current Studio job to finish before deleting models."); return; }
    if (removalBlockReason) {
        const auto reason = removalBlockReason();
        if (!reason.isEmpty()) { status_->setText(reason); return; }
    }
    const auto checked = planModelRemoval(model, directory_, roots_, wholeFolder);
    if (!checked.error.isEmpty() || checked.targetPath != plan.targetPath || checked.runs != plan.runs || checked.selectedBy != plan.selectedBy) {
        status_->setText(checked.error.isEmpty() ? "The folder changed while confirmation was open. Refresh and review it again." : checked.error);
        return;
    }
    QFile target(checked.targetPath);
    const bool moved = target.moveToTrash();
    const auto error = target.errorString();
    refreshModels();
    saveFilters();
    status_->setText(moved ? "Moved " + name + " to the Recycle Bin. Restore it there, then Refresh, to undo." :
        "Could not move the folder to the Recycle Bin: " + error + ". No permanent delete was attempted.");
}

void ModelLibrary::updateSelection() {
    const auto* model = selected();
    use_->setEnabled(!busy_ && model && model->completedExport);
    useSwing_->setEnabled(!busy_ && model && model->completedExport && hasBallClass(model));
    improve_->setEnabled(!busy_ && model && !model->checkpointPath.isEmpty());
    folder_->setEnabled(model != nullptr);
    deleteModel_->setEnabled(!busy_ && model);
    deleteFolder_->setEnabled(!busy_ && model);
    use_->setToolTip(model && !model->completedExport ? "A completed Apollo ONNX export is needed to equip this model." : "Select this model for Aim Engine. If vision is running, reload detection while capture continues. Titan output turns off during the change.");
    useSwing_->setToolTip(!model||!model->completedExport?"A completed Apollo ONNX export is needed.":!hasBallClass(model)?"MLB Vision needs a ball or baseball class; player and pitch-marker-only models cannot track the baseball.":"Select this ball model for Auto Swing. If vision is running, reload detection while capture continues. Your boxes and timing are kept; Auto Swing turns off during the change.");
    improve_->setToolTip(model && model->checkpointPath.isEmpty() ? "The training checkpoint best.pt is missing." : "Open training setup using this checkpoint as the starting point.");
    detail_->setHtml(model ? modelHistoryHtml(*model) : models_.empty() ?
        "<p>Select a saved model to see its training history.</p>" : visibleModels_.empty() ?
        "<p>No models match these filters. Change or clear the filters to see your models.</p>" :
        "<p>Select a model from the filtered list.</p>");
    status_->setText(model || !models_.empty() ? QString{} : "Train a model in Dataset Studio, then refresh this list.");
    if (model) {
        QSettings saved(directory_ + "/model-library.ini", QSettings::IniFormat);
        saved.setValue("selectedRun", model->runDirectory);
    }
}
} // namespace apollo::app
