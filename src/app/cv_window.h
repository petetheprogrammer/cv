#pragma once
#include "cv/capture_devices.h"
#include "cv/worker_host.h"
#include "app/vision_start.h"
#include <QWidget>
#include <QImage>
#include <QJsonArray>
#include <QList>
#include <QTimer>
#include <future>
#include <memory>

class QComboBox;
class QCheckBox;
class QGroupBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QScrollArea;
class QSettings;
class QSpinBox;
class QDialog;
class QDockWidget;
class QTabWidget;

namespace apollo::app {
class AimControls;
class FishingControls;
class RobloxPanel;
class SwingControls;
class CvPreviewDecoder;
class CvWindow final : public QWidget {
public:
    explicit CvWindow(QString dataDirectory, QWidget* parent = nullptr,
                      std::function<cv::CaptureDevices()> sourceDiscovery = cv::enumerateCaptureDevices,
                      std::function<cv::WorkerConfig()> captureRuntime = {});
    ~CvWindow() override;
    cv::WorkerHost& workerHost() { return host_; }
    AimControls& aimControls() { return *aimControls_; }
    FishingControls& fishingControls() { return *fishingControls_; }
    RobloxPanel& robloxPanel() { return *robloxPanel_; }
    SwingControls& swingControls() { return *swingControls_; }
    bool isAimScript() const;
    bool isFishingScript() const;
    bool isSwingScript() const;
    bool isMeterScript() const;
    QString paidProduct() const;
    std::function<bool(const QString&)> productMenuAccessValid;
    std::function<void(const QString&)> onProductMenuRequested;
    std::function<void(const QString&,const QJsonObject&)> onPaidSettings;
    void completeProductMenuRequest(const QString& product);
    void lockProductMenu(const QString& product);
    int meterTimingMs() const;
    bool applyNetworkMeterTimingMs(int timingMs);
    void setRemotePlay(bool remote);
    QString meterCalibrationContext() const;
    void selectScript(const QString& path, bool keepSwingMenuOpen = false);
    QString selectedScriptPath() const;
    QString supportCaptureName() const{return requestedDeviceName_;}
    QString supportPython() const{return findPython();}
    cv::WorkerConfig pitchingCaptureRuntime() const;
    QString pitchingCaptureName() const;
    void setPitchingControls(QWidget*,std::function<void(bool)>);
    void showPitchingControls();
    // Display the existing exclusive pitching reader in the normal Live view.
    void showPitchingPreview(const QByteArray& jpeg,quint64 capturedNs);
    void clearPitchingPreview();
    bool selectDetectionModel(const QString& path);
    bool selectSwingModel(const QString& path);
    bool installManagedModel(const QString& product,const QString& path,const QJsonObject& calibrations);
    void useManagedModels();
    bool preparingVision() const { return preparingVision_ || !requestedVisionScript_.isEmpty(); }
    std::function<QString()> visionStartBlockReason;
    std::function<QString()> captureStartBlockReason;
    // UI permission only. No callback means deny; it is never execution authority.
    std::function<bool()> swingMenuAccessValid;
    std::function<void()> onSwingMenuRequested;
    void completeSwingMenuRequest();
    void startSwingVision();
    void setNativeSwingZone(const QJsonArray& box);
    void lockSwingMenu();
    std::function<VisionPreparation(const QString&)> prepareVisionStart;
    // Display-only readiness after vision loads; never grants output access.
    std::function<VisionPreparation()> outputPreparation;
    // May wait for a real lease; WorkerHost still checks execution permission
    // independently before loading any paid script.
    std::function<VisionPreparation(const QString&)> authorizeVisionStart;
    std::function<void(const QString&)> selectVisionProduct;
    std::function<void()> onCancelVisionStart;
    std::function<void()> onBeginVisionStart;
    // These remain child widgets for standalone use; the workspace docks them
    // separately without creating another worker or changing its lifecycle.
    QWidget* videoPanel() const { return videoPanel_; }
    void followPreviewDock(QDockWidget* dock);
    QWidget* capturePanel() const { return capturePanel_; }
    // Closing the dock or the app stops vision; changing tabs or hiding a
    // covered panel leaves its capture worker running.
    void stopForClose();
    void stopForPitching();
    void stopForAuthorizationLoss();
    bool titanFeedbackEnabled() const;
    void setTitanFeedbackAvailable(bool available, const QString& reason = {});
    void setTitanFeedbackStatus(const QString& text);
    void setControllerInput(const cv::ControllerInput& input);
    bool hasCurrentControllerPress(const cv::FrameResult& frame) const;
    std::function<void(bool)> onFeedbackEnabledChanged;
    // Latest valid result, never a request to write Titan USB. Root must attach
    // a separately verified output carrier before advertising transmission.
    std::function<void(const cv::FrameResult&)> onFrame;

protected:
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    void closeEvent(QCloseEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    bool eventFilter(QObject* object, QEvent* event) override;

private:
    QJsonArray nativeSwingZone_;
    void refreshSources(bool startAfterDiscovery = false);
    void pollDiscovery();
    void startWorker();
    void requestVisionStart(const QString& path);
    void advanceVisionRequest();
    void failVisionStart(const QString& detail);
    void startVision(bool prepared = false);
    void advanceVisionStart();
    QString visionStartError() const;
    void cancelVisionStart();
    void showScriptSettings(bool selectDefaultTab = false);
    void requestSwingMenu();
    void changeCaptureMode();
    void advanceCaptureRestart();
    void cancelCaptureRestart();
    void stopCaptureAndVision(bool closeMenus);
    void refreshStatus();
    void submitPreview(const cv::FrameResult& frame);
    void presentPreview();
    void updatePreview();
    void advanceScriptSwitch();
    bool selectModelForScript(const QString& path, bool swing);
    void applyScriptSelection(const QString& path);
    void updateFeedbackLabel();
    void syncMeterBackend();
    void applyLiveMeterSettings();
    void applyLiveAimSettings();
    void applyLiveFishingSettings();
    void applyLiveSwingSettings();
    QString findResource(const QString& installed, const QString& source) const;
    QString findPython() const;
    cv::WorkerHost host_;
    QTimer timer_;
    std::unique_ptr<CvPreviewDecoder> previewDecoder_;
    QTimer meterSettingsTimer_;
    QTimer aimSettingsTimer_;
    QTimer captureModeTimer_;
    QTimer visionStartTimer_;
    bool preparingVision_{};
    QString requestedVisionScript_;
    qint64 visionRequestedAt_{};
    bool requestedCapture_{};
    QString visionPreparationDetail_;
    int startupPercent_{};
    qint64 aimReadyUntilMs_{};
    std::optional<cv::WorkerConfig> captureRestartConfig_;
    bool resumeVisionAfterCapture_{};
    std::function<cv::CaptureDevices()> sourceDiscovery_;
    std::function<cv::WorkerConfig()> captureRuntime_;
    std::future<cv::CaptureDevices> discovery_;
    std::unique_ptr<QSettings> settings_;
    QComboBox* sources_{};
    QLineEdit* script_{};
    QLabel* selectedScript_{};
    QLabel* titanStartupNote_{};
    QList<QWidget*> startupPanels_;
    QList<QPushButton*> builtInScripts_;
    QString pendingScript_;
    QString pendingModel_;
    bool resumeVisionAfterScript_{};
    QPushButton *choose_{}, *refresh_{}, *start_{}, *stop_{};
    QPushButton *startCapture_{}, *stopCapture_{};
    QPushButton *settingsStart_{}, *settingsStop_{};
    QDialog* settingsDialog_{};
    QDialog* swingSettingsDialog_{};
    RobloxPanel* robloxPanel_{};
    QTabWidget* swingModeTabs_{};
    std::function<void(bool)> onPitchingMode_;
    bool requestPitchingTab_{};
    bool swingMenuRequested_{};
    QLabel* genericSettingsNote_{};
    QLabel *status_{}, *metrics_{}, *feedback_{}, *runtime_{};
    QLabel* preview_{};
    QWidget* previewViewport_{};
    QWidget* swingOutputBar_{};
    QLabel* swingOutputStatus_{};
    QPushButton* swingOutputToggle_{};
    QComboBox* previewMode_{};
    QPlainTextEdit *scriptSettings_{}, *diagnostics_{};
    QString lastDiagnostics_;
    QGroupBox* advanced_{};
    QScrollArea* advancedScroll_{};
    QComboBox *resolution_{}, *fps_{};
    QWidget* meterControls_{};
    AimControls* aimControls_{};
    FishingControls* fishingControls_{};
    SwingControls* swingControls_{};
    QScrollArea* aimScroll_{};
    QWidget *videoPanel_{}, *capturePanel_{};
    QSpinBox* meterDelay_{};
    QSpinBox* meterReleasePercent_{};
    QComboBox* meterTarget_{};
    QComboBox* meterBackend_{};
    QCheckBox* feedbackEnabled_{};
    QImage previewImage_;
    quint64 previewCapturedMs_{};
    quint64 previewRequestedSequence_{};
    bool pitchingPreview_{};
    QString requestedDevicePath_;
    QString requestedDeviceName_;
    QString localError_;
    QString feedbackUnavailableReason_;
    QString feedbackStatus_;
    int requestedDeviceIndex_{-1};
    bool startAfterDiscovery_{};
    bool closing_{};
    bool feedbackAvailable_{};
    bool meterSettingsValid_{true};
    bool remotePlay_{};
    cv::ControllerInput controllerInput_;
};
}
