#pragma once
#include <QWidget>
#include <QProcess>
#include <QSettings>
#include <QTimer>
#include <QJsonObject>
#include <QJsonArray>
#include <functional>
#include <memory>

class QLabel;
class QLineEdit;
class QListWidget;
class QComboBox;
class QSpinBox;
class QPushButton;
class QPlainTextEdit;
class QProgressBar;
class QSlider;
class QTabWidget;
class QCheckBox;

namespace apollo::app {
class TrainingPanel final : public QWidget {
public:
    explicit TrainingPanel(const QString& directory, QWidget* parent=nullptr);
    ~TrainingPanel() override;
    bool busy() const { return process_.state()!=QProcess::NotRunning; }
    bool importDataset(const QString& path, bool original=false);
    bool importExportedDataset(const QString& path);
    bool selectParentModel(const QString& path);
    bool trainPitchBatch(const QString& parent, const QString& data, int epochs);
    void setBlocked(bool blocked);
    void stopForClose();
    std::function<QString()> startBlockReason;
    std::function<bool(const QString&)> onLoadModel;
    std::function<void()> onBusyChanged;
private:
    void startTraining();
    void stop();
    void readOutput();
    void pollStatus();
    void showInspection(const QJsonObject& info);
    void updateControls();
    void saveSettings();
    void applyResources(int preset);
    void showResources();
    void selectModelFamily();
    void showModelChoice();
    void reviewData();
    void showParent(const QJsonObject& info);
    void refreshSources();
    void showRecipe();
    void showReviewSummary();
    void invalidateCombination();
    void launch(const QString& script, const QStringList& arguments);
    QString resource(const QString& installed, const QString& source) const;
    std::unique_ptr<QSettings> settings_;
    QProcess process_;
    QTimer timer_;
    QByteArray output_;
    QString action_, runPath_, manifestPath_, cancelPath_, logPath_, cachePath_;
    QJsonObject inspection_, lastStatus_;
    QJsonObject parentModel_;
    QJsonArray sources_;
    QJsonArray modelFamilies_;
    QString combination_, requestPath_, completedRun_;
    bool importingOriginal_{};
    int pitchBatchStage_{};
    unsigned pitchBatchGeneration_{};
    QString pitchBatchData_;
    QComboBox* mode_{};
    QWidget* parentBox_{};
    QListWidget* sourcesList_{};
    QLabel *parentInfo_{}, *historyInfo_{}, *sourceInfo_{}, *reviewInfo_{};
    QPushButton *review_{}, *removeSource_{}, *openSource_{}, *locateOriginal_{}, *recentModel_{};
    QWidget* controls_{};
    QWidget* setupControls_{};
    QTabWidget* tabs_{};
    QLabel *recipe_{}, *modeInfo_{};
    QLineEdit *data_{}, *name_{}, *destination_{}, *python_{}, *checkpoint_{};
    QListWidget* classes_{};
    QComboBox *family_{}, *model_{}, *size_{}, *preprocessing_{};
    QLabel* modelInfo_{};
    QSpinBox *epochs_{}, *batch_{}, *workers_{}, *patience_{};
    QCheckBox* preserveTeamColors_{};
    QSlider* resources_{};
    QLabel* resourceInfo_{};
    QLabel* throughput_{};
    QLabel *datasetInfo_{}, *gpu_{}, *status_{}, *timing_{}, *metrics_{};
    QPushButton *start_{}, *stop_{}, *load_{}, *folder_{};
    QProgressBar* progress_{};
    QPlainTextEdit* log_{};
    bool blocked_{}, stopping_{}, receivedImport_{};
};
}
