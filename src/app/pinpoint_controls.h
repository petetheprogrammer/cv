#pragma once
#include "app/vision_start.h"
#include "cv/worker_host.h"
#include "licensing/account_client.h"
#include "output/bridge.h"
#include <QWidget>
#include <QProcess>
#include <QSettings>
#include <QTimer>
class QLabel;class QPushButton;class QDoubleSpinBox;class QSpinBox;
namespace apollo::app {
struct PitchCapture {QString python,reader,device;int width{1920},height{1080},fps{60},deviceIndex{-1};};
// One exclusive, licensed output owner; opening never arms or programs hardware.
class PinpointControls final:public QWidget {
public:
    PinpointControls(const QString&,licensing::AccountClient&,output::Bridge&,QWidget* parent=nullptr);
    ~PinpointControls() override;
    void openPractice();
    void leavePractice();
    bool ownsCapture()const{return owns_||reader_.state()!=QProcess::NotRunning;}
    void disarm(const QString& reason);
    bool ownsOutput()const{return owns_;}
    bool preparingTitan()const{return preparing_;}
    std::function<void()> takeOutput,returnOutput,cancelSetup;
    std::function<VisionPreparation()> prepareTitan;
    std::function<PitchCapture()> captureSetup;
    std::function<bool()> captureAvailable;
    // Display only. Observations are authorized before forwarding their JPEG;
    // the main Live view does not own capture or controller output.
    std::function<void(const QByteArray&,quint64)> onPreview;
    std::function<void()> onPreviewStopped;
private:
    void start();void tick();void read();void startReader();
    bool send(const practice::PitchStep&);
    std::optional<titan::ActiveScriptMetadata> receiver()const;
    licensing::AccountClient& account_;output::Bridge& bridge_;
    QSettings settings_;QTimer timer_;QProcess reader_;QByteArray buffer_;
    QString reports_;PitchCapture capture_;
    QLabel *status_{},*captureStatus_{},*lastAttempt_{};
    QPushButton* start_{};QDoubleSpinBox* drawing_{};QSpinBox* release_{};
    bool owns_{},preparing_{},running_{},haveFrame_{};quint64 prepareAt_{},readerAt_{},nextPrepare_{};
};
}
