#include "app/model_library.h"
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QItemSelectionModel>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QSettings>
#include <QTemporaryDir>
#include <QTextBrowser>
#include <cstdlib>
#include <iostream>

namespace {
void check(bool value, const char* message) {
    if (!value) { std::cerr << message << '\n'; std::exit(1); }
}
void write(const QString& path, const QByteArray& contents) {
    check(QDir().mkpath(QFileInfo(path).absolutePath()), "create fixture directory");
    QFile file(path);
    check(file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size(), "write fixture");
}
void json(const QString& path, const QJsonObject& object) { write(path, QJsonDocument(object).toJson()); }
void exported(const QString& path) {
    json(path + "/detector.json", {{"schema", "apollo.aim-model/1"}, {"model", "detector.onnx"},
        {"classes", QJsonArray{"ally", "enemy"}}, {"architecture", "yolo11n.yaml"}, {"input_size", 640}});
    write(path + "/detector.onnx", "not loaded by library");
    write(path + "/training/weights/best.pt", "not unpickled by library");
}
const apollo::app::LocalModelRecord* find(const std::vector<apollo::app::LocalModelRecord>& models, const QString& run) {
    for (const auto& model : models) if (QDir::cleanPath(model.runDirectory) == QDir::cleanPath(run)) return &model;
    return nullptr;
}
}

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    QTemporaryDir temporary;
    check(temporary.isValid(), "temporary workspace");
    const auto settings = temporary.path() + "/settings";
    const auto root = temporary.path() + "/models";
    const auto complete = root + "/teams-v4/run-20260921-121253";
    exported(complete);
    const QJsonObject oldSource{{"name", "Older teams data"}, {"role", "original"},
        {"images", QJsonObject{{"train", 80}, {"val", 10}, {"test", 8}}}, {"classes", QJsonArray{"ally", "enemy"}}};
    const QJsonObject newSource{{"name", "New <red> samples"}, {"role", "added"},
        {"images", QJsonObject{{"train", 20}, {"val", 2}, {"test", 1}}},
        {"provenance", QJsonArray{QJsonObject{{"project", "red-targets"}, {"version", 4}}}}};
    const QJsonObject parent{{"name", "old-teams"}, {"version", 3}, {"checkpoint", "D:/old/training/weights/best.pt"}, {"history", "verified"}};
    const QJsonObject receipt{{"model_name", "teams-v4"}, {"classes", QJsonArray{"ally", "enemy"}},
        {"images", QJsonObject{{"train", 99}, {"val", 11}, {"test", 8}}}, {"epochs", 100}, {"patience", 20},
        {"batch", 8}, {"workers", 4}, {"input_size", 640}, {"architecture", "yolo11n.yaml"}, {"gpu", "Test GPU"},
        {"initial_weights", "D:/old/training/weights/best.pt"}, {"checkpoint_hashes", QJsonObject{{"best.pt", "recorded-only"}}},
        {"model_data", QJsonObject{{"parent", parent}, {"sources", QJsonArray{oldSource, newSource}},
            {"ancestors", QJsonArray{QJsonObject{{"name", "Old 30k model"}, {"version", 1}}, parent}},
            {"duplicates_removed", 1}, {"overlap_removed", 1}}},
        {"metrics", QJsonObject{{"metrics/precision(B)", .8}, {"metrics/mAP50(B)", .75}}}};
    json(complete + "/training-receipt.json", receipt);
    json(complete + "/final-status.json", {{"state", "complete"}, {"epochs", 100}, {"started_unix", 1789990000.0}});
    json(complete + "/status.json", {{"state", "error"}}); // Final record takes precedence.
    write(complete + "/training/results.csv", "epoch,metrics/mAP50-95(B)\n9,0.6\n28,0.3\n29,0.4\n");
    const auto partial = root + "/incomplete";
    exported(partial);
    json(partial + "/status.json", {{"state", "training"}, {"epochs", 100}, {"epoch", 3}, {"completed_epochs", 2}});
    write(partial + "/training/results.csv", "epoch,metrics/mAP50-95(B)\n1,0.1\n2,0.2\n3,0.8"); // Unflushed row ignored.
    const auto failed = root + "/failed";
    exported(failed);
    json(failed + "/final-status.json", {{"state", "error"}, {"message", "Export failed"}});
    json(failed + "/status.json", {{"state", "complete"}});
    const auto unknown = root + "/unrecorded-checkpoint";
    write(unknown + "/best.pt", "no model deserialization");
    const auto legacy = root + "/legacy-export";
    exported(legacy);
    const auto outside = temporary.path() + "/external-run";
    exported(outside);
    json(outside + "/final-status.json", {{"state", "complete"}});
    // Discovery must not walk training internals or datasets as model roots.
    exported(root + "/datasets/should-not-be-discovered");
    exported(complete + "/training/nested-model-should-not-be-discovered");
    QSettings training(settings + "/training.ini", QSettings::IniFormat);
    training.setValue("lastCompletedRun", outside);
    training.setValue("lastRun", partial);
    training.sync();
    QSettings cv(settings + "/cv.ini", QSettings::IniFormat);
    cv.setValue("aim/model", complete + "/detector.json");
    cv.sync();
    auto models = apollo::app::discoverLocalModels(settings, {root, complete});
    if (models.size() != 6) for (const auto& model : models) std::cerr << model.runDirectory.toStdString() << " | " << model.manifestPath.toStdString() << " | " << model.checkpointPath.toStdString() << '\n';
    check(models.size() == 6, "bounded roots plus remembered run; duplicates and excluded internals omitted");
    const auto* good = find(models, complete);
    check(good && good->completedExport && good->state == "Ready", "final completion wins over stale status");
    check(good->completedEpochs == 29 && good->receipt["epochs"].toInt() == 100, "requested 100 never mistaken for completed 29");
    check(good->peakValidationEpoch == 9, "peak validation epoch read separately");
    check(good->context == "teams-v4", "generated run uses actual enclosing model folder for recognition");
    const auto html = apollo::app::modelHistoryHtml(*good);
    check(html.contains("Older teams data") && html.contains("New &lt;red&gt; samples") && html.contains("Old 30k model"),
          "current datasets and escaped names plus ancestor history shown");
    check(html.contains("Previous dataset reused in this run") && html.contains("New data added in this run") &&
          html.contains("Earlier images are part of this run only when listed"), "inheritance distinguished from actual run datasets");
    check(html.contains("has not reverified") && html.contains("does not identify the evaluation split"), "hash and metric limitations honest");
    check(!html.contains("Same-image comparison"), "no report means no comparison section");
    check(!find(models, failed)->completedExport, "failed status cannot equip residual export");
    check(!find(models, partial)->completedExport && find(models, partial)->completedEpochs == 2, "incomplete export disabled and partial CSV row ignored");
    check(find(models, partial)->state == "Training (last saved)" && find(models, partial)->progress == "Epoch 3 / 100 · 2 completed",
          "training report has readable saved state and epoch progress without claiming process liveness");
    check(find(models, unknown)->receipt.isEmpty() && apollo::app::modelHistoryHtml(*find(models, unknown)).contains("Unknown training history"),
          "weights alone have unknown history");
    check(find(models, legacy)->completedExport, "standalone completed export usable without inventing history");
    auto withSplit = *good;
    withSplit.receipt["evaluation_split"] = "test";
    check(apollo::app::modelHistoryHtml(withSplit).contains("Recorded split: <b>test</b>"), "explicit metric split shown");

    const QJsonObject previousResult{{"checkpoint", temporary.path() + "/overwatch30k/detector-20260911-100124/training/weights/best.pt"},
        {"sha256", "baseline-hash"}, {"total_enemies", 100}, {"total_allies", 20},
        {"unique_enemies_found", 80}, {"unique_allies_called_enemy", 10},
        {"enemy_recall_at_iou_50", .8}, {"ally_false_target_rate", .5},
        {"team_classification_supported", false}, {"baseline_target_class", "Hero"},
        {"target_mapping", QJsonObject{{"Hero", "enemy_target_attempt"}}}};
    const QJsonObject newResult{{"checkpoint", complete + "/training/weights/best.pt"}, {"sha256", "recorded-only"},
        {"total_enemies", 100}, {"total_allies", 20}, {"unique_enemies_found", 90}, {"unique_allies_called_enemy", 1},
        {"enemy_recall_at_iou_50", .9}, {"ally_false_target_rate", .05}, {"team_classification_supported", true}};
    const QJsonObject comparison{{"schema", "apollo.team-model-comparison/2"}, {"images", 44}, {"confidence", .44}, {"match_iou", .5},
        {"audit", QJsonObject{{"source_images", 47}, {"eligible_images", 44}}},
        {"results", QJsonObject{{"previous", previousResult}, {"new", newResult}}}};
    json(complete + "/comparison-30k.json", comparison);
    const auto comparedModels = apollo::app::discoverLocalModels(settings, {root});
    auto compared = *find(comparedModels, complete);
    const auto comparisonText = apollo::app::modelHistoryHtml(compared);
    check(comparisonText.contains("44 shared test images") && comparisonText.contains("Confidence 44%") &&
        comparisonText.contains("80.0%") && comparisonText.contains("5.0%") && comparisonText.contains("overwatch30k"),
        "real comparison schema maps previous and new results with confidence and context");
    check(comparisonText.contains("lower is better") && comparisonText.contains("Hero") &&
        comparisonText.contains("does not classify enemies versus teammates") && comparisonText.contains("before Apollo's blue-teammate filter"),
        "raw comparison and generic baseline limitations clearly explained");
    auto malformed = newResult;
    malformed["ally_false_target_rate"] = 1.5;
    compared.comparison["results"] = QJsonObject{{"previous", previousResult}, {"new", malformed}};
    check(!apollo::app::modelHistoryHtml(compared).contains("Same-image comparison"), "invalid rate outside zero to one rejected");
    malformed = newResult;
    malformed["unique_enemies_found"] = 99;
    compared.comparison["results"] = QJsonObject{{"previous", previousResult}, {"new", malformed}};
    check(!apollo::app::modelHistoryHtml(compared).contains("Same-image comparison"), "rates must agree with recorded counts");
    malformed = newResult;
    malformed["sha256"] = "other-model";
    compared.comparison["results"] = QJsonObject{{"previous", previousResult}, {"new", malformed}};
    check(!apollo::app::modelHistoryHtml(compared).contains("Same-image comparison"), "different checkpoint comparison omitted");
    compared.comparison = comparison;
    compared.comparison["images"] = 0;
    check(!apollo::app::modelHistoryHtml(compared).contains("Same-image comparison"), "invalid image count rejected");
    compared.comparison = comparison;
    compared.comparison["schema"] = "apollo.team-model-comparison/1";
    check(!apollo::app::modelHistoryHtml(compared).contains("Same-image comparison"), "unsupported comparison schema omitted");

    apollo::app::ModelLibrary library(settings, nullptr, {root});
    check(library.modelCount() == 6 && library.selectedModelPath() == complete + "/detector.json", "saved aim model selected first");
    auto* use = library.findChild<QPushButton*>("modelLibraryUse");
    auto* useSwing = library.findChild<QPushButton*>("modelLibraryUseSwing");
    check(useSwing&&!useSwing->isEnabled(),"Player-only models cannot be equipped in MLB Vision");
    auto* improve = library.findChild<QPushButton*>("modelLibraryImprove");
    check(use->isEnabled() && improve->isEnabled(), "completed model actions enabled");
    QString equipped, parentCheckpoint;
    library.onUseModel = [&](const QString& path) { equipped = path; return true; };
    library.onImproveModel = [&](const QString& path) { parentCheckpoint = path; };
    use->click();
    improve->click();
    check(equipped == complete + "/detector.json" && parentCheckpoint == complete + "/training/weights/best.pt",
          "actions route exported manifest and actual training checkpoint");
    auto* list = library.findChild<QListWidget*>("modelLibraryList");
    int accessibleRow = -1;
    for (int index = 0; index < list->count(); ++index)
        if (list->item(index)->data(Qt::UserRole).toString() == legacy + "/detector.json") accessibleRow = index;
    check(accessibleRow >= 0 && list->currentRow() != accessibleRow, "alternate accessible selection available");
    list->selectionModel()->select(list->model()->index(accessibleRow, 0), QItemSelectionModel::ClearAndSelect);
    check(list->currentRow() == accessibleRow && library.selectedModelPath() == legacy + "/detector.json" &&
        library.findChild<QTextBrowser*>("modelLibraryDetails")->toPlainText().contains("Folder: legacy-export"),
        "selection-only accessibility updates current model and displayed details");
    use->click();
    improve->click();
    check(equipped == legacy + "/detector.json" && parentCheckpoint == legacy + "/training/weights/best.pt",
        "accessible highlighted model is the model used by both actions");
    list->selectionModel()->clearSelection();
    check(library.selectedModelPath().isEmpty() && !use->isEnabled() && !improve->isEnabled(),
        "cleared accessible selection cannot act on a previously selected model");
    check(library.selectModel(complete), "restore complete model after accessibility check");
    library.setBusy(true);
    library.setBusy(true);
    check(!use->isEnabled() && !improve->isEnabled(), "active studio job disables equip and improve");
    library.setBusy(false);
    check(use->isEnabled() && improve->isEnabled(), "actions recover when idle");
    check(library.selectModel(partial) && !use->isEnabled() && improve->isEnabled(), "partial run may improve checkpoint but cannot equip export");
    library.refreshModels();
    check(library.selectedModelPath() == partial + "/detector.json", "refresh preserves selected run");
    check(library.selectModel(unknown + "/best.pt") && !use->isEnabled() && improve->isEnabled(), "bare checkpoint is improve-only");
    check(QFile::remove(complete + "/detector.onnx"), "remove exported fixture");
    library.refreshModels();
    check(library.selectModel(complete) && !use->isEnabled(), "missing export noticed after refresh");
    check(QFile::remove(complete + "/training/weights/best.pt"), "remove checkpoint fixture");
    library.refreshModels();
    check(!improve->isEnabled(), "missing checkpoint disables improve");
    const auto ballRun=root+"/baseball-model";
    exported(ballRun);
    json(ballRun+"/detector.json",{{"schema","apollo.aim-model/1"},{"model","detector.onnx"},{"classes",QJsonArray{"baseball"}}});
    library.refreshModels();check(library.selectModel(ballRun)&&useSwing->isEnabled(),"Completed baseball detector enables MLB Vision");
    QString swingModel;library.onUseSwingModel=[&](const QString& path){swingModel=path;return true;};
    useSwing->click();check(swingModel==ballRun+"/detector.json"&&library.findChild<QLabel*>("modelLibraryStatus")->text().contains("MLB Vision"),"MLB action sends the highlighted manifest to its own callback");
    library.setBusy(true);check(!useSwing->isEnabled(),"Training or annotation jobs block MLB model selection too");library.setBusy(false);
    library.onUseSwingModel=[](const QString&){return false;};useSwing->click();
    check(library.findChild<QLabel*>("modelLibraryStatus")->text().startsWith("Could not"),"Rejected MLB handoff does not claim the model was selected");
    library.selectModel(partial);check(!useSwing->isEnabled(),"Incomplete models cannot be equipped in MLB Vision");
#ifdef Q_OS_WIN
    json(partial + "/status.json", {{"state", "training"}, {"epochs", 100}, {"pid", 4294967280.0},
        {"started_unix", 1789990000.0}, {"completed_epochs", 2}});
    models = apollo::app::discoverLocalModels(settings, {root});
    check(find(models, partial)->state == "Interrupted (last saved: training)", "exited recorded PID marks interrupted training conservatively");
    json(partial + "/status.json", {{"state", "training"}, {"epochs", 100}, {"pid", double(QCoreApplication::applicationPid())},
        {"started_unix", 1000.0}, {"completed_epochs", 2}});
    models = apollo::app::discoverLocalModels(settings, {root});
    check(find(models, partial)->state == "Interrupted (last saved: training)", "reused PID cannot pretend an old training run is alive");
#endif

    // Optional read-only acceptance against a real, bounded models folder.
    if (argc > 1) {
        const auto actual = apollo::app::discoverLocalModels(temporary.path() + "/empty-settings", {QString::fromLocal8Bit(argv[1])});
        check(!actual.empty(), "real models discovered");
        for (const auto& model : actual) {
            if (model.runDirectory.contains("overwatch-red-blue-v4")) {
                check(model.completedEpochs == 29 && model.receipt["epochs"].toInt() == 100, "real v4 completed 29 of requested 100");
                check(model.peakValidationEpoch == 9, "real v4 peak validation epoch 9");
                std::cout << "Real v4: 29 completed / 100 requested; peak validation epoch 9\n";
            }
            if (model.runDirectory.contains("overwatch-recent-only-20260922-024210-0b687d")) {
                check(model.context == "overwatch-recent-only-v1", "timestamped recent-only run uses short enclosing model folder");
                check(model.completedEpochs == 53 && model.receipt["epochs"].toInt() == 100,
                    "recent-only model completed 53 of requested 100");
                const auto detail = apollo::app::modelHistoryHtml(model);
                check(detail.contains("Same-image comparison") && detail.contains("44 shared test images") &&
                    detail.contains("Confidence 44%") && detail.contains("overwatch30k") && detail.contains("0.0%"),
                    "actual recent-only comparison visible with baseline context and zero teammate targets");
                std::cout << "Recent-only: 53 completed / 100 requested; 44-image comparison visible\n";
            }
        }
    }
    std::cout << "Model library checks passed\n";
}
