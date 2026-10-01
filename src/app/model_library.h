#pragma once
#include <QWidget>
#include <QJsonObject>
#include <QDateTime>
#include <QStringList>
#include <functional>
#include <vector>

class QLabel;
class QListWidget;
class QTextBrowser;
class QPushButton;

namespace apollo::app {
struct LocalModelRecord {
    QString name, context, runDirectory, manifestPath, checkpointPath, modelPath, state;
    QString progress, processNote;
    QDateTime updated;
    QDateTime lastSaved;
    QJsonObject receipt, manifest, status, comparison;
    bool completedExport{};
    int completedEpochs{-1};
    int peakValidationEpoch{-1};
    double peakValidationMap{-1};
};

// Bounded discovery: metadata and small result CSVs only. No checkpoints,
// image inventories, datasets or arbitrary workspace directories are loaded.
std::vector<LocalModelRecord> discoverLocalModels(const QString& settingsDirectory,
                                                 const QStringList& roots = {});
QString modelHistoryHtml(const LocalModelRecord& model);
bool savedTrainingProcessEnded(const QJsonObject& status);

class ModelLibrary final : public QWidget {
public:
    explicit ModelLibrary(const QString& directory, QWidget* parent = nullptr,
                          const QStringList& roots = {});
    std::function<bool(const QString&)> onUseModel;
    std::function<bool(const QString&)> onUseSwingModel;
    std::function<void(const QString&)> onImproveModel;
    void refreshModels();
    void setBusy(bool busy);
    bool selectModel(const QString& path);
    QString selectedModelPath() const;
    int modelCount() const { return static_cast<int>(models_.size()); }
private:
    void updateSelection();
    const LocalModelRecord* selected() const;
    QString directory_;
    QStringList roots_;
    std::vector<LocalModelRecord> models_;
    QListWidget* list_{};
    QTextBrowser* detail_{};
    QLabel *summary_{}, *status_{};
    QPushButton *use_{}, *useSwing_{}, *improve_{}, *folder_{};
    bool busy_{};
};
} // namespace apollo::app
