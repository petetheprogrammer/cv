#pragma once
#include <QWidget>
#include <QJsonObject>
#include <QJsonArray>
#include <QProcess>
#include <QTimer>
#include <QElapsedTimer>
#include <QSettings>
#include <QImage>
#include <QHash>
#include <functional>
#include <memory>
#include <vector>
class QLabel; class QLineEdit; class QComboBox; class QSpinBox; class QPushButton;
class QListWidget; class QSlider; class QCheckBox; class QProgressBar;
class QShowEvent;
namespace apollo::cv { struct FrameResult; }
namespace apollo::app {
class AnnotationCanvas;
struct LocalModelRecord;
class PitchStudio final : public QWidget {
public:
    explicit PitchStudio(const QString& settingsDirectory,QWidget* parent=nullptr);
    ~PitchStudio() override;
    bool busy() const;
    bool collecting() const {return collecting_;}
    bool saveForUpdate();
    bool openProject(const QString& path);
    void offerFrame(const cv::FrameResult& frame);
    void stopForClose();
    bool releaseSuggestionModel();
    std::function<bool(const QJsonObject&)> onCaptureCommand;
    std::function<bool()> canProcess;
    std::function<bool(const QString&,const QString&,int)> onTrainBatch;
    std::function<void()> onBusyChanged;
private:
    void showEvent(QShowEvent* event) override;
    void refreshTrainingModels(); void updateTrainingModel();
    const LocalModelRecord* selectedTrainingModel() const;
    void poll(); void refreshPitches(); void loadPitch(int row); void showFrame(int row);
    void refreshBatchHistory();
    bool saveFrame(bool accept=false,bool exclude=false,bool empty=false);
    void approvePitch(bool approve); void setBoundary(bool first);
    bool advanceRange();
    void refreshReview(); void advanceCheck(bool missingOnly=false,bool includeCurrent=false);
    void finishFrame(bool exclude=false,bool empty=false); void scheduleRecovery();
    QString recoveryModel(bool forceLatest=false);
    void collect(); void stopCollection(); void editRegion(int mode); void saveConfig();
    void run(const QString& action,bool selectedRange=false); void readOutput(); void updateControls(); void trainBatch();
    void startSuggestion(const QString& python,const QString& worker); void readSuggestionOutput();
    QString resource(const QString& installed,const QString& source) const;
    QString directory_,root_,pitchFolder_,action_,requestPath_,cancelPath_,exportPath_,parentPath_;
    std::vector<LocalModelRecord> ballModels_;
    bool latestParent_{true};
    std::unique_ptr<QSettings> settings_;
    QJsonObject pitch_,labels_,jobResult_;
    QHash<QString,QJsonObject> pitchSummaries_;
    QHash<QString,QString> submittedPitches_;
    QJsonArray zone_{.45,.45,.55,.75},flight_{.25,.15,.75,.95};
    QImage live_;
    AnnotationCanvas* canvas_{};
    QLineEdit *projectLabel_{},*session_{},*sam_{};
    QComboBox *split_{},*playSpeed_{},*suggestEngine_{},*trainingModel_{};
    QSpinBox *confidence_{},*epochs_{},*streak_{},*gap_{},*storage_{},*recoveryConfidence_{},*recoveryFloor_{},*rangePreroll_{};
    QCheckBox *autoLabel_{},*autoRecover_{},*latestRecovery_{},*discardOutside_{};
    QCheckBox* showPastBatches_{};
    QLabel *status_{},*summary_{},*frameInfo_{},*reviewSummary_{},*recoveryInfo_{},*suggestValue_{};
    QLabel* trainingModelInfo_{};
    QListWidget *pitches_{},*flags_{};
    QSlider *timeline_{},*suggestConfidence_{};
    QPushButton *collect_{},*stopCollect_{},*label_{},*stopJob_{},*play_{},*approve_{},*exclude_{},*train_{},*acceptFrame_{},*skipFrame_{},*emptyFrame_{},*editZone_{},*editFlight_{},*doneRegion_{},*first_{},*last_{};
    QPushButton *recover_{},*recoverAll_{},*nextMissing_{},*nextCheck_{},*suggest_{},*findRanges_{};
    QProgressBar* progress_{};
    QWidget *setup_{},*reviewButtons_{};
    QWidget* trainingModelControls_{};
    QPushButton* trainingModelDetails_{};
    QTimer poll_,replay_,recoveryTimer_;
    QElapsedTimer playbackClock_,liveClock_;
    QProcess process_;
    QProcess suggestionProcess_;
    QString suggestionPython_,suggestionEngineRunning_,suggestionRequestId_;
    QByteArray suggestionOutput_,suggestionErrors_;
    bool suggestionActive_{},suggestionReusable_{};
    QByteArray output_,errors_;
    qint64 playbackStartNs_{};
    qint64 collectionRequestedMs_{};
    int frameRow_{-1},editMode_{};
    int suggestModelConfidence_{15},suggestSamConfidence_{25};
    bool collecting_{},queued_{},dirty_{},loading_{},terminal_{},closing_{},rangeRecovery_{};
};
}
