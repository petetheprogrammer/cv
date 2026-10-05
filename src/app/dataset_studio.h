#pragma once
#include <QWidget>
#include <QJsonArray>
#include <QJsonObject>
#include <QImage>
#include <QProcess>
#include <QSettings>
#include <QElapsedTimer>
#include <QHash>
#include <functional>
#include <memory>
#include <set>

class QComboBox;
class QCheckBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QProgressBar;
class QPushButton;
class QTabWidget;
class QSlider;
class QSpinBox;
namespace apollo::cv {struct FrameResult;}

namespace apollo::app {
class TrainingPanel;
class ModelLibrary;
class PitchStudio;
class AnnotationCanvas final : public QWidget {
public:
    explicit AnnotationCanvas(QWidget* parent=nullptr);
    void setFrame(QImage image, const QJsonArray& boxes);
    void refreshImage(QImage image);
    void setDetectionLabel(const QString& text) { detectionLabel_=text;update(); }
    QJsonArray boxes() const;
    void removeSelected();
    void undo();
    void fitToView();
    void setZoomPercent(double percent);
    double zoomPercent() const;
    QString viewDescription() const;
    void setIgnoreTopRight(bool enabled);
    bool ignoresTopRight() const { return ignoreTopRight_; }
    bool setIgnoreRegion(const QRectF& normalized);
    QRectF ignoreRegion() const { return ignoreRegion_; }
    QRectF ignoredImageRect() const;
    void setEditingIgnoreArea(bool enabled);
    bool editingIgnoreArea() const { return editingArea_==1; }
    void setDetectionWindow(bool enabled);
    bool detectionWindowEnabled() const { return detectionWindow_; }
    bool setDetectionRegion(const QRectF& normalized);
    QRectF detectionRegion() const { return detectionRegion_; }
    QRectF detectionImageRect() const;
    void setEditingDetectionArea(bool enabled);
    bool editingDetectionArea() const { return editingArea_==2; }
    bool editingArea() const { return editingArea_!=0; }
    void finishAreaEditing();
    bool hasSelection() const { return selected_>=0 && selected_<boxes_.size(); }
    bool canUndo() const { return !history_.isEmpty(); }
    std::function<void()> onChanged;
    std::function<void()> onViewChanged;
    std::function<void()> onSelectionChanged;
    std::function<void()> onIgnoreRegionChanged;
    std::function<void()> onIgnoreEditingChanged;
    std::function<void()> onDetectionRegionChanged;
protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void resizeEvent(QResizeEvent*) override;
private:
    QRectF imageRect() const;
    QPointF imagePoint(QPointF point) const;
    void changed();
    void limitPan();
    bool setRegion(QRectF& destination, const QRectF& normalized);
    QRectF sourceRect(const QRectF& normalized) const;
    QRectF& editingRegion();
    QRectF editingImageRect() const;
    void setAreaEditing(int mode);
    void regionChanged();
    QImage image_;
    QString detectionLabel_{"SAM detection window"};
    QList<QRectF> boxes_, before_;
    QList<QList<QRectF>> history_;
    QPointF start_;
    QRectF original_;
    int selected_{-1}, corner_{-1};
    bool drawing_{}, moving_{};
    double zoom_{};
    QPointF pan_, panStart_;
    bool panning_{};
    bool ignoreTopRight_{};
    QRectF ignoreRegion_{2./3,0,1./3,1./3}, regionBefore_;
    bool detectionWindow_{};
    QRectF detectionRegion_{.25,.15,.5,.75};
    int editingArea_{};
    bool draggingRegion_{}, drawingRegion_{};
    int regionHandle_{-1};
};

class DatasetStudio final : public QWidget {
public:
    explicit DatasetStudio(const QString& settingsDirectory, QWidget* parent=nullptr);
    ~DatasetStudio() override;
    bool openProject(const QString& directory);
    void stopForClose();
    bool busy() const;
    bool updateBlocked() const;
    bool saveForUpdate();
    bool releaseIdleModels();
    void offerPitchFrame(const cv::FrameResult& frame);
    std::function<bool(const QJsonObject&)> onPitchCapture;
    std::function<bool()> canRunInference;
    std::function<bool(const QString&)> onLoadModel;
    std::function<bool(const QString&)> onLoadSwingModel;
protected:
    void dragEnterEvent(QDragEnterEvent*) override;
    void dropEvent(QDropEvent*) override;
    void resizeEvent(QResizeEvent*) override;
private:
    void newProject();
    void importVideos(QStringList paths={});
    void refreshProject();
    void loadFrame(int row);
    bool saveFrame(const QString& review={});
    void reviewFrame(const QString& state);
    QList<int> batchExcludeRows() const;
    void updateBatchExclude();
    void excludeBatch();
    void undoExcludeBatch();
    void run(const QString& action, const QJsonObject& request={});
    void handleOutput();
    void updateImportProgress(const QJsonObject& event);
    void updateControls();
    void updateSummary();
    void updateCurrentRow();
    void updateRowState(int row, const QJsonObject& annotation);
    void selectReviewRow(int row);
    void refreshReviewRows(const QList<int>& rows);
    bool matchesReviewFilter(int row) const;
    void rebuildReviewMatches();
    void applyReviewFilters();
    void updateReviewFilterSummary();
    int adjacentReviewRow(int row, int direction) const;
    int reviewSuccessor(int row) const;
    void updateSpeed();
    void saveSettings();
    void updateIgnoreEditing();
    QJsonArray ignoreRegionRequest() const;
    QJsonArray detectionRegionRequest() const;
    void saveDetectionWindow();
    void loadDetectionWindow();
    QJsonObject downtimeRequest() const;
    void cancel();
    QString workerPath() const;
    QString localPath(const QString& relative) const;
    QString projectPath_, requestPath_, cancelPath_, currentAction_;
    QString currentFrameId_;
    QJsonObject project_, annotation_, currentFrame_;
    QHash<QString,int> frameRows_;
    int approvedCount_{}, processedCount_{}, excludedCount_{};
    std::set<int> reviewMatches_;
    int boxFilterIndex_{}, statusFilterIndex_{};
    QElapsedTimer annotationPreviewClock_;
    QByteArray output_, errors_;
    QProcess process_;
    std::unique_ptr<QSettings> settings_;
    QLineEdit *prompt_{}, *model_{}, *python_{};
    QDoubleSpinBox *interval_{}, *threshold_{};
    QComboBox *matches_{}, *split_{};
    QComboBox *boxFilter_{}, *statusFilter_{};
    QWidget* reviewFilters_{};
    QWidget* reviewToolsPanel_{};
    QPushButton* showReviewTools_{};
    bool reviewToolsWide_{true};
    QLabel* filterSummary_{};
    QPushButton* resetReviewFilters_{};
    QListWidget* frames_{};
    AnnotationCanvas* canvas_{};
    QLabel *projectLabel_{}, *status_{}, *frameLabel_{};
    QLabel* zoomLabel_{};
    QLabel *summary_{}, *importSummary_{}, *exportSummary_{};
    QTabWidget* workflow_{};
    TrainingPanel* training_{};
    ModelLibrary* models_{};
    PitchStudio* pitches_{};
    QPushButton* trainExport_{};
    QCheckBox* includeSkipped_{};
    QCheckBox* highestConfidenceOnly_{};
    QCheckBox* skipDowntime_{};
    QSpinBox *downtimeDetected_{}, *downtimeEmpty_{}, *downtimeSkip_{};
    QWidget* downtimeControls_{};
    QCheckBox* everyFrame_{};
    QCheckBox* ignoreTopRight_{};
    QCheckBox* detectionWindow_{};
    QSlider* speed_{};
    QSlider* batchExcludeCount_{};
    QSpinBox* batchExcludeNumber_{};
    QWidget* batchControls_{};
    QLabel* batchExcludeInfo_{};
    QPushButton *batchExclude_{}, *undoBatchExclude_{};
    struct BatchReviewChange { QString path; QJsonObject before, after; int row; };
    QList<BatchReviewChange> batchUndo_;
    int batchUndoRow_{};
    QLabel* speedInfo_{};
    QProgressBar* progress_{};
    QLabel* progressDetails_{};
    QWidget* jobPanel_{};
    QWidget *projectControls_{}, *settingsControls_{}, *reviewControls_{}, *splitControls_{};
    QWidget *importControls_{}, *labelControls_{};
    QPushButton *annotate_{}, *export_{}, *cancel_{};
    QPushButton* resumeProject_{};
    QPushButton *previous_{}, *next_{}, *undo_{}, *remove_{}, *toLabel_{}, *toReview_{};
    QPushButton *approveFrame_{}, *excludeFrame_{};
    QPushButton *editIgnore_{}, *resetIgnore_{}, *adjustIgnore_{};
    QPushButton *editDetection_{}, *resetDetection_{}, *adjustDetection_{};
    QLabel* editHelp_{};
    bool dirty_{}, refreshing_{}, receivedTerminal_{}, importProgressShown_{};
    int pendingRow_{-1};
    unsigned generation_{};
};
}
