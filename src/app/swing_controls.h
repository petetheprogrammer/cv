#pragma once
#include <QWidget>
#include <QJsonObject>
#include <QElapsedTimer>
#include <array>
#include <functional>

class QSettings;
class QPushButton;
class QSpinBox;
class QComboBox;
class QCheckBox;
class QLabel;

namespace apollo::app {
class SwingControls final : public QWidget {
public:
    explicit SwingControls(QSettings& settings, QWidget* parent = nullptr, const QString& bundleRoot = {});
    QJsonObject settings() const;
    void setRemotePlay(bool remote);
    void setConsole(bool xbox);
    bool enabled() const;
    bool outputAvailable() const;
    void setOutputEnabled(bool enabled);
    QString statusText() const;
    quint32 revision() const { return revision_; }
    void disarm();
    void lockMenu() { finishEdit(); disarm(); }
    bool acceptsModel(const QString& path) const { return validateModel(path); }
    bool selectModel(const QString& path);
    bool selectManagedModel(const QString& path,const QJsonObject& calibrations);
    void useManagedModels(){managedModels_=true;updateAvailability();}
    bool selectCamera(const QString& camera);
    bool selectContactCalibration(const QString& path);
    void setAvailability(bool running, bool available, const QString& reason);
    void setExecutionAvailability(bool available,const QString& reason);
    void setStatus(const QString& text);
    void setRuntimeStatus(const QString& text);
    int editBox() const { return editBox_; }
    // Normalized controller axes [-1, 1]. Positive Y is downward.
    void adjustFromController(float lx, float ly, float rx, float ry, double dtSeconds);
    // Fresh physical input, also while output is off. D-pad release arms one
    // R2+Left toggle; startup/disconnect/unavailable presses do not queue.
    void toggleFromController(bool r2Held, bool leftHeld, bool fresh);
    // R2+Right follows Adjust pitching box / Done, including save and disarm.
    void togglePitchBoxFromController(bool r2Held, bool rightHeld, bool fresh);
    // Cancel an old scheduled swing before publishing revised live settings.
    // The user's enabled checkbox remains checked through a live adjustment.
    std::function<void()> onLiveSettingsChanged;
    std::function<void()> onSettingsChanged;
    std::function<void(bool)> onEnabledChanged;
private:
    using Box = std::array<double, 4>;
    void changed(bool reset = false);
    void persist();
    void advanceRevision();
    void beginEdit(int box);
    void finishEdit();
    void updateAvailability();
    void updateBoxSummary();
    void updateContactControls();
    void updateConsoleLabels();
    QString calibrationRoot() const;
    QString cameraRoot() const;
    void restoreCamera();
    void restoreModel();
    void restoreContactCalibration();
    void persistContactCalibration();
    bool loadContactCalibration(const QString& path, bool allowButtonBaseline = false);
    bool hasContactCalibration() const;
    QString contactModelKey() const;
    void flushBoxUpdate();
    bool validateModel(const QString& path, QString* onnx = nullptr) const;
    Box loadBox(const QString& key, const Box& fallback) const;
    void restoreBoxes();

    QSettings& store_;
    QString modelPath_;
    QJsonObject managedCalibrations_;
    bool managedModels_{};
    QPushButton *editPitch_{}, *editZone_{}, *done_{};
    QSpinBox *timing_{}, *lead_{}, *pulse_{}, *cooldown_{}, *lateGrace_{};
    int pciXRange_{85}, pciYRange_{86};
    QSpinBox *pciLead_{}, *pciSmoothing_{}, *pciCaptureDelay_{};
    QSpinBox *pciXOffset_{}, *pciYOffset_{};
    QComboBox *button_{}, *pciMode_{}, *difficulty_{}, *camera_{};
    QString cameraId_{"retro"};
    QString bundleRoot_;
    QString difficultyId_{"all-star"};
    QString console_{"playstation"};
    bool remotePlay_{};
    QCheckBox *enable_{}, *strikesOnly_{}, *pitchWindow_{}, *focusDetection_{};
    QCheckBox *pciEnabled_{}, *pciInvertY_{}, *pciSquaredResponse_{};
    QCheckBox *autoZone_{};
    QSpinBox* contactTiming_{};
    QString contactProfile_, contactKey_;
    int contactSourceButton_{}, contactTargetButton_{};
    QLabel *status_{}, *boxSummary_{}, *editHelp_{};
    Box pitchBox_{.46, .30, .08, .10};
    Box zoneBox_{.40, .52, .20, .32};
    QString onnxPath_, availabilityReason_;
    bool executionAvailable_{true};
    QString executionReason_;
    quint32 revision_{1};
    bool running_{}, transportAvailable_{}, available_{}, modelValid_{}, pendingBoxUpdate_{};
    int editBox_{};
    bool initializing_{true};
    bool shortcutReleased_{};
    bool pitchShortcutReleased_{};
    QElapsedTimer boxUpdateTimer_;
};
} // namespace apollo::app
