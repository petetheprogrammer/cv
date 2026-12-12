#include "worker_host.h"
#include "python_module.h"
#include <QPointer>
#include <QRegularExpression>

#include <QBuffer>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonParseError>
#include <QProcessEnvironment>
#include <QtEndian>
#include <cmath>
#include <chrono>
#include <limits>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace apollo::cv {
namespace {
bool integer(const QJsonValue& value, quint64& result, quint64 maximum = 9007199254740991ULL) {
    if (!value.isDouble()) return false;
    const double number = value.toDouble();
    if (!std::isfinite(number) || number < 0 || number > static_cast<double>(maximum) || std::floor(number) != number) return false;
    result = static_cast<quint64>(number);
    return true;
}
bool preciseTimestamp(const QJsonValue& value, quint64& result) {
    // Nanosecond uptime exceeds the double exact-integer range after 104 days.
    // Qt 6 retains JSON int64 values; never round-trip them through toDouble().
    if (!value.isDouble()) return false;
    const auto number = value.toInteger(-1);
    if (number < 0) return false;
    result = static_cast<quint64>(number);
    return true;
}
bool isHex(const QString& text) {
    if (text.size() > 510 || text.size() % 2) return false;
    for (const auto c : text) {
        const auto v = c.unicode();
        if (!((v >= '0' && v <= '9') || (v >= 'a' && v <= 'f') || (v >= 'A' && v <= 'F'))) return false;
    }
    return true;
}
bool boundedJson(const QJsonValue& value, unsigned depth, unsigned& nodes) {
    if (++nodes > 4096 || depth > 12) return false;
    if (value.isObject()) {
        const auto object=value.toObject();
        for (auto iterator=object.begin(); iterator!=object.end(); ++iterator)
            if (iterator.key().size()>512 || !boundedJson(iterator.value(),depth+1,nodes)) return false;
    } else if (value.isArray()) {
        for (const auto& item:value.toArray()) if (!boundedJson(item,depth+1,nodes)) return false;
    } else if (value.isString() && value.toString().size()>8192) return false;
    else if (value.isDouble() && !std::isfinite(value.toDouble())) return false;
    return true;
}
bool boundedCommand(const QJsonObject& command) {
    unsigned nodes{};
    return boundedJson(command,0,nodes) && QJsonDocument(command).toJson(QJsonDocument::Compact).size()+1<=65536;
}
bool validControllerInput(const ControllerInput& input, quint64 nowNs) {
    constexpr quint64 maximumCounter=9007199254740991ULL;
    constexpr quint64 maximumTimestamp=static_cast<quint64>(std::numeric_limits<qint64>::max());
    if (input.pressGeneration>maximumCounter || input.receivedNs>maximumTimestamp || input.pressNs>maximumTimestamp) return false;
    if (input.pressNs && !input.pressGeneration) return false;
    if (!input.connected) return !input.squareHeld && !input.receivedNs && !input.pressNs;
    return nowNs && input.receivedNs && input.pressNs<=input.receivedNs &&
        (input.receivedNs<=nowNs || input.receivedNs-nowNs<=1'000'000) &&
        (!input.squareHeld || (input.pressGeneration && input.pressNs));
}
void expireControllerInput(ControllerInput& input, quint64 nowNs) {
    if (input.connected && (!nowNs || (nowNs>=input.receivedNs && nowNs-input.receivedNs>=WorkerHost::maximumControllerAgeNs))) {
        input.connected=false; input.squareHeld=false; input.receivedNs=input.pressNs=0;
    }
}
}

struct WorkerHost::ProcessJob {
#ifdef _WIN32
    HANDLE handle{};
    STARTUPINFOEXW startup{};
    std::vector<unsigned char> attributes;
    bool initialized{};

    bool prepare(QProcess& process) {
        handle = CreateJobObjectW(nullptr, nullptr);
        if (!handle) return false;
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_JOB_MEMORY;
        limits.JobMemoryLimit = static_cast<SIZE_T>(4ULL * 1024 * 1024 * 1024);
        if (!SetInformationJobObject(handle, JobObjectExtendedLimitInformation, &limits, sizeof(limits))) return false;
        SIZE_T bytes{};
        InitializeProcThreadAttributeList(nullptr, 1, 0, &bytes);
        attributes.resize(bytes);
        startup.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attributes.data());
        if (!InitializeProcThreadAttributeList(startup.lpAttributeList, 1, 0, &bytes)) return false;
        initialized = true;
        // Atomically assign at creation, including the Python venv launcher's
        // descendants. Assigning only after QProcess::started has a child race.
        if (!UpdateProcThreadAttribute(startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_JOB_LIST,
                                       &handle, sizeof(handle), nullptr, nullptr)) return false;
        process.setCreateProcessArgumentsModifier([this](QProcess::CreateProcessArguments* args) {
            startup.StartupInfo = *args->startupInfo;
            startup.StartupInfo.cb = sizeof(startup);
            args->startupInfo = &startup.StartupInfo;
            args->flags |= EXTENDED_STARTUPINFO_PRESENT | CREATE_NO_WINDOW;
        });
        return true;
    }
    ~ProcessJob() {
        if (initialized) DeleteProcThreadAttributeList(startup.lpAttributeList);
        if (handle) CloseHandle(handle);
    }
#else
    bool prepare(QProcess&) { return true; }
#endif
};

quint64 WorkerHost::monotonicMs() {
#ifdef _WIN32
    return GetTickCount64();
#else
    return static_cast<quint64>(QElapsedTimer::clockType() == QElapsedTimer::MonotonicClock
        ? std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count() : 0);
#endif
}

quint64 WorkerHost::monotonicNs() {
#ifdef _WIN32
    // Python 3.11+ perf_counter_ns uses the same system-wide QPC epoch.
    // Convert quotient and remainder separately to preserve integer precision
    // and avoid multiplying the entire uptime counter by one billion.
    static const quint64 frequency = [] {
        LARGE_INTEGER value{};
        if (!QueryPerformanceFrequency(&value) || value.QuadPart <= 0 ||
            value.QuadPart > std::numeric_limits<qint64>::max() / 1000000000LL)
            return quint64{0};
        return static_cast<quint64>(value.QuadPart);
    }();
    LARGE_INTEGER value{};
    if (!frequency || !QueryPerformanceCounter(&value) || value.QuadPart < 0) return 0;
    const auto ticks = static_cast<quint64>(value.QuadPart);
    const auto seconds = ticks / frequency;
    constexpr auto maximum = static_cast<quint64>(std::numeric_limits<qint64>::max());
    if (seconds > maximum / 1000000000ULL) return 0;
    const auto whole = seconds * 1000000000ULL;
    const auto fraction = (ticks % frequency) * 1000000000ULL / frequency;
    return fraction <= maximum - whole ? whole + fraction : 0;
#else
    return static_cast<quint64>(std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
#endif
}

WorkerHost::WorkerHost(QObject* parent) : QObject(parent) {
    deadline_.setSingleShot(true);
    freshness_.setInterval(100);
    connect(&process_, &QProcess::started, this, [this] {
        if (status_.state != WorkerState::Starting) { killWorker(); return; }
        const QJsonObject command{{"version", 1}, {"command", "start"}, {"deviceIndex", config_.deviceIndex},
            {"scriptPath", config_.scriptPath}, {"settings", config_.settings},
            {"width", config_.width}, {"height", config_.height}, {"fps", config_.fps}};
        const auto bytes = QJsonDocument(command).toJson(QJsonDocument::Compact) + '\n';
        if (process_.write(bytes) != bytes.size()) fail("Could not configure the Python worker.");
        status_.processId = process_.processId();
    });
    connect(&process_, &QProcess::readyReadStandardOutput, this, &WorkerHost::readOutput);
    connect(&process_, &QProcess::bytesWritten, this, [this](qint64) {
        flushControllerInput();
        flushPreviewControl();
    });
    connect(&process_, &QProcess::readyReadStandardError, this, [this] {
        // Drain bounded chunks and retain only the final 8 KiB of diagnostics.
        process_.setReadChannel(QProcess::StandardError);
        qsizetype consumed{};
        while (process_.bytesAvailable() && consumed < 256 * 1024) {
            const auto chunk = process_.read(65536);
            consumed += chunk.size(); standardError_ += chunk.right(8192);
            if (standardError_.size() > 8192) standardError_ = standardError_.right(8192);
        }
        const bool exceeded = process_.bytesAvailable() > 0;
        process_.setReadChannel(QProcess::StandardOutput);
        // Decode the retained tail once per drain. Frame and UI status reads
        // can then share it without re-decoding up to 8 KiB on every call.
        status_.standardError = QString::fromUtf8(standardError_);
        if (exceeded) fail("Python diagnostic output exceeded its drain limit. Reduce script logging.");
    });
    connect(&process_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (status_.state == WorkerState::Stopping || status_.state == WorkerState::Fault) return;
        if (error == QProcess::FailedToStart) fail("Could not start Apollo Python: " + process_.errorString());
        else if (error == QProcess::Crashed) fail("The Python worker exited unexpectedly. " + QString::fromUtf8(standardError_).right(1000));
    });
    connect(&process_, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
        [this](int exitCode, QProcess::ExitStatus exitStatus) {
            deadline_.stop(); freshness_.stop();
            if (status_.state == WorkerState::Starting || status_.state == WorkerState::Running) readOutput();
            clearLatest(); job_.reset(); status_.processId = 0;
            if (status_.state == WorkerState::Stopping) setState(WorkerState::Stopped, "Computer vision stopped.");
            else if (status_.state != WorkerState::Fault)
                fail(QString("Python worker stopped unexpectedly (%1, %2). %3")
                    .arg(exitCode).arg(exitStatus == QProcess::CrashExit ? "crash" : "exit")
                    .arg(QString::fromUtf8(standardError_).right(1000)));
        });
    connect(&deadline_, &QTimer::timeout, this, [this] {
        if (status_.state == WorkerState::Stopping) { killWorker(); return; }
        fail("Python did not open the capture source within 60 seconds. Check the source and script dependencies.");
    });
    connect(&freshness_, &QTimer::timeout, this, [this] {
        if (status_.state != WorkerState::Running) return;
        const auto now=monotonicMs();
        const bool delayed=lastFreshnessCheckMs_ && now>lastFreshnessCheckMs_+250;
        lastFreshnessCheckMs_=now;
        // Releasing a Windows USB handle can delay the GUI thread. Let queued
        // pipe reads drain for one timer interval before declaring the worker
        // dead. Result/feedback freshness still expires normally at 250 ms.
        if(delayed)return;
        const auto baseline = std::max(latest_.capturedMs, liveSinceMs_);
        if (status_.visionPending && now < visionRequestedMs_ + 60000) return;
        if (now > baseline + staleAfterMs)
            fail("No fresh vision result for one second. The script was stopped; start again after checking the source.");
    });
}

WorkerHost::~WorkerHost() {
    onFrame = {}; onStatusChanged = {};
    process_.disconnect(this);
    killWorker();
}

bool WorkerHost::start(const WorkerConfig& config) {
    if(config.executionKind!=ExecutionKind::CustomPython){fail("Commercial packages require the protected native executor; Python fallback is forbidden.");return false;}
    if (!config.scriptPath.isEmpty() && authorizeScript) {
        const auto reason=authorizeScript(config.scriptPath);if(!reason.isEmpty()){fail(reason);return false;}
    }
    if (process_.state() != QProcess::NotRunning || status_.state == WorkerState::Starting || status_.state == WorkerState::Stopping) return false;
    const bool embeddedWorker=!embeddedPythonModule(config.workerPath).path.isEmpty();
    if (!QFileInfo(pythonExecutableForModule(config.workerPath,config.pythonExecutable)).isFile() || (!embeddedWorker && !QFileInfo(config.workerPath).isFile()) || (!embeddedWorker && !QFileInfo(config.apiPath).isDir())) {
        fail("Apollo Python is not installed. Run tools/setup-cv.ps1 from the Apollo folder."); return false;
    }
    if (!config.scriptPath.isEmpty() && !pythonModuleFile(config.scriptPath)) {
        fail("Choose an existing Apollo Python script or compiled module."); return false;
    }
    if (config.deviceIndex < 0 || config.deviceIndex > 31 || config.width < 16 || config.width > 3840 ||
        config.height < 16 || config.height > 2160 || config.fps < 1 || config.fps > 240) {
        fail("The capture source or requested format is invalid."); return false;
    }
    if (QJsonDocument(config.settings).toJson(QJsonDocument::Compact).size() > 48 * 1024 || config.scriptPath.size() > 32767) {
        fail("Script settings are too large (48 KiB maximum)."); return false;
    }
    ++modelSession_; pendingModelRequest_=0;
    config_ = config;
    config_.scriptPath = config.scriptPath.isEmpty() ? QString{} : QFileInfo(config.scriptPath).absoluteFilePath();
    if(onScriptChanged)onScriptChanged(config_.scriptPath);
    const QJsonObject startCommand{{"version", 1}, {"command", "start"}, {"deviceIndex", config_.deviceIndex},
        {"scriptPath", config_.scriptPath}, {"settings", config_.settings},
        {"width", config_.width}, {"height", config_.height}, {"fps", config_.fps}};
    if (!boundedCommand(startCommand)) {
        fail("The Python start command exceeds its size or structure limits."); return false;
    }
    status_ = {}; latest_ = {}; incoming_.clear(); standardError_.clear();
    pendingController_.reset(); sentController_.reset(); controllerGeneration_=controllerReceivedNs_=0;
    resultRate_.reset();
    lastSequence_ = lastCapturedNs_ = liveSinceMs_ = lastFreshnessCheckMs_ = 0; pendingFrame_ = false;
    job_ = std::make_unique<ProcessJob>();
    if (!job_->prepare(process_)) { fail("Could not create the bounded Python process job."); return false; }
    auto environment = QProcessEnvironment::systemEnvironment();
    environment.remove("PYTHONHOME"); environment.remove("PYTHONPATH");
    environment.insert("PYTHONNOUSERSITE", "1");
    environment.insert("PYTHONUNBUFFERED", "1");
    // Old workers ignore this and continue sending JSON/base64. Keep the
    // version 1 start command unchanged for their strict field validation.
    environment.insert("APOLLO_CV_PREVIEW_TRANSPORT", "APJ1");
    process_.setProcessEnvironment(environment);
    process_.setWorkingDirectory(embeddedWorker ? QFileInfo(pythonExecutableForModule(config_.workerPath,config_.pythonExecutable)).absolutePath() :
        QFileInfo(config_.scriptPath.isEmpty() ? config_.workerPath : config_.scriptPath).absolutePath());
    process_.setProgram(pythonExecutableForModule(config_.workerPath,config_.pythonExecutable));
    process_.setArguments(QStringList{"-I", "-u"}+pythonEntry(config_.workerPath)+QStringList{"--api-path", config_.apiPath});
    process_.setProcessChannelMode(QProcess::SeparateChannels);
    process_.setReadChannel(QProcess::StandardOutput);
    setState(WorkerState::Starting, "Opening the capture source and loading the script...");
    if (state() != WorkerState::Starting) return false;
    deadline_.start(60000);
    process_.start();
    return true;
}

bool WorkerHost::setVision(const QString& scriptPath, const QJsonObject& settings, ExecutionKind kind) {
    if(kind!=ExecutionKind::CustomPython){status_.visionError="Commercial packages require the protected native executor; Python fallback is forbidden.";if(onStatusChanged)onStatusChanged();return false;}
    if (!scriptPath.isEmpty() && authorizeScript) {
        const auto reason=authorizeScript(scriptPath);if(!reason.isEmpty()){status_.visionError=reason;if(onStatusChanged)onStatusChanged();return false;}
    }
    if (state()!=WorkerState::Running || status_.visionPending || status_.visionRevision>=2147483647U) return false;
    if (!scriptPath.isEmpty() && !pythonModuleFile(scriptPath)) return false;
    const auto path=scriptPath.isEmpty()?QString{}:QFileInfo(scriptPath).absoluteFilePath();
    const auto revision=status_.visionRevision+1;
    const QJsonObject command{{"version",1},{"command","vision"},{"revision",static_cast<qint64>(revision)},
        {"scriptPath",path},{"settings",settings}};
    if (!boundedCommand(command) || process_.bytesToWrite()>65536) return false;
    const auto bytes=QJsonDocument(command).toJson(QJsonDocument::Compact)+'\n';
    if(process_.write(bytes)!=bytes.size()) { fail("Could not change vision state."); return false; }
    status_.visionRevision=revision; status_.visionPending=true; status_.visionRunning=false;
    ++modelSession_; pendingModelRequest_=0;
    status_.visionError.clear(); latest_.feedback.clear(); visionRequestedMs_=monotonicMs();
    config_.settings=settings; config_.scriptPath=path;
    if(onScriptChanged)onScriptChanged(path);
    if(onStatusChanged) onStatusChanged();
    return true;
}

bool WorkerHost::setPitchCapture(const QJsonObject& settings) {
    if(state()!=WorkerState::Running || process_.state()!=QProcess::Running)return false;
    const QJsonObject command{{"version",1},{"command","pitch_capture"},{"settings",settings}};
    if(!boundedCommand(command)||process_.bytesToWrite()>65536)return false;
    const auto bytes=QJsonDocument(command).toJson(QJsonDocument::Compact)+'\n';
    return process_.write(bytes)==bytes.size();
}

bool WorkerHost::updateSettings(const QJsonObject& settings) {
    const auto reject=[this](const QString& error) {
        status_.settingsError=error;
        if (onStatusChanged) onStatusChanged();
        return false;
    };
    if (state()!=WorkerState::Running || process_.state()!=QProcess::Running)
        return reject("Start vision before changing live settings.");
    if (status_.settingsRequestedRevision>=2147483647U)
        return reject("The live settings revision limit was reached. Restart vision to change settings.");
    if (QJsonDocument(settings).toJson(QJsonDocument::Compact).size()>48*1024)
        return reject("Script settings are too large (48 KiB maximum).");
    const auto revision=status_.settingsRequestedRevision+1;
    const QJsonObject command{{"version",1},{"command","settings"},
        {"revision",static_cast<qint64>(revision)},{"settings",settings}};
    if (!boundedCommand(command)) return reject("Live settings exceed their size or structure limits.");
    const auto bytes=QJsonDocument(command).toJson(QJsonDocument::Compact)+'\n';
    if (process_.bytesToWrite()+bytes.size()>65536)
        return reject("The worker is busy receiving settings. Try the timing change again.");
    if (process_.write(bytes)!=bytes.size()) {
        fail("Could not send live settings to the Python worker."); return false;
    }
    status_.settingsRequestedRevision=revision; status_.settingsError.clear(); config_.settings=settings;
    if (onStatusChanged) onStatusChanged();
    return true;
}

void WorkerHost::setPreviewEnabled(bool enabled) {
    previewEnabled_ = enabled;
    flushPreviewControl();
}

void WorkerHost::flushPreviewControl() {
    // Coalesce changes behind pending controller and settings writes.
    if (!supportsPreviewControl_ || previewEnabled_ == sentPreviewEnabled_ ||
        state() != WorkerState::Running || process_.state() != QProcess::Running ||
        process_.bytesToWrite() != 0) return;
    const QJsonObject command{{"version", 1}, {"command", "preview"}, {"enabled", previewEnabled_}};
    const auto bytes = QJsonDocument(command).toJson(QJsonDocument::Compact) + '\n';
    if (process_.write(bytes) != bytes.size()) {
        fail("Could not update the Python preview mode."); return;
    }
    sentPreviewEnabled_ = previewEnabled_;
}

bool WorkerHost::updateControllerInput(const ControllerInput& input) {
    if (state()!=WorkerState::Running || process_.state()!=QProcess::Running ||
        !validControllerInput(input,monotonicNs()) || input.pressGeneration<controllerGeneration_ ||
        (input.connected && input.receivedNs<controllerReceivedNs_)) return false;
    controllerGeneration_=input.pressGeneration;
    if (input.connected) controllerReceivedNs_=input.receivedNs;
    pendingController_=input;
    flushControllerInput();
    return state()==WorkerState::Running;
}

void WorkerHost::flushControllerInput() {
    if (state()!=WorkerState::Running || process_.state()!=QProcess::Running || !pendingController_) return;
    // Settings share this ordered pipe. Leave room for them and keep one
    // replaceable input snapshot outside QProcess if its writes are backed up.
    if (process_.bytesToWrite()>4096) return;
    auto input=*pendingController_;
    expireControllerInput(input,monotonicNs());
    if (sentController_ && *sentController_==input) { pendingController_.reset(); return; }
    if (status_.controllerSentSequence>=9007199254740991ULL) {
        fail("The controller input sequence limit was reached. Restart vision."); return;
    }
    const auto sequence=status_.controllerSentSequence+1;
    const QJsonObject command{{"version",1},{"command","controller"},{"sequence",static_cast<qint64>(sequence)},
        {"receivedNs",static_cast<qint64>(input.receivedNs)},{"pressNs",static_cast<qint64>(input.pressNs)},
        {"pressGeneration",static_cast<qint64>(input.pressGeneration)},
        {"connected",input.connected},{"squareHeld",input.squareHeld}};
    const auto bytes=QJsonDocument(command).toJson(QJsonDocument::Compact)+'\n';
    pendingController_.reset();
    if (process_.write(bytes)!=bytes.size()) { fail("Could not send physical controller input to Python."); return; }
    status_.controllerSentSequence=sequence; sentController_=input;
}

void WorkerHost::stop() {
    ++modelSession_; pendingModelRequest_=0;
    pendingController_.reset(); sentController_.reset();
    deadline_.stop(); freshness_.stop(); clearLatest();
    if (process_.state() == QProcess::NotRunning) {
        job_.reset(); setState(WorkerState::Stopped, "Computer vision stopped."); return;
    }
    setState(WorkerState::Stopping, "Stopping computer vision...");
    process_.write("{\"version\":1,\"command\":\"stop\"}\n");
    deadline_.start(2000);
}

void WorkerHost::killWorker() {
    job_.reset();
    if (process_.state() != QProcess::NotRunning) process_.kill();
}

void WorkerHost::clearLatest() {
    latest_ = {}; pendingFrame_ = false; status_.fresh = false;
    resultRate_.reset(); status_.resultHz = 0;
}

void WorkerHost::setState(WorkerState state, const QString& detail) {
    status_.state = state; status_.detail = detail;
    if (state!=WorkerState::Running) { status_.visionRunning=false; status_.visionPending=false; }
    if (onStatusChanged) onStatusChanged();
}

void WorkerHost::fail(const QString& detail) {
    pendingController_.reset(); sentController_.reset();
    deadline_.stop(); freshness_.stop(); clearLatest(); incoming_.clear();
    status_.state = WorkerState::Fault; status_.detail = detail.left(2000);
    status_.visionRunning=false; status_.visionPending=false;
    killWorker();
    if (onStatusChanged) onStatusChanged();
}

WorkerStatus WorkerHost::status() const {
    auto result = status_;
    result.fresh = result.state == WorkerState::Running && latest_.sequence && monotonicMs() < latest_.capturedMs + maximumFrameAgeMs;
    if (result.fresh && latest_.capturedNs) {
        const auto nowNs = monotonicNs();
        result.fresh = nowNs && (nowNs < latest_.capturedNs || nowNs - latest_.capturedNs < maximumFrameAgeMs * 1000000ULL);
    }
    if (!result.fresh) result.resultHz = 0;
    return result;
}

FrameResult WorkerHost::latest() const {
    auto result = status().fresh ? latest_ : FrameResult{};
    if (monotonicMs() >= result.previewCapturedMs + maximumFrameAgeMs) {
        result.previewJpeg.clear(); result.previewCapturedMs = 0; result.previewSequence = 0;
    }
    if (result.controller && result.controller->fresh) {
        const auto now=monotonicNs();
        if (!now || (now>=result.controller->receivedNs && now-result.controller->receivedNs>=maximumControllerAgeNs)) {
            result.controller->fresh=false; result.controller->squareHeld=false;
        }
    }
    return result;
}

void WorkerHost::readOutput() {
    if (reading_) return;
    reading_ = true; readScheduled_ = false;
    // Larger 1080p messages may span drains; keep each UI turn bounded.
    qsizetype budget = 512 * 1024;
    while (process_.bytesAvailable() > 0 && budget > 0 && (state() == WorkerState::Starting || state() == WorkerState::Running || state() == WorkerState::Stopping)) {
        auto bytes = process_.read(qMin<qsizetype>(65536, budget));
        budget -= bytes.size(); incoming_ += bytes;
        if (incoming_.size() > maximumMessageBytes + 65540) { fail("Python message buffer exceeded its bound."); break; }
        while (incoming_.size() >= 4) {
            const auto length = qFromLittleEndian<quint32>(incoming_.constData());
            if (!length || length > maximumMessageBytes) { fail("Python emitted an invalid message length."); break; }
            if (incoming_.size() < static_cast<qsizetype>(length) + 4) break;
            auto message = incoming_.mid(4, length); incoming_.remove(0, length + 4);
            if (!acceptMessage(std::move(message))) break;
        }
    }
    reading_ = false;
    if (pendingFrame_ && state() == WorkerState::Running) {
        pendingFrame_ = false;
        const auto frame = latest();
        if (onFrame && frame.sequence) onFrame(frame);
    }
    if (process_.bytesAvailable() > 0 && (state() == WorkerState::Starting || state() == WorkerState::Running || state() == WorkerState::Stopping) && !readScheduled_) {
        readScheduled_ = true;
        QTimer::singleShot(0, this, &WorkerHost::readOutput);
    }
}

bool WorkerHost::acceptMessage(QByteArray message) {
    // APJ1 is one length-prefixed frame, never a separate queued image.
    // Keep the large body in its existing allocation and parse only metadata.
    QByteArray jpeg;
    if (message.startsWith("APJ1")) {
        if (message.size() < 8) { fail("Python preview header is incomplete."); return false; }
        const qsizetype metadataSize = qFromLittleEndian<quint32>(message.constData() + 4);
        const auto jpegSize = message.size() - 8 - metadataSize;
        if (!metadataSize || metadataSize > 65536 || jpegSize < 1 || jpegSize > maximumPreviewBytes) {
            fail("Python emitted invalid binary preview lengths."); return false;
        }
        jpeg = std::move(message);
        message = jpeg.mid(8, metadataSize);
        jpeg.remove(0, 8 + metadataSize);
    }
    QJsonParseError error;
    const auto document = QJsonDocument::fromJson(message, &error);
    if (error.error != QJsonParseError::NoError || !document.isObject()) { fail("Python emitted invalid JSON."); return false; }
    const auto object = document.object();
    if (!object.value("version").isDouble() || object.value("version").toDouble() != 1.0) { fail("Python protocol version is unsupported."); return false; }
    const auto event = object.value("event").toString();
    const bool binaryPreview = !jpeg.isEmpty();
    if (binaryPreview && (event != "frame" || object.contains("previewJpegBase64") ||
                          !object.contains("previewSequence") || !object.contains("previewCapturedMs"))) {
        fail("Python emitted invalid binary preview metadata."); return false;
    }
    if (event == "error") { fail(object.value("message").toString("Python reported an error.").left(1000)); return false; }
    if (event == "stopped") {
        if (state() != WorkerState::Stopping) { fail("Python stopped without an Apollo stop request."); return false; }
        clearLatest(); return true;
    }
    if (state() == WorkerState::Stopping) return true; // A final in-flight frame cannot restore availability.
    if(event=="model_key_request") {
        static const QRegularExpression idPattern("^[a-f0-9]{32}$"), hashPattern("^[a-f0-9]{64}$");
        quint64 requestId{};
        if(object.size()!=7 || !integer(object["requestId"],requestId,2147483647ULL) || !requestId || pendingModelRequest_ ||
           (state()!=WorkerState::Starting && state()!=WorkerState::Running) ||
           !idPattern.match(object["keyId"].toString()).hasMatch() || !hashPattern.match(object["containerSha256"].toString()).hasMatch() ||
           !hashPattern.match(object["manifestSha256"].toString()).hasMatch() ||
           !QStringList{"auto-swing","aim-engine","auto-green"}.contains(object["product"].toString())) {
            fail("Python requested an invalid model authorization."); return false;
        }
        pendingModelRequest_=requestId;
        const auto session=modelSession_; const auto revision=status_.visionRevision;
        QPointer<WorkerHost> guard(this);
        auto done=[guard,session,revision,requestId](QByteArray key,QString error) {
            if(!guard || session!=guard->modelSession_ || revision!=guard->status_.visionRevision || guard->pendingModelRequest_!=requestId ||
               (guard->state()!=WorkerState::Starting && guard->state()!=WorkerState::Running)) { key.fill('\0'); return; }
            guard->pendingModelRequest_=0;
            if(key.size()!=32 && error.isEmpty())error="Model authorization is unavailable.";
            if(!error.isEmpty())key.fill('\0'),key.clear();
            const QJsonObject response{{"version",1},{"command","model_key"},{"requestId",static_cast<qint64>(requestId)},
                {"key",QString::fromLatin1(key.toBase64())},{"error",error.left(300)}};
            auto bytes=QJsonDocument(response).toJson(QJsonDocument::Compact)+'\n';key.fill('\0');
            if(guard->process_.bytesToWrite()>65536 || guard->process_.write(bytes)!=bytes.size())guard->fail("Could not deliver model authorization.");
            bytes.fill('\0');
        };
        QTimer::singleShot(41000,this,[done]{done({},"Model authorization timed out. Check your connection and retry.");});
        if(requestModelKey)requestModelKey(object,std::move(done));
        else done({},"Sign in with the matching script license to load this encrypted model.");
        return true;
    }
    if (event == "settings_applied") {
        quint64 revision{};
        if (state()!=WorkerState::Running || object.size()!=3 ||
            !integer(object.value("revision"),revision,2147483647ULL) || !revision ||
            revision>status_.settingsRequestedRevision) {
            fail("Python acknowledged an invalid live settings revision."); return false;
        }
        // Old in-flight acknowledgements cannot roll back a newer request or
        // applied revision. Coalesced updates may legitimately skip revisions.
        if (revision>status_.settingsAppliedRevision) {
            status_.settingsAppliedRevision=static_cast<quint32>(revision);
            if (onStatusChanged) onStatusChanged();
        }
        return true;
    }
    if (event == "vision_state") {
        quint64 revision{};
        if (state()!=WorkerState::Running || !integer(object.value("revision"),revision) ||
            revision!=status_.visionRevision || !object.value("running").isBool() || !object.value("error").isString()) {
            fail("Python emitted an invalid vision state."); return false;
        }
        status_.visionPending=false; status_.visionRunning=object.value("running").toBool();
        resultRate_.reset(); status_.resultHz=0;
        status_.visionError=object.value("error").toString().left(1000);
        liveSinceMs_=monotonicMs();
        if(onStatusChanged) onStatusChanged();
        return true;
    }
    if (event == "ready") {
        if (state() != WorkerState::Starting) { fail("Python emitted an unexpected ready event."); return false; }
        status_.pythonVersion = object.value("pythonVersion").toString().left(40);
        status_.opencvVersion = object.value("opencvVersion").toString().left(40);
        if (status_.pythonVersion.section('.', 0, 0).toInt() != 3 || status_.pythonVersion.section('.', 1, 1).toInt() < 11) {
            fail("Apollo CV requires Python 3.11 or newer within Python 3."); return false;
        }
        status_.visionRunning=!config_.scriptPath.isEmpty();
        supportsPreviewControl_ = object.value("previewControl").toBool();
        sentPreviewEnabled_ = true;
        deadline_.stop(); lastFreshnessCheckMs_ = liveSinceMs_ = monotonicMs(); freshness_.start();
        setState(WorkerState::Running, "Capture is open. Waiting for the first vision result...");
        flushPreviewControl();
        return true;
    }
    if (event != "frame" || state() != WorkerState::Running) { fail("Python emitted an unexpected event."); return false; }
    FrameResult result;
    quint64 width{}, height{};
    if (!integer(object.value("sequence"), result.sequence) || !result.sequence ||
        !integer(object.value("capturedMs"), result.capturedMs) || !integer(object.value("completedMs"), result.completedMs) ||
        (object.contains("capturedNs") && !preciseTimestamp(object.value("capturedNs"), result.capturedNs)) ||
        !integer(object.value("width"), width, 3840) || width < 16 || !integer(object.value("height"), height, 2160) || height < 16 ||
        !object.value("processingMs").isDouble() || !std::isfinite(object.value("processingMs").toDouble()) ||
        object.value("processingMs").toDouble() < 0 || object.value("processingMs").toDouble() > 60000 ||
        !object.value("feedbackHex").isString() || !isHex(object.value("feedbackHex").toString()) ||
        (!binaryPreview && !object.value("previewJpegBase64").isString())) {
        fail("Python emitted an invalid frame result."); return false;
    }
    const auto now = monotonicMs();
    if (object.contains("controller")) {
        const auto controller=object.value("controller").toObject();
        FrameControllerInput input;
        if (!object.value("controller").isObject() || controller.size()!=7 ||
            !integer(controller.value("sequence"),input.sequence) || input.sequence>status_.controllerSentSequence ||
            !integer(controller.value("pressGeneration"),input.pressGeneration) || input.pressGeneration>controllerGeneration_ ||
            !preciseTimestamp(controller.value("receivedNs"),input.receivedNs) ||
            !preciseTimestamp(controller.value("pressNs"),input.pressNs) ||
            !controller.value("connected").isBool() || !controller.value("fresh").isBool() || !controller.value("squareHeld").isBool()) {
            fail("Python emitted invalid physical controller metadata."); return false;
        }
        input.connected=controller.value("connected").toBool(); input.fresh=controller.value("fresh").toBool();
        input.squareHeld=controller.value("squareHeld").toBool();
        if (!validControllerInput(input,monotonicNs()) || (input.connected && !input.sequence) ||
            (input.fresh && !input.connected) || (input.squareHeld && !input.fresh)) {
            fail("Python emitted inconsistent physical controller metadata."); return false;
        }
        result.controller=input;
    }
    if (result.capturedMs > result.completedMs || result.completedMs > now + 50) { fail("Python frame timestamps are invalid."); return false; }
    const auto nowNs = result.capturedNs ? monotonicNs() : 0;
    if (result.capturedNs && (!nowNs || (result.capturedNs > nowNs && result.capturedNs - nowNs > 1000000ULL))) {
        fail("Python high-resolution capture timestamp is invalid."); return false;
    }
    const bool oldPreciseCapture = result.capturedNs &&
        ((nowNs >= result.capturedNs && nowNs - result.capturedNs >= maximumFrameAgeMs * 1000000ULL) ||
         result.capturedNs < lastCapturedNs_);
    if (result.sequence <= lastSequence_ || now >= result.capturedMs + maximumFrameAgeMs || oldPreciseCapture) {
        ++status_.droppedFrames; return true;
    }
    const auto encoded = binaryPreview ? QByteArray{} : object.value("previewJpegBase64").toString().toLatin1();
    const bool hasPreview = binaryPreview || !encoded.isEmpty();
    quint64 previewSequence=result.sequence, previewCaptured=result.capturedMs;
    if (object.contains("previewSequence") || object.contains("previewCapturedMs")) {
        if (!integer(object.value("previewSequence"),previewSequence) ||
            !integer(object.value("previewCapturedMs"),previewCaptured) ||
            previewSequence>result.sequence || previewCaptured>result.capturedMs ||
            (hasPreview && (!previewSequence || !previewCaptured)) ||
            (!hasPreview && (previewSequence || previewCaptured))) {
            fail("Python emitted invalid preview timestamps."); return false;
        }
    }
    if (encoded.size() > ((maximumPreviewBytes + 2) / 3) * 4) { fail("Python preview exceeded its size limit."); return false; }
    if (!encoded.isEmpty()) {
        auto decoded = QByteArray::fromBase64Encoding(encoded, QByteArray::AbortOnBase64DecodingErrors);
        if (!decoded) { fail("Python preview is not valid base64."); return false; }
        if (decoded.decoded.size() > maximumPreviewBytes) { fail("Python preview exceeded its size limit."); return false; }
        jpeg = std::move(decoded.decoded);
    }
    if (!jpeg.isEmpty()) {
        QBuffer buffer(&jpeg); buffer.open(QIODevice::ReadOnly);
        QImageReader reader(&buffer, "JPEG");
        const auto size = reader.size();
        if (!reader.canRead() || size.width() <= 0 || size.height() <= 0 || size.width() > 1920 || size.height() > 1080) {
            fail("Python preview is not a bounded JPEG image."); return false;
        }
        if (now < previewCaptured + maximumFrameAgeMs && previewSequence >= latest_.previewSequence) {
            result.previewJpeg = jpeg;
            result.previewCapturedMs = previewCaptured;
            result.previewSequence = previewSequence;
        }
    }
    if (result.previewJpeg.isEmpty() && !latest_.previewJpeg.isEmpty() && now < latest_.previewCapturedMs + maximumFrameAgeMs) {
        // Preserve a preview when newer feedback-only frames are coalesced in
        // this drain, while keeping its original capture timestamp and bound.
        result.previewJpeg = latest_.previewJpeg;
        result.previewCapturedMs = latest_.previewCapturedMs;
        result.previewSequence = latest_.previewSequence;
    }
    result.width = static_cast<int>(width); result.height = static_cast<int>(height);
    result.processingMs = object.value("processingMs").toDouble();
    if (status_.visionRunning && !status_.visionPending &&
        object.value("visionRevision").toInteger()==status_.visionRevision)
        result.feedback = QByteArray::fromHex(object.value("feedbackHex").toString().toLatin1());
    lastSequence_ = result.sequence;
    if (result.capturedNs) lastCapturedNs_ = result.capturedNs;
    ++status_.acceptedFrames;
    if (status_.visionRunning && !status_.visionPending &&
        object.value("visionRevision").toInteger()==status_.visionRevision) {
        resultRate_.observe(result.capturedNs ? result.capturedNs : result.capturedMs*1000000ULL);
        status_.resultHz = resultRate_.value();
    }
    latest_ = std::move(result); pendingFrame_ = true;
    status_.detail = status_.visionRunning ? "Capture and vision running." : "Capture running. Vision is off.";
    return true;
}
}
