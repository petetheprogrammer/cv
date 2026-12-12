#include "cv/worker_host.h"
#include "cv/python_module.h"
#include "cv/model_path.h"
#include <QCoreApplication>
#include <QBuffer>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QJsonDocument>
#include <QJsonArray>
#include <QImage>
#include <QProcess>
#include <QRandomGenerator>
#include <QTemporaryDir>
#include <QThread>
#include <QtEndian>
#include <cstdlib>
#include <iostream>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <io.h>
#include <fcntl.h>
#endif

using namespace apollo::cv;
namespace {
int checks{};
void check(bool value, const char* message) {
    ++checks;
    if (!value) { std::cerr << "FAIL: " << message << '\n'; std::exit(1); }
}
template<class Predicate> bool waitFor(Predicate predicate, int timeoutMs = 2500) {
    QElapsedTimer timer; timer.start();
    while (!predicate() && timer.elapsed() < timeoutMs) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 5); QThread::msleep(1);
    }
    QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
    return predicate();
}
QByteArray packet(const QJsonObject& message) {
    const auto json = QJsonDocument(message).toJson(QJsonDocument::Compact);
    QByteArray frame(4, '\0'); qToLittleEndian<quint32>(json.size(), frame.data()); return frame + json;
}
QJsonObject sample(quint64 sequence = 1, quint64 timestamp = WorkerHost::monotonicMs()) {
    return {{"version", 1}, {"event", "frame"}, {"sequence", static_cast<qint64>(sequence)},
        {"capturedMs", static_cast<qint64>(timestamp)}, {"completedMs", static_cast<qint64>(timestamp)},
        {"processingMs", 0.25}, {"width", 640}, {"height", 480}, {"previewJpegBase64", ""}, {"feedbackHex", "aabb"}};
}
void emitBytes(const QByteArray& bytes) { std::cout.write(bytes.constData(), bytes.size()); std::cout.flush(); }

void emitBinaryPreview(QJsonObject value, const QString& scenario) {
    auto image = QByteArray::fromBase64(value.take("previewJpegBase64").toString().toLatin1());
    value["sequence"] = 5;
    value["previewSequence"] = 3;
    value["previewCapturedMs"] = value["capturedMs"].toInteger() - 40;
    if (scenario == "preview_binary_missing") value.remove("previewCapturedMs");
    if (scenario == "preview_binary_future") value["previewSequence"] = 6;
    if (scenario == "preview_binary_mixed") value["previewJpegBase64"] = "";
    if (scenario == "preview_binary_control") value["event"] = "ready";
    if (scenario == "preview_binary_empty") image.clear();
    if (scenario == "preview_binary_corrupt") image = "not an image";
    if (scenario == "preview_binary_large") image.resize(WorkerHost::maximumPreviewBytes + 1, 'x');
    if (scenario == "preview_binary_header_limit") value["extra"] = QString(65536, 'x');
    if (scenario == "preview_binary_expired") value["previewCapturedMs"] = value["capturedMs"].toInteger() - 300;
    const auto metadata = QJsonDocument(value).toJson(QJsonDocument::Compact);
    QByteArray payload("APJ1");
    payload.resize(8);
    qToLittleEndian<quint32>(scenario == "preview_binary_length" ? 0xffffffffU : metadata.size(), payload.data() + 4);
    payload += metadata;
    payload += image;
    if (scenario == "preview_binary_short") payload.truncate(6);
    QByteArray prefix(4, '\0');
    qToLittleEndian<quint32>(payload.size(), prefix.data());
    emitBytes(prefix + payload.left(5));
    QThread::msleep(5);
    emitBytes(payload.mid(5));
}

// Deliberately generated protocol traffic lives only in this test executable.
// This branch never opens a camera, imports Python, or accesses Titan hardware.
int fakeWorker() {
#ifdef _WIN32
    _setmode(_fileno(stdout), _O_BINARY); _setmode(_fileno(stdin), _O_BINARY);
#endif
    std::string input;
    if (!std::getline(std::cin, input)) return 20;
    const auto command = QJsonDocument::fromJson(QByteArray::fromStdString(input)).object();
    if (command.value("command").toString() != "start") return 21;
    const auto scenario = command.value("settings").toObject().value("scenario").toString();
    bool jobBound = true;
#ifdef _WIN32
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    jobBound = QueryInformationJobObject(nullptr, JobObjectExtendedLimitInformation, &limits, sizeof(limits), nullptr)
        && (limits.BasicLimitInformation.LimitFlags & JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE)
        && (limits.BasicLimitInformation.LimitFlags & JOB_OBJECT_LIMIT_JOB_MEMORY)
        && limits.JobMemoryLimit == 4ULL * 1024 * 1024 * 1024;
#endif
    if (!jobBound) return 22;
    QJsonObject ready{{"version", 1}, {"event", "ready"}, {"pythonVersion", "3.13.7"}, {"opencvVersion", "test fixture"}};
    if (scenario == "display_control") ready["previewControl"] = true;
    emitBytes(packet(ready));
    if(scenario.startsWith("model_")) {
        emitBytes(packet({{"version",1},{"event","model_key_request"},{"requestId",1},{"keyId",QString(32,'1')},
            {"product",scenario=="model_invalid"?"all-scripts":"auto-swing"},{"containerSha256",QString(64,'2')},{"manifestSha256",QString(64,'3')}}));
        if(!std::getline(std::cin,input))return 30;
        const auto reply=QJsonDocument::fromJson(QByteArray::fromStdString(input)).object();
        if(reply["command"]=="stop") {emitBytes(packet({{"version",1},{"event","stopped"}}));return 0;}
        const auto key=QByteArray::fromBase64(reply["key"].toString().toLatin1());
        if(reply.size()!=5 || reply["command"]!="model_key" || reply["requestId"]!=1 ||
           (scenario=="model_allowed" && (key!=QByteArray(32,'k') || !reply["error"].toString().isEmpty())) ||
           (scenario=="model_denied" && (!key.isEmpty() || reply["error"].toString().isEmpty()))) return 31;
    }
    auto value = sample();
    if (scenario.startsWith("ns_")) value["capturedNs"] = static_cast<qint64>(WorkerHost::monotonicNs());
    if (scenario == "ns_zero") value["capturedNs"] = 0;
    if (scenario == "ns_future") value["capturedNs"] = static_cast<qint64>(WorkerHost::monotonicNs() + 1000000000ULL);
    if (scenario == "ns_negative") value["capturedNs"] = -1;
    if (scenario == "ns_fractional") value["capturedNs"] = 1.5;
    if (scenario == "ns_string") value["capturedNs"] = "1234";
    if (scenario == "ns_bool") value["capturedNs"] = true;
    if (scenario == "ns_null") value["capturedNs"] = QJsonValue(QJsonValue::Null);
    if (scenario == "ns_overflow") value["capturedNs"] = 1e30;
    if (scenario.startsWith("preview_")) {
        const bool fullHd = scenario == "preview_fullhd" || scenario == "preview_binary_fullhd";
        const QSize dimensions = fullHd ? QSize(1920,1080)
            : scenario.endsWith("_too_wide") ? QSize(1921,64)
            : scenario == "preview_too_tall" ? QSize(64,1081) : QSize(64,64);
        QImage image(dimensions, QImage::Format_RGB32); image.fill(Qt::black);
        if (fullHd) {
            QRandomGenerator random(123);
            for (int y=0;y<image.height();++y) {
                auto* pixels = reinterpret_cast<QRgb*>(image.scanLine(y));
                for (int x=0;x<image.width();++x) pixels[x] = 0xff000000 | (random.generate() & 0xffffff);
            }
        }
        QBuffer buffer; buffer.open(QIODevice::WriteOnly); image.save(&buffer, "JPEG");
        value["previewJpegBase64"] = QString::fromLatin1(buffer.data().toBase64());
        value["capturedMs"] = value["completedMs"] = static_cast<qint64>(WorkerHost::monotonicMs());
    }
    QProcess* child{};
    if (scenario == "child") {
        child = new QProcess;
        child->setProgram(QCoreApplication::applicationFilePath()); child->setArguments({"--test-child"}); child->start();
        if (!child->waitForStarted(1000)) return 23;
        QByteArray pid(8, '\0'); qToLittleEndian<quint64>(child->processId(), pid.data()); value["feedbackHex"] = QString::fromLatin1(pid.toHex());
    }
    if (scenario == "future") { value["capturedMs"] = static_cast<qint64>(WorkerHost::monotonicMs() + 1000); value["completedMs"] = value["capturedMs"]; }
    if (scenario == "oversize_feedback") value["feedbackHex"] = QString(512, 'a');
    if (scenario == "oversize_preview") value["previewJpegBase64"] = QString(4*1024*1024+4, 'A');
    if (scenario == "bad_hex") value["feedbackHex"] = "zz";
    if (scenario == "bad_jpeg") value["previewJpegBase64"] = "bm90YW5pbWFnZQ==";
    if (scenario == "fractional_sequence") value["sequence"] = 1.5;
    if (scenario == "bad_version") value["version"] = 2;
    if (scenario.startsWith("preview_async")) {
        const auto now=WorkerHost::monotonicMs();
        value["sequence"]=5;
        value["previewSequence"]=3;
        value["capturedMs"]=value["completedMs"]=static_cast<qint64>(now);
        value["previewCapturedMs"]=static_cast<qint64>(now-40);
        if (scenario=="preview_async_future") value["previewCapturedMs"]=static_cast<qint64>(now+1);
        if (scenario=="preview_async_sequence") value["previewSequence"]=6;
        if (scenario=="preview_async_missing") value.remove("previewCapturedMs");
        if (scenario=="preview_async_expired") value["previewCapturedMs"]=static_cast<qint64>(now-300);
    }
    if (scenario.startsWith("preview_binary")) {
        if (qgetenv("APOLLO_CV_PREVIEW_TRANSPORT") != "APJ1") return 23;
        emitBinaryPreview(value, scenario);
    } else if (scenario == "invalid_length") {
        QByteArray invalid(4, '\0'); qToLittleEndian<quint32>(WorkerHost::maximumMessageBytes + 1, invalid.data()); emitBytes(invalid);
    } else if (scenario == "gui_pause") {
        for(int i=1;i<=38;++i){emitBytes(packet(sample(i)));QThread::msleep(50);}
    } else if (scenario == "fragmented") {
        const auto frame = packet(value); emitBytes(frame.left(2)); QThread::msleep(20); emitBytes(frame.mid(2, 7)); QThread::msleep(20); emitBytes(frame.mid(9));
    } else if (scenario == "burst") {
        QByteArray burst; for (int i = 1; i <= 10; ++i) burst += packet(sample(i)); emitBytes(burst);
    } else if (scenario == "preview_shared_timestamp") {
        emitBytes(packet(value)); QThread::msleep(30);
        value["sequence"] = 2; emitBytes(packet(value)); // Two new images, same coarse clock tick.
    } else if (scenario == "preview_burst" || scenario == "preview_then_feedback") {
        if (scenario == "preview_burst") {
            QByteArray burst = packet(value); for (int i = 2; i <= 10; ++i) burst += packet(sample(i)); emitBytes(burst);
        } else {
            emitBytes(packet(value));
            for (int i = 2; i <= 15; ++i) { QThread::msleep(30); emitBytes(packet(sample(i))); }
        }
    } else if (scenario == "ns_stale_then_fresh") {
        value["capturedNs"] = static_cast<qint64>(WorkerHost::monotonicNs() - 400000000ULL);
        auto fresh = sample(2); fresh["capturedNs"] = static_cast<qint64>(WorkerHost::monotonicNs());
        emitBytes(packet(value) + packet(fresh));
    } else if (scenario == "ns_backward") {
        auto backward = sample(2); backward["capturedNs"] = value["capturedNs"].toInteger() - 1000000;
        emitBytes(packet(value) + packet(backward));
    } else if (scenario == "stale_then_fresh") {
        emitBytes(packet(sample(1, WorkerHost::monotonicMs() - 400)) + packet(sample(2)));
    } else if (scenario == "duplicate") emitBytes(packet(value) + packet(value));
    else emitBytes(packet(value));
    if (scenario == "settings_unsolicited") emitBytes(packet({{"version", 1}, {"event", "settings_applied"}, {"revision", 1}}));
    if (scenario == "crash") { QThread::msleep(80); return 9; }
    if (scenario == "hang" || scenario == "stale" || scenario == "child") { QThread::sleep(30); return 0; }
    quint32 requestedRevision{};
    quint64 controllerSequence{}, nextFrameSequence{1};
    QJsonObject currentController;
    while (std::getline(std::cin, input)) {
        const auto stop = QJsonDocument::fromJson(QByteArray::fromStdString(input)).object();
        if (stop.value("command").toString()=="preview") {
            if (scenario!="display_control" || stop.size()!=3 || stop.value("version").toInt()!=1 ||
                !stop.value("enabled").isBool()) return 26;
            auto updated=sample(++nextFrameSequence);
            updated["feedbackHex"]=stop.value("enabled").toBool() ? "01" : "00";
            emitBytes(packet(updated));
            continue;
        }
        if (stop.value("command").toString()=="controller") {
            const auto sequence=stop.value("sequence").toInteger();
            if (stop.size()!=8 || stop.value("version").toInt()!=1 || sequence<=controllerSequence ||
                !stop.value("connected").isBool() || !stop.value("squareHeld").isBool()) return 25;
            controllerSequence=sequence;
            currentController=stop; currentController.remove("version"); currentController.remove("command");
            const auto received=static_cast<quint64>(currentController.value("receivedNs").toInteger());
            const auto now=WorkerHost::monotonicNs();
            const bool fresh=currentController.value("connected").toBool() && received &&
                (received>now || now-received<WorkerHost::maximumControllerAgeNs);
            currentController["fresh"]=fresh;
            if (!fresh) currentController["squareHeld"]=false;
            if (scenario=="controller_lease") continue;
            auto updated=sample(++nextFrameSequence);
            updated["capturedNs"]=static_cast<qint64>(WorkerHost::monotonicNs());
            auto metadata=currentController;
            if (scenario=="controller_bad_sequence") metadata["sequence"]=sequence+1;
            if (scenario=="controller_bad_generation") metadata["pressGeneration"]=metadata.value("pressGeneration").toInteger()+1;
            if (scenario=="controller_bad_future") metadata["receivedNs"]=static_cast<qint64>(now+1'000'000'000);
            if (scenario=="controller_bad_press") metadata["pressNs"]=metadata.value("receivedNs").toInteger()+1;
            if (scenario=="controller_bad_fresh") metadata["fresh"]=false;
            if (scenario=="controller_bad_extra") metadata["extra"]=true;
            if (scenario=="controller_bad_type") metadata["squareHeld"]=1;
            updated["controller"]=metadata;
            emitBytes(packet(updated));
            continue;
        }
        if (stop.value("command").toString() == "settings") {
            const auto revision = stop.value("revision").toInteger();
            if (stop.size()!=4 || stop.value("version").toInt()!=1 || !stop.value("settings").isObject() ||
                revision<=requestedRevision || revision>2147483647) return 24;
            requestedRevision=static_cast<quint32>(revision);
            if (scenario=="settings_stop" || (scenario=="settings_coalesced" && revision==1)) continue;
            QJsonObject ack{{"version",1},{"event","settings_applied"},{"revision",revision}};
            if (scenario=="settings_future") ack["revision"]=revision+1;
            if (scenario=="settings_zero") ack["revision"]=0;
            if (scenario=="settings_fractional") ack["revision"]=1.5;
            if (scenario=="settings_string") ack["revision"]="1";
            if (scenario=="settings_extra") ack["extra"]=true;
            if (scenario=="settings_lease") QThread::msleep(300);
            QByteArray output=packet(ack);
            if (scenario=="settings_coalesced") {
                auto older=ack; older["revision"]=1;
                output+=packet(older)+packet(ack); // Delayed and duplicate acknowledgements cannot roll back revision 2.
            }
            if (scenario!="settings_lease") {
                nextFrameSequence=std::max<quint64>(nextFrameSequence+1,revision+1);
                auto updated=sample(nextFrameSequence);
                if (!currentController.isEmpty()) updated["controller"]=currentController;
                updated["feedbackHex"]=QString::fromLatin1(QJsonDocument(stop.value("settings").toObject()).toJson(QJsonDocument::Compact).toHex());
                output+=packet(updated);
            }
            emitBytes(output);
            continue;
        }
        if (stop.value("command").toString() == "stop") {
            // A racing final frame must not restore state after Stop.
            QByteArray output;
            if (requestedRevision) output+=packet({{"version",1},{"event","settings_applied"},{"revision",static_cast<qint64>(requestedRevision)}});
            emitBytes(output + packet(sample(100)) + packet({{"version", 1}, {"event", "stopped"}})); return 0;
        }
    }
    return 0;
}
WorkerConfig fixture(const QString& directory, const QString& scenario) {
    WorkerConfig config;
    config.pythonExecutable = QCoreApplication::applicationFilePath();
    config.workerPath = QCoreApplication::applicationFilePath();
    config.apiPath = directory; config.scriptPath = directory + "/fixture.py"; config.deviceIndex = 0;
    config.settings = {{"scenario", scenario}};
    return config;
}
void stopAndCheck(WorkerHost& host) {
    QElapsedTimer elapsed; elapsed.start(); host.stop();
    check(elapsed.elapsed() < 100, "Stop returns promptly without waiting for the child");
    check(!host.status().fresh && !host.latest().sequence, "Stop immediately clears result and feedback");
    check(waitFor([&] { return host.state() == WorkerState::Stopped; }, 3500), "Child exits or is killed after the stop deadline");
    check(!host.latest().sequence, "In-flight frame after Stop cannot restore availability");
}
}

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    if (argc > 1 && QString::fromLocal8Bit(argv[1]) == "-I") return fakeWorker();
    if (argc > 1 && QString::fromLocal8Bit(argv[1]) == "--test-child") { QThread::sleep(30); return 0; }
    QTemporaryDir directory; check(directory.isValid(), "Test workspace exists");
    {
        FrameRate rate;
        for (quint64 i=0;i<=120;++i) rate.observe(1'000'000'000ULL+i*1'000'000'000ULL/120);
        check(qAbs(rate.value()-120)<0.01,"Rate measures recent frames at 120 Hz");
        for (quint64 i=1;i<=60;++i) rate.observe(2'000'000'000ULL+i*1'000'000'000ULL/60);
        check(qAbs(rate.value()-60)<0.01,"Old fast frames leave the one-second rate window");
        rate.reset(); check(rate.value()==0,"Vision changes reset the rate");
        rate.observe(10);rate.observe(11);check(rate.value()==0,"Startup does not report a rate from an unrepresentative interval");
        rate.observe(2'000'000'000ULL);check(rate.value()==0,"A stall starts a new rate window");
    }
    const auto preciseBefore = WorkerHost::monotonicNs();
    QThread::msleep(1);
    check(preciseBefore > 0 && WorkerHost::monotonicNs() > preciseBefore, "Native performance clock is available and increasing");
    const qint64 exactNs = 9007199254740993LL;
    check(QJsonDocument::fromJson("{\"capturedNs\":9007199254740993}").object().value("capturedNs").toInteger(-1) == exactNs,
          "JSON nanosecond integers retain precision beyond 104 days");
    QFile script(directory.filePath("fixture.py")); check(script.open(QIODevice::WriteOnly), "Test script placeholder can be created"); script.write("# Test fixture; never imported.\n"); script.close();
    {
        QFile compiled(directory.filePath("binary.pyd"));check(compiled.open(QIODevice::WriteOnly),"Compiled-path fixture created");compiled.write("fixture");compiled.close();
        check(pythonModulePath(directory.filePath("binary.py"))==compiled.fileName(),"Saved source paths resolve compiled siblings");
        check(pythonSourceName(compiled.fileName())=="binary.py" && pythonModuleFile(compiled.fileName()),"Compiled script retains its logical product identity");
        const auto arguments=pythonEntry(compiled.fileName());
        check(arguments.size()==3 && arguments[0]=="-c" && arguments[2]==compiled.fileName() && !arguments[1].contains(compiled.fileName()),"Compiled entry paths remain argv values, not executable source");
        QFile encrypted(directory.filePath("model.ennx"));check(encrypted.open(QIODevice::WriteOnly),"Encrypted-path fixture created");encrypted.write("fixture");encrypted.close();
        check(distributedModelPath(directory.filePath("model.onnx"))==encrypted.fileName() && distributedModelFile(encrypted.fileName()),"Encrypted siblings preserve original manifest paths");
    }
    {
        QTemporaryDir bundle;
        QDir(bundle.path()).mkpath("python-runtime");
        const auto executable=bundle.filePath("python-runtime/apollo_python.exe");
        QFile worker(executable);check(worker.open(QIODevice::WriteOnly),"Embedded worker fixture created");worker.write("fixture");worker.close();
        QFile index(bundle.filePath("compiled-python.json"));check(index.open(QIODevice::WriteOnly),"Embedded index fixture created");
        index.write(R"({"schema":2,"executable":{"file":"python-runtime/apollo_python.exe"},"modules":[{"file":"scripts/cv/mlb_auto_swing.py"},{"file":"cv/worker.py"}]})");index.close();
        // Empty logical module directories do not have to survive ZIP extraction.
        const auto script=bundle.filePath("scripts/cv/mlb_auto_swing.py");
        check(!QFileInfo::exists(script) && pythonModuleFile(script),"Embedded scripts resolve without loose files or directories");
        check(pythonModulePath(bundle.filePath("scripts/cv/mlb_auto_swing.pyd"))==script,"Old pyd paths migrate to embedded logical identity");
        check(pythonSourceName(script)=="mlb_auto_swing.py","Paid product identity preserved");
        check(pythonEntry(script)==QStringList({"--apollo-module","scripts/cv/mlb_auto_swing.py"}),"Embedded entry uses fixed argv");
        check(pythonExecutableForModule(script,"missing.exe")==executable,"Module launches through its own embedded runtime");
        check(!pythonModuleFile(bundle.filePath("scripts/cv/unknown.py")),"Unknown embedded scripts rejected");
        check(!pythonModuleFile(bundle.filePath("scripts/cv/../../outside.py")),"Unlisted paths rejected");
        check(QFile::remove(executable) && !pythonModuleFile(script),"Missing embedded executable fails closed");
    }
    for(const auto scenario:{"model_allowed","model_denied","model_invalid","model_cancel"}) {
        WorkerHost host;bool asked=false;WorkerHost::ModelKeyDone delayed;
        if(QString(scenario)!="model_denied")host.requestModelKey=[&](const QJsonObject& value,WorkerHost::ModelKeyDone done){
            asked=true;check(value["product"]=="auto-swing","Only validated model requests reach authorization");
            if(QString(scenario)=="model_cancel")delayed=std::move(done);else done(QByteArray(32,'k'),{});
        };
        check(host.start(fixture(directory.path(),scenario)),"Model IPC fixture starts");
        if(QString(scenario)=="model_invalid") {
            check(waitFor([&]{return host.state()==WorkerState::Fault;}),"Invalid model product is rejected");check(!asked,"Invalid request never asks for a key");
        } else if(QString(scenario)=="model_cancel") {
            check(waitFor([&]{return asked;}),"Pending model authorization is observable");host.stop();delayed(QByteArray(32,'k'),{});
            check(waitFor([&]{return host.state()==WorkerState::Stopped;}),"Late model key cannot revive a stopped worker");
        } else check(waitFor([&]{return host.status().fresh;}),"Model IPC delivers a bounded key or useful denial");
        stopAndCheck(host);
    }
    {
        WorkerHost host;
        check(host.state() == WorkerState::Stopped && !host.status().fresh && !host.latest().sequence, "Default state has no generated live input");
        auto missing = fixture(directory.path(), "normal"); missing.pythonExecutable = directory.filePath("missing.exe");
        check(!host.start(missing) && host.state() == WorkerState::Fault, "Missing interpreter is actionable and does not start a worker");
    }
    {
        WorkerHost host;
        host.setPreviewEnabled(false);
        check(host.start(fixture(directory.path(),"display_control")), "Hidden preview fixture starts");
        check(waitFor([&] { return host.latest().feedback==QByteArray::fromHex("00"); }),
              "A supporting worker receives the initial hidden state after ready");
        const auto pid=host.status().processId;
        host.setPreviewEnabled(false);
        host.setPreviewEnabled(true);
        check(waitFor([&] { return host.latest().feedback==QByteArray::fromHex("01"); }) &&
              host.latest().sequence==3 && host.status().processId==pid,
              "Showing the dock sends a single update on the same worker");
        stopAndCheck(host);
        host.setPreviewEnabled(false);
        check(host.start(fixture(directory.path(),"normal")) && waitFor([&] { return host.status().fresh; }),
              "A legacy worker can start hidden after a supporting worker");
        host.setPreviewEnabled(true);
        check(host.updateSettings({}) && waitFor([&] { return host.status().settingsAppliedRevision==1; }),
              "No preview command is sent to a legacy worker");
        stopAndCheck(host);
    }
    for(const auto* scenario:{"gui_pause","hang"}) {
        WorkerHost host;check(host.start(fixture(directory.path(),scenario)),"GUI-pause fixture starts");
        check(waitFor([&]{return host.status().fresh;}),"GUI-pause fixture has an initial frame");
        QThread::msleep(1250); // Models the measured Windows PROG-handle release.
        check(!host.status().fresh && !host.latest().sequence,"GUI pause never extends stale feedback availability");
        if(QString(scenario)=="gui_pause") {
            check(waitFor([&]{return host.status().fresh || host.state()==WorkerState::Fault;}),"Queued pipe output is serviced after a GUI pause");
            check(host.state()==WorkerState::Running && host.status().fresh,"A live capture worker survives the USB handoff pause");
        } else {
            check(waitFor([&]{return host.state()==WorkerState::Fault;},500),"A genuinely stalled worker still faults after the bounded catch-up interval");
        }
        stopAndCheck(host);
    }
    for (const auto scenario : {"normal", "fragmented", "burst", "duplicate", "stale_then_fresh", "preview_burst", "preview_then_feedback", "preview_shared_timestamp", "preview_fullhd",
                               "preview_async", "preview_binary_fullhd", "ns_valid", "ns_zero", "ns_stale_then_fresh", "ns_backward"}) {
        WorkerHost host; quint64 lastCallback{};
        host.onFrame = [&](const FrameResult& frame) { lastCallback = frame.sequence; };
        check(host.start(fixture(directory.path(), scenario)), "Configured worker starts");
        if (!waitFor([&] { return host.status().fresh; })) std::cerr << host.status().detail.toStdString() << '\n';
        check(host.status().fresh, "Only a complete valid frame produces a fresh result");
        check(host.latest().feedback == QByteArray::fromHex("aabb"), "Feedback decoded exactly");
        if (QString(scenario).startsWith("ns_") && QString(scenario) != "ns_zero")
            check(host.latest().capturedNs > 0 && host.latest().capturedNs <= WorkerHost::monotonicNs(), "Precise source timestamp survives IPC and uses native clock epoch");
        else check(host.latest().capturedNs == 0, "Legacy or explicit zero timestamps remain backward compatible");
        if (QString(scenario) == "ns_stale_then_fresh" || QString(scenario) == "ns_backward")
            check(host.status().acceptedFrames == 1 && host.status().droppedFrames == 1, "Stale or backward precise timestamps cannot refresh feedback");
        if (QString(scenario) == "burst") check(waitFor([&] { return lastCallback == 10 && host.latest().sequence == 10; }), "Burst keeps the newest result");
        if (QString(scenario) == "duplicate" || QString(scenario) == "stale_then_fresh") check(host.status().acceptedFrames == 1 && host.status().droppedFrames == 1, "Duplicate and stale input do not refresh availability");
        if (QString(scenario).startsWith("preview_")) check(!host.latest().previewJpeg.isEmpty() && host.latest().previewCapturedMs > 0, "Bounded JPEG survives coalescing with newer feedback-only frames");
        if (QString(scenario).endsWith("_fullhd")) {
            check(host.latest().previewJpeg.size() > 512*1024, "1080p image spans multiple bounded IPC drains");
            check(QImage::fromData(host.latest().previewJpeg,"JPEG").size() == QSize(1920,1080), "1080p preview reaches the desktop at full resolution");
        }
        if (QString(scenario) == "preview_burst") check(host.latest().previewSequence == 1, "Coalesced preview retains its source sequence instead of the newest feedback sequence");
        if (QString(scenario) == "preview_async" || QString(scenario) == "preview_binary_fullhd") {
            check(host.latest().sequence==5 && host.latest().previewSequence==3,"Asynchronous preview keeps its earlier source identity");
            check(host.latest().capturedMs-host.latest().previewCapturedMs==40,"Asynchronous preview keeps its actual age");
        }
        if (QString(scenario) == "preview_shared_timestamp") {
            check(waitFor([&] { return host.latest().sequence == 2; }), "Second image with the same capture timestamp arrives");
            check(host.latest().previewSequence == 2, "Preview identity advances even when capture timestamps are equal");
        }
        if (QString(scenario) == "preview_then_feedback") {
            check(waitFor([&] { return host.latest().sequence >= 12; }), "Feedback continues after the initial preview");
            check(host.status().fresh && host.latest().previewJpeg.isEmpty() && host.latest().previewCapturedMs == 0 && host.latest().previewSequence == 0, "Old preview expires even when newer feedback is fresh");
        }
        stopAndCheck(host);
    }
    for (const auto scenario : {"preview_async_expired", "preview_binary_expired"}) {
        WorkerHost host;
        check(host.start(fixture(directory.path(),scenario)),"Expired asynchronous preview fixture starts");
        check(waitFor([&] {return host.status().fresh;}),"Fresh feedback survives an expired preview");
        check(host.latest().previewJpeg.isEmpty() && host.latest().previewSequence==0,"Expired preview never gains a new frame timestamp");
        stopAndCheck(host);
    }
    {
        WorkerHost host;
        check(!host.updateSettings({{"delay_ms",-20}}) && host.state()==WorkerState::Stopped, "Live updates require a running worker without changing its state");
        check(host.start(fixture(directory.path(), "settings_normal")), "Live settings fixture starts");
        check(!host.updateSettings({}) && host.state()==WorkerState::Starting, "Settings cannot race ahead of the ready handshake");
        check(waitFor([&] { return host.status().fresh; }), "Live settings fixture supplies a frame");
        const auto pid=host.status().processId;
        const QJsonObject settings{{"delay_ms",-25},{"other",QJsonObject{{"keep",true}}}};
        check(host.updateSettings(settings), "Running worker accepts a bounded settings update");
        check(host.status().settingsRequestedRevision==1 && host.status().settingsAppliedRevision==0, "Sending a request does not claim it was applied");
        check(waitFor([&] { return host.status().settingsAppliedRevision==1 && host.latest().sequence==2; }), "Worker acknowledgement and next result arrive without a restart");
        check(QJsonDocument::fromJson(host.latest().feedback).object()==settings, "Live settings reach the worker without losing nested values");
        check(host.status().processId==pid && host.status().acceptedFrames==2 && host.status().droppedFrames==0, "Live update preserves process and monotonically advancing frame sequence");

        QJsonArray many; for (int i=0;i<4100;++i) many.append(i);
        QJsonObject deep; for (int i=0;i<13;++i) deep=QJsonObject{{"nested",deep}};
        for (const auto& invalid : {QJsonObject{{"large",QString(49*1024,'x')}}, QJsonObject{{"many",many}}, deep,
                                   QJsonObject{{QString(513,'k'),true}}, QJsonObject{{"string",QString(8193,'x')}}}) {
            check(!host.updateSettings(invalid), "Live settings reject size and structure outside startup bounds");
            check(host.state()==WorkerState::Running && host.status().settingsRequestedRevision==1 && !host.status().settingsError.isEmpty(), "Rejected local settings do not fault or consume a revision");
        }
        check(host.updateSettings({{"delay_ms",20}}), "A valid update recovers from local validation errors");
        check(waitFor([&] { return host.status().settingsAppliedRevision==2 && host.latest().sequence==3; }), "Second update has its own acknowledgement and result");
        check(host.status().settingsError.isEmpty() && host.latest().sequence==3 && host.status().processId==pid, "Successful update clears its error and keeps the session");
        stopAndCheck(host);
        check(host.start(fixture(directory.path(), "settings_normal")), "Worker can restart after settings updates");
        check(host.status().settingsRequestedRevision==0 && host.status().settingsAppliedRevision==0, "A new worker resets its settings revision namespace");
        check(waitFor([&] { return host.status().fresh; }), "Restarted fixture becomes fresh");
        stopAndCheck(host);
    }
    {
        WorkerHost host; check(host.start(fixture(directory.path(), "settings_coalesced")), "Coalesced settings fixture starts");
        check(waitFor([&] { return host.status().fresh; }), "Coalesced fixture is ready");
        check(host.updateSettings({{"delay_ms",-10}}) && host.updateSettings({{"delay_ms",-30}}), "Superseding settings can be requested before the previous acknowledgement");
        check(waitFor([&] { return host.status().settingsAppliedRevision==2 && host.latest().sequence==3; }), "A coalesced acknowledgement may skip an unapplied revision");
        check(host.status().settingsRequestedRevision==2 && QJsonDocument::fromJson(host.latest().feedback).object().value("delay_ms").toInt()==-30,
              "Older and duplicate acknowledgements cannot roll back the latest requested settings");
        stopAndCheck(host);
    }
    {
        WorkerHost host; check(host.start(fixture(directory.path(), "settings_lease")), "Settings-only acknowledgement fixture starts");
        check(waitFor([&] { return host.status().fresh; }), "Lease fixture initially has live data");
        check(host.updateSettings({}), "Empty object is a valid live settings snapshot");
        check(waitFor([&] { return host.status().settingsAppliedRevision==1; }), "Delayed settings acknowledgement is received");
        check(host.state()==WorkerState::Running && !host.status().fresh && !host.latest().sequence, "Settings acknowledgement does not renew a stale frame lease");
        stopAndCheck(host);
    }
    {
        WorkerHost host; check(host.start(fixture(directory.path(), "settings_stop")), "Stop-race settings fixture starts");
        check(waitFor([&] { return host.status().fresh; }), "Stop-race fixture is ready");
        check(host.updateSettings({{"delay_ms",10}}), "Settings request is queued before Stop");
        stopAndCheck(host);
        check(host.status().settingsAppliedRevision==0, "Late settings acknowledgement cannot apply after Stop");
    }
    {
        WorkerHost host;
        ControllerInput physical;
        check(!host.updateControllerInput(physical), "Physical input is not queued before a worker session");
        check(host.start(fixture(directory.path(),"controller_normal")), "Controller IPC fixture starts");
        check(!host.updateControllerInput(physical), "Physical input cannot race the worker ready handshake");
        check(waitFor([&] { return host.status().fresh; }), "Controller fixture has a fresh frame");
        check(!host.latest().controller, "Older frames without input metadata remain valid for preview");
        const auto pid=host.status().processId;
        const auto invalidTime=WorkerHost::monotonicNs();
        check(!host.updateControllerInput({invalidTime,invalidTime,0,true,false}) && host.status().controllerSentSequence==0,
              "A positive press timestamp without a generation is rejected locally, including released input");
        physical.connected=physical.squareHeld=true; physical.pressGeneration=1;
        physical.receivedNs=physical.pressNs=WorkerHost::monotonicNs();
        check(host.updateControllerInput(physical), "Fresh physical Square hold is sent");
        check(waitFor([&] { return host.latest().controller && host.latest().controller->sequence==1; }), "Frame identifies the input snapshot used by Python");
        check(host.latest().controller->squareHeld && host.latest().controller->fresh && host.latest().controller->pressNs==physical.pressNs,
              "Physical hold identity and precise edge timestamp survive IPC");
        check(host.updateControllerInput(physical) && host.status().controllerSentSequence==1, "Identical source snapshots are not re-stamped or resent");
        auto invalid=physical; invalid.pressGeneration=0;
        check(!host.updateControllerInput(invalid), "Regressing press generation cannot replace a physical hold");
        invalid=physical; invalid.receivedNs+=1'000'000'000;
        check(!host.updateControllerInput(invalid), "Future source timestamps cannot create fresh input");
        invalid=physical; invalid.pressNs=physical.receivedNs+1;
        check(!host.updateControllerInput(invalid), "A press cannot be newer than its native sample");
        check(host.status().controllerSentSequence==1 && host.state()==WorkerState::Running, "Rejected local input preserves sequence and the vision session");
        physical.receivedNs=physical.pressNs=WorkerHost::monotonicNs(); physical.pressGeneration=3;
        check(host.updateControllerInput(physical), "A newer generation may skip a coalesced release and press");
        check(host.updateSettings({{"delay_ms",-15}}), "Live settings share the input pipe independently");
        check(waitFor([&] { return host.status().settingsAppliedRevision==1 && host.latest().controller && host.latest().controller->pressGeneration==3; }),
              "Settings acknowledgement and current physical generation arrive together");
        check(host.status().settingsRequestedRevision==1 && host.status().controllerSentSequence==2 && host.status().processId==pid,
              "Controller updates do not reset the process or settings revision namespace");
        QElapsedTimer age; age.start();
        check(waitFor([&] { return age.elapsed()>90; }), "Controller freshness interval elapses");
        check(host.status().fresh && host.latest().controller && !host.latest().controller->fresh && !host.latest().controller->squareHeld,
              "Controller metadata expires before the longer preview lease");
        check(host.updateControllerInput(physical), "An expired repeated source sample can clear the physical hold");
        check(waitFor([&] { return host.latest().controller && !host.latest().controller->connected; }), "Expired source input is sent as unavailable without renewing its timestamp");
        check(host.latest().controller->receivedNs==0 && host.latest().controller->pressNs==0 && host.latest().controller->pressGeneration==3,
              "Unavailable input clears times while retaining hold generation");
        stopAndCheck(host);
        check(!host.updateControllerInput(physical), "Physical input cannot restore a stopped worker");
    }
    {
        WorkerHost host; check(host.start(fixture(directory.path(),"controller_normal")), "Input coalescing fixture starts");
        check(waitFor([&] { return host.status().fresh; }), "Input coalescing fixture is ready");
        for (quint64 generation=1;generation<=300;++generation) {
            const auto now=WorkerHost::monotonicNs();
            check(host.updateControllerInput({now,now,generation,true,true}), "Latest physical snapshot can replace an unsent snapshot");
        }
        check(host.status().controllerSentSequence<100, "Input bursts keep a bounded pipe queue instead of enqueueing every state");
        check(host.updateSettings({{"delay_ms",10}}), "Input backpressure leaves room for settings");
        check(waitFor([&] { return host.status().settingsAppliedRevision==1 && host.latest().controller && host.latest().controller->pressGeneration==300; }),
              "Latest press generation survives coalescing with concurrent settings");
        check(host.status().controllerSentSequence<100 && host.status().settingsRequestedRevision==1, "Coalesced input and settings keep independent counters");
        for (quint64 generation=301;generation<=600;++generation) {
            const auto now=WorkerHost::monotonicNs();
            check(host.updateControllerInput({now,now,generation,true,true}), "Input can be pending when Stop is requested");
        }
        const auto sentBeforeStop=host.status().controllerSentSequence;
        stopAndCheck(host);
        check(host.status().controllerSentSequence==sentBeforeStop, "Stop discards the latest pending controller state before pipe-drain callbacks can send it");
        check(host.start(fixture(directory.path(),"controller_normal")), "Controller fixture can restart after a queued-input stop");
        check(host.status().controllerSentSequence==0, "Restart resets the input command sequence without replaying a pending hold");
        check(waitFor([&] { return host.status().fresh; }) && !host.latest().controller, "A new worker starts with no inherited physical input");
        stopAndCheck(host);
    }
    {
        WorkerHost host; check(host.start(fixture(directory.path(),"controller_lease")), "Input-only lease fixture starts");
        check(waitFor([&] { return host.status().fresh; }), "Input-only fixture initially supplies a vision frame");
        const auto pressNs=WorkerHost::monotonicNs();
        QElapsedTimer elapsed; elapsed.start();
        while (elapsed.elapsed()<300) {
            const auto now=WorkerHost::monotonicNs();
            check(host.updateControllerInput({now,pressNs,1,true,true}), "Fresh physical samples continue without vision results");
            QCoreApplication::processEvents(QEventLoop::AllEvents,5); QThread::msleep(10);
        }
        check(host.state()==WorkerState::Running && !host.status().fresh && !host.latest().sequence,
              "Controller input cannot renew the vision frame lease");
        stopAndCheck(host);
    }
    for (const auto scenario : {"controller_bad_sequence","controller_bad_generation","controller_bad_future","controller_bad_press",
                               "controller_bad_fresh","controller_bad_extra","controller_bad_type"}) {
        WorkerHost host; check(host.start(fixture(directory.path(),scenario)), "Malformed physical metadata fixture starts");
        check(waitFor([&] { return host.status().fresh; }), "Malformed metadata fixture is ready");
        const auto now=WorkerHost::monotonicNs();
        check(host.updateControllerInput({now,now,1,true,true}), "Malformed response follows a real physical input command");
        check(waitFor([&] { return host.state()==WorkerState::Fault; }), "Malformed or unrequested input metadata faults the worker");
        check(!host.latest().sequence, "Invalid physical metadata clears feedback");
        host.stop(); check(waitFor([&] { return host.state()==WorkerState::Stopped; }), "Bad metadata worker stops cleanly");
    }
    for (const auto scenario : {"settings_future","settings_zero","settings_fractional","settings_string","settings_extra"}) {
        WorkerHost host; check(host.start(fixture(directory.path(),scenario)), "Bad settings acknowledgement fixture starts");
        check(waitFor([&] { return host.status().fresh; }) && host.updateSettings({}), "Bad acknowledgement follows a real update request");
        check(waitFor([&] { return host.state()==WorkerState::Fault; }), "Malformed or unrequested acknowledgement faults the worker");
        check(host.status().settingsAppliedRevision==0 && !host.latest().sequence, "Invalid acknowledgement cannot publish an applied revision or keep feedback");
        host.stop(); check(waitFor([&] { return host.state()==WorkerState::Stopped; }), "Invalid acknowledgement worker stops cleanly");
    }
    for (const auto scenario : {"invalid_length", "future", "oversize_feedback", "oversize_preview", "preview_too_wide", "preview_too_tall", "preview_async_future", "preview_async_sequence", "preview_async_missing", "bad_hex", "bad_jpeg", "fractional_sequence", "bad_version", "crash", "stale",
                               "preview_binary_length", "preview_binary_short", "preview_binary_empty", "preview_binary_large",
                               "preview_binary_header_limit", "preview_binary_mixed", "preview_binary_missing", "preview_binary_control",
                               "preview_binary_corrupt", "preview_binary_too_wide", "preview_binary_future",
                               "ns_future", "ns_negative", "ns_fractional", "ns_string", "ns_bool", "ns_null", "ns_overflow", "settings_unsolicited"}) {
        WorkerHost host; check(host.start(fixture(directory.path(), scenario)), "Fault fixture launches");
        check(waitFor([&] { return host.state() == WorkerState::Fault; }), "Malformed, stopped or stale worker is faulted");
        check(!host.status().fresh && !host.latest().sequence && host.latest().feedback.isEmpty(), "Fault clears result and feedback");
        host.stop(); check(waitFor([&] { return host.state() == WorkerState::Stopped; }), "Faulted process can be stopped cleanly");
    }
    {
        WorkerHost host; check(host.start(fixture(directory.path(), "hang")), "Unresponsive fixture launches");
        check(waitFor([&] { return host.status().fresh; }), "Unresponsive fixture supplied its initial result");
        check(waitFor([&] { return !host.status().fresh; }, 600), "Result expires at 250 ms without renewing the worker lease");
        check(host.state() == WorkerState::Running && !host.latest().sequence, "Expired feedback is unavailable before the one-second watchdog faults");
        stopAndCheck(host);
    }
#ifdef _WIN32
    {
        WorkerHost host; check(host.start(fixture(directory.path(), "child")), "Descendant lifetime fixture launches");
        check(waitFor([&] { return host.status().fresh; }), "Worker created a descendant inside its job");
        const auto bytes = host.latest().feedback;
        check(bytes.size() == 8, "Test child process ID was received");
        const auto pid = qFromLittleEndian<quint64>(bytes.constData());
        HANDLE child = OpenProcess(SYNCHRONIZE, FALSE, static_cast<DWORD>(pid)); check(child != nullptr, "Test descendant is alive");
        check(WaitForSingleObject(child, 0) == WAIT_TIMEOUT, "Descendant is running before worker shutdown");
        stopAndCheck(host);
        // Job-close termination is asynchronous for each process. The parent
        // can signal before its descendant, especially on a loaded CI runner.
        // Keep a bounded deadline well below the fixture's 30-second lifetime:
        // an escaped or leaked child must still fail this check.
        const auto childExit=WaitForSingleObject(child, 2500);
        CloseHandle(child);
        check(childExit == WAIT_OBJECT_0, "Worker job termination completes for its descendant within 2.5 seconds");
    }
#endif
    std::cout << "PASS: " << checks << " CV host protocol and lifecycle checks (test fixtures only).\n";
}
