#pragma once
#include "app/vision_start.h"
#include "cv/worker_host.h"
#include "licensing/account_client.h"
#include "output/bridge.h"
#include <QDialog>
#include <QSettings>
#include <QTimer>
#include <deque>
class QLabel;class QPushButton;class QCheckBox;class QSpinBox;class QSlider;
namespace apollo::app {
class PinpointCanvas;
// One exclusive output mode. This dialog never starts capture, sends a pitch,
// programs hardware, or arms itself merely because the app was launched.
class PinpointControls final:public QDialog {
public:
    PinpointControls(const QString& directory,licensing::AccountClient&,output::Bridge&,QWidget* parent=nullptr);
    void openPractice();
    void offerFrame(const cv::FrameResult&);
    void disarm(const QString& reason);
    bool ownsOutput()const{return owns_;}
    std::function<void()> takeOutput,returnOutput,cancelSetup;
    std::function<VisionPreparation()> prepareTitan;
protected:
    void done(int)override;
private:
    void tick();void saveCue();void configure();bool send(const mlb::PinpointOutput&);
    licensing::AccountClient& account_;
    output::Bridge& bridge_;
    QSettings settings_;QTimer timer_;
    PinpointCanvas* canvas_{};QLabel* status_{};QLabel* saved_{};
    QCheckBox* arm_{};QPushButton* pitch_{};QPushButton* freeze_{};QSlider* history_{};
    QSpinBox *gesture_{},*hold_{},*release_{},*timeout_{};
    QJsonObject profile_;bool owns_{},preparing_{},frozen_{},uiTrigger_{};
    quint64 previewSequence_{};qint64 nextPrepare_{};
    QImage lastImage_;std::uint64_t lastImageNs_{};
    std::deque<QByteArray> frames_;
    std::optional<titan::ActiveScriptMetadata> receiver()const;
};
}
