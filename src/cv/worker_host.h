#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QObject>
#include <QProcess>
#include <QTimer>
#include <functional>
#include <memory>
#include <optional>
#include "cv/frame_rate.h"

namespace apollo::cv {

enum class WorkerState { Stopped, Starting, Running, Stopping, Fault };
enum class ExecutionKind { CustomPython, ProtectedPackage };

struct WorkerConfig {
    QString pythonExecutable;
    QString workerPath;
    QString apiPath;
    QString scriptPath;
    int deviceIndex{-1};
    QJsonObject settings;
    int width{1920};
    int height{1080};
    int fps{60};
    ExecutionKind executionKind{ExecutionKind::CustomPython};
};

// Physical input supplied by the native Titan monitor. Times use QPC, never
// the display clock or the time at which the GUI happens to read a snapshot.
struct ControllerInput {
    quint64 receivedNs{};
    quint64 pressNs{};
    quint64 pressGeneration{};
    bool connected{};
    bool squareHeld{};
    bool operator==(const ControllerInput&) const = default;
};

struct FrameControllerInput : ControllerInput {
    quint64 sequence{};
    bool fresh{};
};

struct FrameResult {
    quint64 sequence{};
    quint64 capturedMs{};
    // System-wide QPC nanoseconds at driver return. Zero denotes a legacy
    // worker without precise source timing, never permission for output.
    quint64 capturedNs{};
    quint64 completedMs{};
    double processingMs{};
    int width{};
    int height{};
    QByteArray previewJpeg;
    // Preview is independently throttled and may originate from an earlier
    // result in the same IPC drain. Never label it with the latest frame's age.
    quint64 previewCapturedMs{};
    quint64 previewSequence{};
    QByteArray feedback;
    // Absent on older workers; such frames remain usable for preview only.
    std::optional<FrameControllerInput> controller;
};

struct WorkerStatus {
    WorkerState state{WorkerState::Stopped};
    QString detail{"Choose a source and click Start capture."};
    QString pythonVersion;
    QString opencvVersion;
    QString standardError;
    quint64 acceptedFrames{};
    quint64 droppedFrames{};
    double resultHz{};
    bool fresh{};
    qint64 processId{};
    quint32 settingsRequestedRevision{};
    quint32 settingsAppliedRevision{};
    QString settingsError;
    bool visionRunning{};
    bool visionPending{};
    quint32 visionRevision{};
    QString visionError;
    quint64 controllerSentSequence{};
};

// Runs trusted, explicitly selected local scripts out of process. The Windows
// Job bounds memory and lifetime; it does not restrict a script's file/network access.
class WorkerHost final : public QObject {
public:
    explicit WorkerHost(QObject* parent = nullptr);
    ~WorkerHost() override;
    bool start(const WorkerConfig& config);
    // Revisioned update without a worker/session restart. status() separates
    // the requested revision from the latest acknowledged revision.
    bool updateSettings(const QJsonObject& settings);
    // Display demand survives worker restarts. Older workers keep their
    // original cadence and never receive an unsupported command.
    void setPreviewEnabled(bool enabled);
    bool setPitchCapture(const QJsonObject& settings);
    // Empty path stops vision while keeping the existing capture device open.
    bool setVision(const QString& scriptPath, const QJsonObject& settings = {}, ExecutionKind kind = ExecutionKind::CustomPython);
    // Keeps only the newest pending state under pipe backpressure. It has an
    // independent sequence and never resets the worker or settings revisions.
    bool updateControllerInput(const ControllerInput& input);
    void stop();
    WorkerState state() const { return status_.state; }
    WorkerStatus status() const;
    WorkerConfig configuration() const { return config_; }
    FrameResult latest() const;
    std::function<void()> onStatusChanged;
    std::function<void(const FrameResult&)> onFrame;
    // GUI-thread authorization snapshot. Must not perform network IO.
    std::function<QString(const QString&)> authorizeScript;
    std::function<void(const QString&)> onScriptChanged;
    using ModelKeyDone=std::function<void(QByteArray,QString)>;
    std::function<void(const QJsonObject&,ModelKeyDone)> requestModelKey;

    // 3 MiB JPEG expands to 4 MiB base64; retain room for frame metadata.
    static constexpr qsizetype maximumPreviewBytes = 3 * 1024 * 1024;
    static constexpr qsizetype maximumMessageBytes = 4 * 1024 * 1024 + 65536;
    static constexpr quint64 maximumFrameAgeMs = 250;
    static constexpr quint64 staleAfterMs = 1000;
    static constexpr quint64 maximumControllerAgeNs = 75'000'000;
    static quint64 monotonicMs();
    static quint64 monotonicNs();

private:
    struct ProcessJob;
    void readOutput();
    bool acceptMessage(QByteArray message);
    void fail(const QString& detail);
    void setState(WorkerState state, const QString& detail);
    void clearLatest();
    void killWorker();
    void flushControllerInput();
    void flushPreviewControl();
    QProcess process_;
    QTimer deadline_;
    QTimer freshness_;
    WorkerConfig config_;
    WorkerStatus status_;
    FrameResult latest_;
    QByteArray incoming_;
    QByteArray standardError_;
    std::unique_ptr<ProcessJob> job_;
    FrameRate resultRate_;
    quint64 lastSequence_{};
    quint64 lastCapturedNs_{};
    quint64 liveSinceMs_{};
    quint64 lastFreshnessCheckMs_{};
    quint64 visionRequestedMs_{};
    bool reading_{};
    bool readScheduled_{};
    bool pendingFrame_{};
    bool previewEnabled_{true};
    bool sentPreviewEnabled_{true};
    bool supportsPreviewControl_{};
    std::optional<ControllerInput> pendingController_;
    std::optional<ControllerInput> sentController_;
    quint64 controllerGeneration_{};
    quint64 controllerReceivedNs_{};
    quint64 modelSession_{};
    quint64 pendingModelRequest_{};
};
}
