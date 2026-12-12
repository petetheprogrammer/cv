#include "app/cv_window.h"
#include "app/aim_controls.h"
#include "app/swing_controls.h"
#include <QComboBox>
#include <QApplication>
#include <QBuffer>
#include <QCheckBox>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QDockWidget>
#include <QDialog>
#include <QTabWidget>
#include <QDir>
#include <QMainWindow>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QImage>
#include <QJsonDocument>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QStackedWidget>
#include <QKeyEvent>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QSlider>
#include <QScrollArea>
#include <QScrollBar>
#include <QToolButton>
#include <QWheelEvent>
#include <QTemporaryDir>
#include <QThread>
#include <QtEndian>
#include <cstdlib>
#include <atomic>
#include <iostream>
#include <mutex>
#include <thread>
#ifdef _WIN32
#include <io.h>
#include <fcntl.h>
#endif

using apollo::app::CvWindow;
using namespace apollo::cv;
namespace {
int checks{};
QSize fixtureSize{1920,1080};
qint64 fixtureVisionRevision{};
void check(bool value,const char* message) {
    ++checks;
    if (!value) { std::cerr<<"FAIL: "<<message<<'\n'; std::exit(1); }
}
template<class Predicate> bool waitFor(Predicate predicate,int timeout=2500) {
    QElapsedTimer timer; timer.start();
    while (!predicate() && timer.elapsed()<timeout) {
        QCoreApplication::processEvents(QEventLoop::AllEvents,5); QThread::msleep(1);
    }
    QCoreApplication::processEvents(QEventLoop::AllEvents,5);
    return predicate();
}
QByteArray packet(const QJsonObject& value) {
    const auto json=QJsonDocument(value).toJson(QJsonDocument::Compact);
    QByteArray prefix(4,'\0'); qToLittleEndian<quint32>(json.size(),prefix.data()); return prefix+json;
}
void emitBytes(const QByteArray& bytes) { std::cout.write(bytes.constData(),bytes.size()); std::cout.flush(); }
QJsonObject sample(quint64 sequence,const QJsonObject& settings={},QJsonObject controller={}) {
    QImage image(fixtureSize,QImage::Format_RGB32); image.fill(settings.contains("marker")?Qt::red:Qt::black);
    QBuffer buffer; buffer.open(QIODevice::WriteOnly); image.save(&buffer,"JPEG");
    const auto now=WorkerHost::monotonicMs();
    // Feedback is bounded to 255 bytes. The fixture echoes only the aim fields
    // under test; a model's temporary absolute path is not a feedback payload.
    const auto echoed=settings.contains("swing_timing_ms")?QJsonObject{
        {"swing_timing_ms",settings.value("swing_timing_ms")},{"swing_pitch_box",settings.value("swing_pitch_box")},
        {"swing_strikes_only",settings.value("swing_strikes_only")}}:
        settings.contains("aim_y")?QJsonObject{{"aim_y",settings.value("aim_y")},
        {"aim_revision",settings.value("aim_revision")},{"aim_button",settings.value("aim_button")},
        {"aim_strength",settings.value("aim_strength")},
        {"aim_smoothing_ms",settings.value("aim_smoothing_ms")},
        {"recoil",QJsonArray{settings.value("aim_recoil_enabled"),settings.value("aim_recoil_x"),settings.value("aim_recoil_y")}},
        {"aim_team_filter",settings.value("aim_team_filter")},
        {"aim_deadzone",settings.value("aim_deadzone")},{"aim_settle_px",settings.value("aim_settle_px")}}:settings;
    const QJsonObject feedback{{"session",117},{"settings",echoed}};
    QJsonObject result{{"version",1},{"event","frame"},{"sequence",static_cast<qint64>(sequence)},
        {"visionRevision",fixtureVisionRevision},
        {"capturedMs",static_cast<qint64>(now)},{"completedMs",static_cast<qint64>(now)},
        {"capturedNs",static_cast<qint64>(WorkerHost::monotonicNs())},
        {"processingMs",0.25},{"width",fixtureSize.width()},{"height",fixtureSize.height()},
        {"previewJpegBase64",QString::fromLatin1(buffer.data().toBase64())},
        {"feedbackHex",QString::fromLatin1(QJsonDocument(feedback).toJson(QJsonDocument::Compact).toHex())}};
    if (!controller.isEmpty()) {
        const auto received=static_cast<quint64>(controller.value("receivedNs").toInteger());
        const auto preciseNow=WorkerHost::monotonicNs();
        const bool fresh=controller.value("connected").toBool() && received &&
            (received>preciseNow || preciseNow-received<WorkerHost::maximumControllerAgeNs);
        controller["fresh"]=fresh;
        if (!fresh) controller["squareHeld"]=false;
        result["controller"]=controller;
    }
    return result;
}
// This local protocol fixture opens no camera, Python runtime or Titan device.
int fakeWorker() {
#ifdef _WIN32
    _setmode(_fileno(stdout),_O_BINARY); _setmode(_fileno(stdin),_O_BINARY);
#endif
    std::string input;
    if (!std::getline(std::cin,input)) return 20;
    const auto start=QJsonDocument::fromJson(QByteArray::fromStdString(input)).object();
    if (start.value("command").toString()!="start") return 21;
    fixtureSize=QSize(start.value("width").toInt(1920),start.value("height").toInt(1080));
    auto currentSettings=start.value("settings").toObject();
    for (int i=0; i<60; ++i) std::cerr << "Worker diagnostic " << i << '\n';
    std::cerr.flush();
    emitBytes(packet({{"version",1},{"event","ready"},{"pythonVersion","3.12.10"},{"opencvVersion","UI test fixture"}})+
              packet(sample(1,currentSettings)));
    std::mutex outputMutex;
    quint64 sequence{1};
    QJsonObject currentController;
    // Continue supplying fresh frames during the UI debounce, like a live
    // worker. The test must not depend on completing every assertion in 250 ms.
    std::jthread heartbeat([&](std::stop_token stop) {
        while (!stop.stop_requested()) {
            QThread::msleep(20);
            const std::lock_guard lock(outputMutex);
            if (!stop.stop_requested()) emitBytes(packet(sample(++sequence,currentSettings,currentController)));
        }
    });
    qint64 previousRevision{},previousControllerSequence{};
    while (std::getline(std::cin,input)) {
        const auto command=QJsonDocument::fromJson(QByteArray::fromStdString(input)).object();
        if (command.value("command").toString()=="stop") {
            heartbeat.request_stop();
            const std::lock_guard lock(outputMutex);
            emitBytes(packet(sample(++sequence))+packet({{"version",1},{"event","stopped"}})); return 0;
        }
        if (command.value("command").toString()=="controller") {
            const auto inputSequence=command.value("sequence").toInteger();
            if (command.size()!=8 || command.value("version").toInt()!=1 || inputSequence<=previousControllerSequence) return 23;
            previousControllerSequence=inputSequence;
            const std::lock_guard lock(outputMutex);
            currentController=command; currentController.remove("version"); currentController.remove("command");
            currentController["fresh"]=false; // sample evaluates freshness at processing time.
            emitBytes(packet(sample(++sequence,currentSettings,currentController)));
            continue;
        }
        const auto revision=command.value("revision").toInteger();
        if(command.value("command").toString()=="vision") {
            const std::lock_guard lock(outputMutex);
            fixtureVisionRevision=revision;
            currentSettings=command.value("settings").toObject();
            emitBytes(packet({{"version",1},{"event","vision_state"},{"revision",revision},
                {"running",!command.value("scriptPath").toString().isEmpty()},{"error",""}}));
            continue;
        }
        if (command.size()!=4 || command.value("version").toInt()!=1 || command.value("command").toString()!="settings" ||
            !command.value("settings").isObject() || revision<=previousRevision) return 22;
        previousRevision=revision;
        const std::lock_guard lock(outputMutex);
        currentSettings=command.value("settings").toObject();
        emitBytes(packet({{"version",1},{"event","settings_applied"},{"revision",revision}})+
                  packet(sample(++sequence,currentSettings,currentController)));
    }
    return 0;
}
WorkerConfig fixture(const QString& directory) {
    WorkerConfig config;
    config.pythonExecutable=QCoreApplication::applicationFilePath(); config.workerPath=config.pythonExecutable;
    config.apiPath=directory; config.scriptPath=directory+"/green_meter.py"; config.deviceIndex=0;
    config.settings={{"delay_ms",20}};
    return config;
}
}

int previewRoundTrip(const QString& root) {
    QTemporaryDir directory;
    check(directory.isValid(), "Round-trip workspace exists");
    QMainWindow workspace;
    CvWindow window(directory.path(), &workspace, [] { return CaptureDevices{}; });
    workspace.setCentralWidget(&window);
    auto* dock = new QDockWidget("Live view", &workspace);
    dock->setWidget(window.videoPanel());
    workspace.addDockWidget(Qt::RightDockWidgetArea, dock);
    window.followPreviewDock(dock);
    auto* preview = dock->findChild<QLabel*>("cvPreview");
    workspace.resize(1100, 800);
    workspace.show();
    WorkerConfig config;
    config.pythonExecutable = root + "/.deps/ApolloPython/Scripts/python.exe";
    config.workerPath = config.scriptPath = root + "/tests/integration/cv_preview_worker.py";
    config.apiPath = root + "/python";
    config.deviceIndex = 0;
    // Synthetic capture runs around 25 Hz. Request 60 so ordinary delivery
    // jitter is well below the display interval margin.
    config.fps = 60;
    auto& host = window.workerHost();
    bool sawPreviewRequest{};
    window.onFrame = [&](const FrameResult& frame) {
        if (frame.feedback=="shown") sawPreviewRequest = true;
    };
    check(host.start(config), "Launch the real Python worker using the offline capture adapter");
    const auto displayed = [&] {
        const auto frame = host.latest();
        // The newest feedback can be from a non-display frame. Check the
        // preview request and image independently across that handoff.
        return sawPreviewRequest && !frame.previewJpeg.isEmpty() &&
               frame.previewSequence>0 && frame.previewSequence<frame.sequence && !preview->pixmap().isNull();
    };
    if (!waitFor(displayed, 12000)) {
        std::cerr << host.status().detail.toStdString() << '\n' << host.status().standardError.toStdString() << '\n';
        check(false, "Python JPEG, source sequence and feedback reach Qt");
    }
    const auto pid = host.status().processId;
    const auto first = host.latest().sequence;
    const auto image = preview->pixmap().toImage();
    const auto pixel = image.pixelColor(image.width()/2, image.height()/2);
    check(qAbs(pixel.red()-220)<5 && qAbs(pixel.green()-75)<5 && qAbs(pixel.blue()-18)<5,
          "Decoded test image retains the original colors");
    dock->hide();
    check(waitFor([&] {
        const auto frame = host.latest();
        return frame.sequence>first+8 && frame.feedback=="hidden" && frame.previewJpeg.isEmpty();
    }, 5000), "Hiding the dock suspends image delivery while fresh feedback advances");
    sawPreviewRequest = false;
    dock->show();
    check(waitFor(displayed, 5000) && host.status().processId==pid,
          "Reopening the dock resumes image delivery on the same worker");
    auto* resources = new QDockWidget("Resources", &workspace);
    resources->setWidget(new QWidget);
    workspace.addDockWidget(Qt::RightDockWidgetArea, resources);
    workspace.tabifyDockWidget(dock, resources);
    resources->show();
    resources->raise();
    check(waitFor([&] {
        const auto frame = host.latest();
        return frame.feedback=="hidden" && frame.previewJpeg.isEmpty();
    }, 5000), "Covering Live view with the Resources tab pauses JPEG work");
    sawPreviewRequest = false;
    dock->raise();
    check(waitFor(displayed, 5000) && host.status().processId==pid,
          "Switching back to Live view restores display without restarting capture");
    window.stopForClose();
    check(waitFor([&] { return host.state()==WorkerState::Stopped; }, 3500) && !host.latest().sequence,
          "The worker closes without leaving a frame available");
    return 0;
}

int main(int argc,char** argv) {
    if (argc>1 && QString::fromLocal8Bit(argv[1])=="-I") {
        QCoreApplication application(argc,argv); return fakeWorker();
    }
    qputenv("QT_QPA_PLATFORM","offscreen");
    QApplication application(argc,argv);
    if (argc==3 && QString::fromLocal8Bit(argv[1])=="--preview-roundtrip")
        return previewRoundTrip(QString::fromLocal8Bit(argv[2]));
    {
        QTemporaryDir directory;QSettings saved(directory.filePath("cv.ini"),QSettings::IniFormat);
        saved.setValue("aim/strength",37);saved.setValue("aim/teamFilter","red_blue");
        saved.setValue("aim/lead",17);saved.setValue("remotePlay/aim/lead",23);
        apollo::app::AimControls controls(saved);controls.useManagedModels();
        auto* game=controls.findChild<QComboBox*>("aimGame");auto* strength=controls.findChild<QSpinBox*>("aimstrength");
        auto* lead=controls.findChild<QSpinBox*>("aimlead");
        const QJsonArray games{QJsonObject{{"target","overwatch"},{"name","Overwatch"}},QJsonObject{{"target","bo7"},{"name","Call of Duty: Black Ops 7"}}};
        controls.setGames(games);
        check(controls.findChild<QWidget*>("aimModelGroup")->isHidden()&&!controls.findChild<QWidget*>("aimGameGroup")->isHidden(),"Managed Aim replaces file picker with game selector");
        check(controls.gameTarget()=="overwatch"&&strength->value()==37&&lead->value()==17&&controls.settings()["aim_team_filter"]=="red_blue","Existing tuning migrates once into Overwatch");
        check(controls.settings()["aim_model"].toString().isEmpty()&&!controls.enabled(),"Legacy model and enabled state are never trusted as a managed assignment");
        controls.setRemotePlay(true);check(lead->value()==23,"Migrated Remote Play timing stays separate");lead->setValue(31);
        game->setCurrentIndex(game->findData("bo7"));
        check(controls.gameTarget()=="bo7"&&strength->value()==20&&lead->value()==0&&controls.settings()["aim_team_filter"]=="off","New game starts with independent defaults and no Overwatch team filter");
        strength->setValue(62);lead->setValue(8);controls.setRemotePlay(false);check(lead->value()==0,"New game also separates Titan timing");lead->setValue(9);
        game->setCurrentIndex(game->findData("overwatch"));check(strength->value()==37&&lead->value()==17,"Switching back restores Overwatch Titan tuning");
        controls.setRemotePlay(true);check(lead->value()==31,"Switching back restores per-game Remote Play tuning");
        controls.setGameSelectionLocked(true);controls.setGames(QJsonArray{games[1]});
        check(!game->isEnabled()&&controls.gameTarget()=="overwatch","Late catalog cannot switch games during startup or running vision");
        controls.setGameSelectionLocked(false);controls.setGames(QJsonArray{QJsonObject{{"target","../private"},{"name","Invalid"}}});
        check(controls.gameTarget()=="overwatch"&&game->findData("../private")<0,"Malformed game identities cannot become settings paths");
        controls.setGames(QJsonArray{games[1]});check(controls.gameTarget().isEmpty()&&controls.settings()["aim_model"].toString().isEmpty(),"Removed assignment clears game without silently selecting a different game");
        game->setCurrentIndex(game->findData("bo7"));check(strength->value()==62&&lead->value()==8,"Existing BO7 settings survive catalog removal of another game");
        saved.sync();apollo::app::AimControls reopened(saved);reopened.useManagedModels();reopened.setGames(games);
        check(reopened.gameTarget()=="bo7"&&reopened.settings()["aim_strength"].toInt()==62&&reopened.settings()["aim_lead_ms"].toInt()==9&&!reopened.enabled(),"Reopening restores last game and its Titan profile without arming");
        check(saved.value("aim/strength").toInt()==37&&saved.value("remotePlay/aim/lead").toInt()==23,"Owner local settings remain untouched by customer game profiles");
        apollo::app::AimControls starting(saved);starting.useManagedModels();starting.onGamesRequested=[]{};
        starting.setGameSelectionLocked(true,true);starting.requestGames();
        check(starting.gamesPending(),"initial game request has a visible pending state");
        starting.setGameSelectionLocked(true,true);starting.setGames(games);
        check(!starting.gamesPending()&&starting.gameTarget()=="bo7"&&!starting.findChild<QComboBox*>("aimGame")->isEnabled(),"Start vision can finish initial game discovery while user switching stays locked");
    }
    {
        QTemporaryDir directory;bool owns=false;int entries=0;
        CvWindow window(directory.path(),nullptr,[]{return CaptureDevices{};});
        window.swingMenuAccessValid=[]{return true;};
        window.setPitchingControls(new QWidget,[&](bool active){owns=active;if(active){++entries;window.stopForPitching();}});
        window.showPitchingControls();QApplication::processEvents();
        auto* menu=window.findChild<QDialog*>("cvSwingSettingsWindow");auto* modes=window.findChild<QTabWidget*>("swingModeTabs");
        check(menu->isVisible()&&modes->currentIndex()==1&&owns,"real capture handoff preserves pitching tab and ownership");
        check(entries<=2&&!window.titanFeedbackEnabled()&&!window.swingControls().enabled(),"mode entry never recursively closes menu or arms batting");
        modes->setCurrentIndex(0);check(!owns&&menu->isVisible(),"batting return preserves the same menu");
        window.stopForClose();check(!menu->isVisible()&&!owns,"actual app close still hides menu and disarms");
        window.setPitchingControls(nullptr,{});
    }

    {
        QTemporaryDir embedded;
        QDir(embedded.path()).mkpath("python-runtime");
        QFile executable(embedded.filePath("python-runtime/apollo_python.exe"));
        check(executable.open(QIODevice::WriteOnly),"create embedded runtime UI fixture");executable.write("inert fixture");executable.close();
        QFile index(embedded.filePath("compiled-python.json"));
        check(index.open(QIODevice::WriteOnly),"create embedded module UI index");
        index.write(R"({"schema":2,"executable":{"file":"python-runtime/apollo_python.exe"},"modules":[{"file":"scripts/cv/mlb_auto_swing.py"}]})");index.close();
        const auto path=embedded.filePath("scripts/cv/mlb_auto_swing.py");
        CvWindow window(embedded.path(),nullptr,[]{return CaptureDevices{};});
        window.selectScript(path);
        check(window.selectedScriptPath()==path,"vision controls select an embedded script without a loose file");
        check(window.paidProduct()=="auto-swing","embedded script retains matching product licensing");
    }
    {
        QTemporaryDir transportDirectory;QSettings saved(transportDirectory.filePath("cv.ini"),QSettings::IniFormat);
        saved.setValue("meterDelayMs",20);saved.setValue("aim/lead",17);saved.setValue("aim/smoothing",44);saved.sync();
        CvWindow window(transportDirectory.path(),nullptr,[]{return CaptureDevices{};});
        window.setRemotePlay(true);
        check(window.meterTimingMs()==0&&window.aimControls().settings()["aim_lead_ms"].toInt()==0,"Remote mode does not inherit Titan timing");
        window.findChild<QSpinBox*>("cvMeterDelay")->setValue(31);
        auto* releasePoint=window.findChild<QSpinBox*>("cvMeterReleasePercent");
        check(releasePoint&&releasePoint->value()==100,"Remote release point keeps compatible full-bar default");
        releasePoint->setValue(40);
        window.aimControls().findChild<QSpinBox*>("aimlead")->setValue(22);
        window.setRemotePlay(false);
        check(window.meterTimingMs()==20&&window.aimControls().settings()["aim_lead_ms"].toInt()==17&&window.aimControls().settings()["aim_smoothing_ms"].toInt()==44,"Returning to Titan restores its timing");
        check(releasePoint->value()==100,"Titan release point does not inherit Remote calibration");
        window.setRemotePlay(true);
        check(window.meterTimingMs()==31&&window.aimControls().settings()["aim_lead_ms"].toInt()==22&&!window.aimControls().enabled()&&!window.titanFeedbackEnabled(),"Remote timing restores without enabling output");
        check(releasePoint->value()==40,"Remote release point restores without enabling output");
    }
    // The offscreen Windows plugin has no system font database. Load the same
    // installed UI face explicitly so visual evidence is legible, not tofu.
    if(qEnvironmentVariableIsSet("APOLLO_MENU_SCREENSHOT")){
        const auto font=qEnvironmentVariable("WINDIR")+"/Fonts/segoeui.ttf";
        check(QFontDatabase::addApplicationFont(font)>=0,"load installed UI font for menu screenshot");
        for(const auto* face:{"segoeuib.ttf","seguisb.ttf"}) {
            const auto path=qEnvironmentVariable("WINDIR")+"/Fonts/"+face;
            if(QFileInfo::exists(path))QFontDatabase::addApplicationFont(path);
        }
        application.setFont(QFont("Segoe UI",9));
    }
    {
        QTemporaryDir settingsDirectory;
        {
            CvWindow window(settingsDirectory.path(),nullptr,[] {return CaptureDevices{};});
            window.findChild<QPushButton*>("cvSettingsToggle")->click();
            auto* dialog=window.findChild<QDialog*>("cvScriptSettingsWindow");
            dialog->resize(570,540);
            window.stopForClose(); // Closing Apollo also saves an open controls window.
        }
        CvWindow reopened(settingsDirectory.path(),nullptr,[] {return CaptureDevices{};});
        reopened.findChild<QPushButton*>("cvSettingsToggle")->click();
        auto* restored=reopened.findChild<QDialog*>("cvScriptSettingsWindow");
        check(restored->size()==QSize(570,540),"Resizing script controls survives closing and reopening Apollo");
    }
    QTemporaryDir directory; check(directory.isValid(),"UI fixture workspace exists");
    QFile script(directory.filePath("green_meter.py")); check(script.open(QIODevice::WriteOnly),"UI test script placeholder can be created");
    script.write("# Test fixture; never imported.\n"); script.close();
    QFile fishingScript(directory.filePath("minecraft_fishing.py"));
    check(fishingScript.open(QIODevice::WriteOnly),"Legacy fishing script placeholder can be created");
    fishingScript.write("# Test fixture; never imported.\n"); fishingScript.close();
    {
        QTemporaryDir startupDirectory;
        QFile selected(startupDirectory.filePath("aim_engine.py"));
        check(selected.open(QIODevice::WriteOnly),"Create one-click startup script");selected.write("# inert IPC fixture\n");selected.close();
        QFile other(startupDirectory.filePath("other.py"));
        check(other.open(QIODevice::WriteOnly),"Create alternative startup script");other.write("# inert IPC fixture\n");other.close();
        std::atomic<bool> sameSource{true};
        int captures=0,receiverCalls=0;
        CvWindow window(startupDirectory.path(),nullptr,[&]{return CaptureDevices{{{0,"Test capture",sameSource?"camera-A":"camera-B"}}, {}};},[&]{++captures;return fixture(startupDirectory.path());});
        window.selectScript(selected.fileName());
        auto& host=window.workerHost();
        auto* start=window.findChild<QPushButton*>("cvStart");
        auto* stop=window.findChild<QPushButton*>("cvStop");
        auto* sources=window.findChild<QComboBox*>("cvCaptureSource");
        auto* status=window.findChild<QLabel*>("cvStatus");
        auto* progress=window.findChild<QWidget*>("cvStartupProgress");
        auto* progressMessage=progress->findChild<QLabel*>("startupProgressMessage");
        auto* progressBar=progress->findChild<QProgressBar*>("startupProgressBar");
        auto* cancelStartup=progress->findChild<QPushButton*>("cancelStartup");
        check(progress->isHidden(),"Idle scripts do not show a loading indicator");
        check(waitFor([&]{return sources->count()&&sources->currentData().toInt()==0&&sources->isEnabled();}),"Cold startup discovers its capture source");
        check(start->isEnabled() && host.state()==WorkerState::Stopped,"Start vision is available before capture starts");
        auto access=apollo::app::VisionPreparation::Pending;
        auto receiver=apollo::app::VisionPreparation::Pending;
        window.authorizeVisionStart=[&](const QString& path){check(path==selected.fileName(),"Authorize the selected startup script");return apollo::app::VisionPreparation{access,"Checking test license..."};};
        window.prepareVisionStart=[&](const QString& path){
            ++receiverCalls;check(path==selected.fileName()&&host.status().fresh,"Receiver preparation follows the correct script and fresh capture");
            return apollo::app::VisionPreparation{receiver,"Preparing test slot 1...",70};
        };
        start->click();
        check(!start->isEnabled()&&stop->isEnabled()&&!captures&&!receiverCalls,"Pending authorization offers Stop without opening capture or touching Titan");
        check(!progress->isHidden()&&!progressBar->isHidden()&&progressBar->text()=="0%"&&
            progressMessage->text().contains("Checking test license")&&progressMessage->text().contains("No action is needed"),
            "Aim access starts at zero with a wait instruction");
        access=apollo::app::VisionPreparation::Ready;
        check(waitFor([&]{return receiverCalls>0;}),"One click starts capture and reaches receiver preparation after the asynchronous lease");
        check(captures==1&&!host.status().visionRunning&&!host.status().visionPending,"Vision waits for the receiver without opening capture twice");
        check(progressMessage->text().contains("Preparing test slot 1")&&progressBar->text()=="70%","Aim progress advances with receiver preparation");
        receiver=apollo::app::VisionPreparation::Ready;
        check(waitFor([&]{return host.status().visionRunning&&!host.status().visionPending;}),"The same click loads vision after receiver confirmation");
        check(host.configuration().scriptPath==selected.fileName()&&!window.titanFeedbackEnabled(),"The intended script runs with automatic output off");
        check(waitFor([&]{return !progress->isHidden()&&progressBar->text()=="100%";}),"Ready Aim Engine shows completion");
        check(waitFor([&]{return progress->isHidden();}),"Completed startup removes the loading indicator");
        auto outputReadiness=apollo::app::VisionPreparation{apollo::app::VisionPreparation::Pending,"Waiting for Titan controller input..."};
        window.outputPreparation=[&]{return outputReadiness;};
        check(waitFor([&]{return !progress->isHidden()&&progressMessage->text().contains("Waiting for Titan controller input");}),
            "Controller readiness remains visible after the model has loaded");
        check(!progressBar->isHidden()&&progressBar->text()=="95%"&&!cancelStartup->isHidden()&&!window.titanFeedbackEnabled(),
            "Waiting for controller input offers cancellation without enabling output");
        outputReadiness={apollo::app::VisionPreparation::Failed,"Controller disconnected. Reconnect Titan and try again."};
        check(waitFor([&]{return progressMessage->text().contains("Reconnect Titan")&&progressBar->isHidden();}),
            "A connection failure replaces animation with its actionable error");
        check(!progress->isHidden()&&!progressMessage->text().contains("No action is needed")&&cancelStartup->isHidden(),
            "Failed startup never tells the user to keep waiting");
        outputReadiness={};
        check(waitFor([&]{return progress->isHidden();}),"Recovered controller readiness clears the message");
        stop->click();check(waitFor([&]{return !host.status().visionPending&&host.status().fresh;}),"Stopping active vision retains live capture");
        start->click();check(host.status().visionPending&&stop->isEnabled(),"Stop remains available during model loading");
        check(!progress->isHidden()&&progressBar->text()=="80%"&&progressMessage->text().contains("Loading the vision model"),"Aim model initialization has its own progress stage");
        cancelStartup->click();check(waitFor([&]{return host.state()==WorkerState::Stopped&&progress->isHidden();}),"Cancel startup stops a pending model load and clears progress");
        check(!host.status().visionRunning&&!host.status().visionPending,"A late model acknowledgement cannot revive cancelled vision");
        access=apollo::app::VisionPreparation::Pending;start->click();stop->click();access=apollo::app::VisionPreparation::Ready;
        QElapsedTimer idle;idle.start();check(waitFor([&]{return idle.elapsed()>180;}),"Observe a full cancellation timer interval");
        check(captures==1&&host.state()==WorkerState::Stopped&&!stop->isEnabled(),"A late license response cannot revive a stopped startup");
        access=apollo::app::VisionPreparation::Pending;start->click();window.selectScript(other.fileName());access=apollo::app::VisionPreparation::Ready;
        idle.restart();check(waitFor([&]{return idle.elapsed()>180;}),"Observe script-selection cancellation");
        check(captures==1&&host.state()==WorkerState::Stopped&&window.selectedScriptPath()==other.fileName(),"Script selection cancels the previous startup intent");
        window.selectScript(selected.fileName());sameSource=false;const auto calls=receiverCalls;start->click();
        check(waitFor([&]{return status->text().contains("source changed");}),"A changed camera identity is reported instead of choosing another source");
        check(captures==1&&receiverCalls==calls&&host.state()==WorkerState::Stopped,"Missing source cannot start capture or prepare a receiver");
        window.authorizeVisionStart=[&](const QString&){window.stopForAuthorizationLoss();return apollo::app::VisionPreparation{};};
        start->click();idle.restart();check(waitFor([&]{return idle.elapsed()>180;}),"Observe synchronous authorization cancellation");
        check(captures==1&&receiverCalls==calls&&host.state()==WorkerState::Stopped,"A reentrant access-loss callback wins over a ready result");
        window.stopForClose();
        window.authorizeVisionStart=[](const QString&){return apollo::app::VisionPreparation{apollo::app::VisionPreparation::Pending,"Checking access..."};};
        check(start->isEnabled(),"Start remains available after a transport-change shutdown");
        start->click();check(stop->isEnabled(),"An explicit Start opens a new request after shutdown");stop->click();
        bool productSelected=false;
        window.selectVisionProduct=[&](const QString& path){
            check(QFileInfo(path).fileName()=="mlb_auto_swing.py","MLB startup selects its own licensed product");
            productSelected=true;window.stopForAuthorizationLoss();
        };
        window.authorizeVisionStart=[&](const QString& path){
            check(productSelected&&QFileInfo(path).fileName()=="mlb_auto_swing.py","Product selection completes before MLB access is checked");
            return apollo::app::VisionPreparation{};
        };
        const auto assignedModel=startupDirectory.filePath("assigned-ball.json");
        {QFile model(assignedModel);check(model.open(QIODevice::WriteOnly),"create managed startup manifest");model.write("{\"schema\":\"apollo.aim-model/1\",\"model\":\"assigned-ball.onnx\",\"classes\":[\"ball\"]}");}
        {QFile model(startupDirectory.filePath("assigned-ball.onnx"));check(model.open(QIODevice::WriteOnly),"create inert model fixture");model.write("inert");}
        window.prepareVisionStart=[&](const QString& path){
            check(window.isSwingScript()&&path==window.selectedScriptPath()&&host.status().fresh,"MLB startup equips its script and capture before receiver preparation");
            check(window.installManagedModel("auto-swing",assignedModel,{}),"approved model is installed while vision is stopped");
            return apollo::app::VisionPreparation{};
        };
        window.swingMenuAccessValid=[]{return true;};window.startSwingVision();
        check(waitFor([&]{return host.status().visionRunning&&!host.status().visionPending;}),"Dedicated MLB Start handles product-switch cancellation and loads the correct script");
        check(window.isSwingScript()&&captures==2&&!window.swingControls().enabled(),"MLB handoff starts one capture and keeps Auto Swing off");
        check(host.configuration().settings["swing_model"].toString()==assignedModel,"worker receives the assigned model after preparation, never the previous path");
        outputReadiness={apollo::app::VisionPreparation::Pending,"Waiting for Titan controller input..."};
        auto* swingProgress=window.findChild<QWidget*>("swingStartupProgress");
        check(waitFor([&]{return !swingProgress->isHidden();}),"The dedicated Auto Swing menu also shows post-model controller loading");
        check(!window.swingControls().enabled(),"Readiness display cannot arm Auto Swing");
        if(qEnvironmentVariableIsSet("APOLLO_MENU_SCREENSHOT")) {
            auto* menu=window.findChild<QDialog*>("cvSwingSettingsWindow");
            menu->show();QCoreApplication::processEvents();
            const QDir screenshots(QFileInfo(qEnvironmentVariable("APOLLO_MENU_SCREENSHOT")).absolutePath());
            check(menu->grab().save(screenshots.filePath("swing-startup-progress.png")),"Save isolated startup progress visual evidence");
        }
        swingProgress->findChild<QPushButton*>("cancelStartup")->click();
        check(waitFor([&]{return !host.status().visionRunning&&!host.status().visionPending&&swingProgress->isHidden();}),
            "Cancel during controller readiness unloads vision and clears the MLB loading indicator");
        check(host.status().fresh&&!window.swingControls().enabled(),"Cancelling controller readiness preserves capture and leaves output off");
        window.stopForClose();check(waitFor([&]{return host.state()==WorkerState::Stopped;}),"MLB startup fixture closes cleanly");
    }
    {
        QSettings saved(directory.filePath("cv.ini"),QSettings::IniFormat);
        saved.setValue("meterDelayMs",20);
        saved.setValue("scriptSettings",QString(R"({"roi":{"x":25},"marker":"preserved","delay_ms":999})"));
        saved.sync();
    }
    {
        CvWindow window(directory.path(),nullptr,[] { return CaptureDevices{}; });
        window.selectScript(script.fileName());
        check(window.findChild<QLabel*>("titanStartupNote")->text().contains("equips slot 1")&&
            !window.findChild<QLabel*>("titanStartupNote")->isHidden(),"Titan startup destination and replacement behavior are visible");
        window.setRemotePlay(true);QApplication::processEvents();
        // Refresh is driven by the ordinary UI timer; the model/transport flow
        // must not expose a Titan programming instruction for Remote Play.
        check(waitFor([&]{return window.findChild<QLabel*>("titanStartupNote")->isHidden();}),"Remote Play hides the Titan startup notice");
        window.setRemotePlay(false);
        auto* captureStart=window.findChild<QPushButton*>("cvStartCapture");
        auto* captureStop=window.findChild<QPushButton*>("cvStopCapture");
        auto* visionStart=window.findChild<QPushButton*>("cvStart");
        auto* visionStop=window.findChild<QPushButton*>("cvStop");
        check(captureStart && captureStop && visionStart && visionStop,"Separate capture and vision controls exist");
        auto config=fixture(directory.path()); config.scriptPath.clear();
        auto& host=window.workerHost();
        check(host.start(config),"Capture can start without any script path");
        check(waitFor([&] {return host.status().fresh && visionStart->isEnabled();}),"Capture-only frames arrive and vision remains separately startable");
        const auto pid=host.status().processId;
        auto* menu=window.findChild<QDialog*>("cvSwingSettingsWindow");
        auto* swing=window.findChild<QPushButton*>("cvScript_mlb_auto_swing");
        check(swing && menu && !menu->isVisible(),"MLB menu starts locked");
        int requests=0;bool allowed=false;
        window.onSwingMenuRequested=[&]{++requests;};
        swing->click();window.completeSwingMenuRequest();
        check(requests==1 && !menu->isVisible(),"missing verifier denies direct completion and requests account access");
        window.swingMenuAccessValid=[&]{return allowed;};
        window.completeSwingMenuRequest();check(!menu->isVisible(),"denied authorization cannot open product menu");
        allowed=true;window.completeSwingMenuRequest();
        check(menu->isVisible() && !menu->isModal(),"authorized MLB opens a modeless menu");
        check(host.status().processId==pid && !host.status().visionRunning && window.selectedScriptPath()==script.fileName(),
            "opening licensed settings neither equips Python nor interrupts existing capture");
        bool pitching=false;auto* embeddedPitch=new QWidget;
        window.setPitchingControls(embeddedPitch,[&](bool active){pitching=active;});
        auto* modes=menu->findChild<QTabWidget*>("swingModeTabs");
        check(modes&&modes->count()==2&&modes->widget(1)==embeddedPitch&&!embeddedPitch->isWindow(),"pitching is a child tab in the same Auto Swing menu");
        modes->setCurrentIndex(1);check(pitching&&menu->isVisible(),"pitching tab claims exclusive output without closing menu");
        menu->close();check(!pitching&&modes->currentIndex()==0,"closing menu stops pitching and returns to unarmed batting");
        window.showPitchingControls();check(pitching&&menu->isVisible(),"pitching shortcut opens the licensed menu tab");
        allowed=false;window.lockSwingMenu();check(!pitching&&!menu->isVisible(),"lost MLB menu permission stops pitching too");
        window.showPitchingControls();check(!pitching&&!menu->isVisible(),"pitching tab cannot bypass account gate");
        allowed=true;window.completeSwingMenuRequest();check(pitching,"fresh permission completes requested pitching tab");
        modes->setCurrentIndex(0);check(!pitching,"return to batting releases pitching ownership");
        window.setPitchingControls(nullptr,{});
        auto* startMlb=menu->findChild<QPushButton*>("swingStartVision");
        check(startMlb,"licensed menu provides explicit MLB start action");
        host.authorizeScript=[](const QString&){return QString("Package license pending");};
        startMlb->click();
        check(!host.status().visionRunning && window.selectedScriptPath()==script.fileName(),"MLB start cannot replace the selected script before execution authorization");
        check(menu->isVisible(),"a blocked MLB start keeps its controls and explanation visible");
        check(window.swingControls().statusText()=="Package license pending","MLB start explains the missing execution authorization");
        host.authorizeScript={};
        auto* navigation=menu->findChild<QListWidget*>("swingNavigation");
        auto* pages=menu->findChild<QStackedWidget*>("swingPages");
        check(navigation && pages && navigation->count()==4,"MLB has four real settings sections");
        for(int i=0;i<4;++i){navigation->setCurrentRow(i);check(pages->currentIndex()==i,"sidebar switches settings pages");}
        navigation->setCurrentRow(0);
        if(qEnvironmentVariableIsSet("APOLLO_MENU_SCREENSHOT")){
            const auto destination=qEnvironmentVariable("APOLLO_MENU_SCREENSHOT");
            const QDir screenshots(QFileInfo(destination).absolutePath());
            QCoreApplication::processEvents();check(menu->grab().save(destination),"save isolated menu visual evidence");
            for(int page=1;page<4;++page) {
                navigation->setCurrentRow(page);QCoreApplication::processEvents();
                check(menu->grab().save(screenshots.filePath(QString("swing-page-%1.png").arg(page))),"save remaining Swing controls pages");
            }
            navigation->setCurrentRow(0);
            // Render actual dialogs with inert scripts and isolated settings.
            // No hardware discovery, capture, sign-in or controller output.
            QTemporaryDir previewDirectory;
            check(previewDirectory.isValid(),"isolated control previews");
            for(const auto* name:{"green_meter.py","aim_engine.py","minecraft_fishing.py"}) {
                QFile placeholder(previewDirectory.filePath(name));
                check(placeholder.open(QIODevice::WriteOnly),"create inert preview script");
                placeholder.write("# Visual preview only; never executed.\n");placeholder.close();
                CvWindow preview(previewDirectory.path(),nullptr,[]{return CaptureDevices{};});
                preview.selectScript(placeholder.fileName());
                preview.findChild<QPushButton*>("cvSettingsToggle")->click();
                auto* controls=preview.findChild<QDialog*>("cvScriptSettingsWindow");
                controls->resize(560,740);QCoreApplication::processEvents();
                check(controls->grab().save(screenshots.filePath(QString::fromLatin1(name)+".png")),"save script controls visual evidence");
                controls->resize(440,540);QCoreApplication::processEvents();
                check(controls->grab().save(screenshots.filePath(QString::fromLatin1(name)+"-compact.png")),"save compact script controls visual evidence");
            }
        }
        allowed=false;
        check(waitFor([&]{return !menu->isVisible();}),"expiry locks the open menu without an input event");
        check(!window.swingControls().enabled() && window.swingControls().editBox()==0,"locking disarms swing and exits calibration");
        swing->click();window.selectScript(script.fileName());allowed=true;window.completeSwingMenuRequest();
        check(!menu->isVisible(),"custom selection cancels a late menu approval");
        swing->click();check(menu->isVisible(),"cached valid permission reopens the same dialog");
        window.lockSwingMenu();check(!menu->isVisible(),"sign-out callback hides licensed menu");
        window.setTitanFeedbackAvailable(true);
        check(!window.titanFeedbackEnabled() && !host.status().visionRunning && host.latest().feedback.isEmpty(),
            "Capture-only mode suppresses even fixture feedback and cannot enable meter output");
        window.visionStartBlockReason=[]{return QString("Dataset Studio is training");};visionStart->click();
        check(!host.status().visionRunning&&!host.status().visionPending&&host.status().processId==pid,"Dataset training blocks vision without interrupting capture");
        window.visionStartBlockReason={};
        auto preparation=apollo::app::VisionPreparation::Pending;
        int preparationCalls=0,cancellations=0;
        window.prepareVisionStart=[&](const QString& selected){
            check(selected==script.fileName(),"Receiver preparation uses the selected Python script");
            ++preparationCalls;
            return apollo::app::VisionPreparation{preparation,"Preparing test receiver"};
        };
        window.onCancelVisionStart=[&]{++cancellations;};
        QString denied="Commercial native engine is unavailable";
        host.authorizeScript=[&](const QString&){return denied;};
        visionStart->click();
        check(preparationCalls==0 && !host.status().visionRunning && !host.status().visionPending,
            "Script authorization blocks receiver preparation before any hardware action");
        denied.clear();visionStart->click();
        const auto callsBeforeRevocation=preparationCalls;
        denied="Authorization expired";
        check(waitFor([&]{return cancellations==1;}),"Authorization loss cancels pending receiver setup");
        check(preparationCalls==callsBeforeRevocation && !host.status().visionRunning && !host.status().visionPending,
            "Revoked authorization prevents the next receiver operation and vision startup");
        host.authorizeScript={};preparationCalls=0;cancellations=0;
        visionStart->click();
        auto* customSettings=window.findChild<QDialog*>("cvScriptSettingsWindow");
        check(customSettings && customSettings->isVisible() && !customSettings->isModal(),
            "Starting a custom script opens its nonmodal controls");
        check(!visionStart->isEnabled()&&visionStop->isEnabled()&&!host.status().visionRunning&&!host.status().visionPending,
            "Pending receiver setup offers Stop and withholds vision startup");
        check(waitFor([&]{return preparationCalls>=2;}),"Receiver setup is polled without blocking the event loop");
        check(host.status().fresh&&host.status().processId==pid,"Preparing slot 1 preserves live capture");
        visionStop->click(); preparation=apollo::app::VisionPreparation::Ready;
        const auto stoppedCalls=preparationCalls;
        QElapsedTimer cancellationWait;cancellationWait.start();
        check(waitFor([&]{return cancellationWait.elapsed()>150;}),"Cancellation check passes a preparation timer interval");
        check(cancellations==1&&preparationCalls==stoppedCalls&&!host.status().visionRunning&&!host.status().visionPending,
            "Stop cancels pending receiver setup and a late completion cannot start vision");
        preparation=apollo::app::VisionPreparation::Failed;visionStart->click();
        check(!host.status().visionRunning&&!host.status().visionPending&&host.status().processId==pid,
            "Failed receiver setup leaves capture running and vision stopped");
        preparation=apollo::app::VisionPreparation::Pending;visionStart->click();
        preparation=apollo::app::VisionPreparation::Ready;
        check(waitFor([&]{return host.status().visionRunning && !host.status().visionPending;}),"Start vision is acknowledged on the existing worker");
        window.prepareVisionStart={};window.onCancelVisionStart={};
        check(host.status().processId==pid,"Starting vision preserves the capture process");
        const auto previousNetworkTiming=window.meterTimingMs();
        check(waitFor([&]{return host.status().fresh;}),"Fresh fixture frames are available for owner timing adjustment");
        check(!window.applyNetworkMeterTimingMs(-351)&&!window.applyNetworkMeterTimingMs(251)&&window.meterTimingMs()==previousNetworkTiming,"Network timing refuses values outside the normal control range");
        check(window.applyNetworkMeterTimingMs(17)&&window.meterTimingMs()==17&&!window.titanFeedbackEnabled(),"Owner timing uses the normal setting path with fresh meter vision, without enabling output");
        window.applyNetworkMeterTimingMs(previousNetworkTiming);
        visionStop->click();
        check(!window.titanFeedbackEnabled(),"Stopping vision disables output immediately");
        check(!window.applyNetworkMeterTimingMs(18),"Stopping vision immediately blocks automatic timing updates");
        check(waitFor([&]{return !host.status().visionPending && visionStart->isEnabled() && host.status().fresh;}),"Stop vision leaves live capture available");
        check(host.status().processId==pid && host.latest().feedback.isEmpty(),"Stopping vision keeps the capture session and strips old feedback");
        window.prepareVisionStart=[](const QString&){return apollo::app::VisionPreparation{apollo::app::VisionPreparation::Pending,"Preparing"};};
        window.onCancelVisionStart=[&]{++cancellations;};
        visionStart->click();
        window.selectScript(fishingScript.fileName());
        check(cancellations==2 && window.isFishingScript() && !host.status().visionRunning && visionStart->isEnabled(),
            "Choosing another script cancels pending receiver preparation without starting it");
        window.selectScript(script.fileName());visionStart->click();
        captureStop->click();
        check(cancellations==3,"Stopping capture cancels pending slot preparation");
        window.prepareVisionStart={};window.onCancelVisionStart={};
        check(waitFor([&]{return host.state()==WorkerState::Stopped;}),"Stop capture shuts down the worker");
        check(waitFor([&] { return !host.status().visionRunning && !host.status().visionPending &&
            window.findChild<QPushButton*>("cvChooseScript")->isEnabled(); }),
            "Stopping capture clears vision state and unlocks script selection");
    }
    {
        QTemporaryDir switchingDirectory;
        CvWindow window(switchingDirectory.path(),nullptr,[] { return CaptureDevices{}; });
        window.selectScript(script.fileName());
        auto* aim=window.findChild<QPushButton*>("cvScript_aim_engine");
        auto* green=window.findChild<QPushButton*>("cvScript_green_meter");
        auto* roblox=window.findChild<QPushButton*>("cvRobloxAction");
        auto* swing=window.findChild<QPushButton*>("cvScript_mlb_auto_swing");
        check(aim && green && swing && roblox && !roblox->isCheckable(),"Scripts offers three script actions and a Roblox panel action");
        check(!window.findChild<QPushButton*>("cvScript_minecraft_fishing"),"Legacy fishing is available through custom script selection");
        auto& host=window.workerHost();
        roblox->click();
        auto* robloxPanel=window.findChild<QDialog*>("cvRobloxPanel");
        check(robloxPanel && robloxPanel->isVisible() && !robloxPanel->isModal(),"Roblox opens its own modeless panel");
        check(host.state()==WorkerState::Stopped && window.selectedScriptPath()==script.fileName(),
            "Opening Roblox does not start capture or change the selected script");
        robloxPanel->close();
        check(host.start(fixture(directory.path())),"Live script switching fixture starts");
        check(waitFor([&]{return host.status().fresh && host.status().visionRunning;}),"Existing script is running before switching");
        const auto pid=host.status().processId;
        window.setTitanFeedbackAvailable(true);
        window.findChild<QCheckBox*>("cvTitanFeedbackEnabled")->setChecked(true);
        check(window.titanFeedbackEnabled(),"Switching fixture begins with explicit meter output enabled");
        aim->click();
        check(!window.titanFeedbackEnabled() && host.status().visionPending,
            "Equipping another script disarms immediately and requests only a vision stop");
        check(waitFor([&]{return window.isAimScript() && !host.status().visionPending && host.status().fresh;}),
            "Built-in selection completes after the worker acknowledges unloading");
        check(host.status().processId==pid && !host.status().visionRunning && !window.aimControls().enabled() && aim->isChecked(),
            "Equipping preserves capture and leaves the new script and Titan output off");
        check(QFileInfo(window.selectedScriptPath()).isFile(),"Built-in selection resolves an existing installed or source script");
        window.findChild<QPushButton*>("cvStart")->click();
        window.selectScript(fishingScript.fileName()); green->click();
        check(waitFor([&]{return QFileInfo(window.selectedScriptPath()).fileName()=="green_meter.py" &&
            !host.status().visionPending && !host.status().visionRunning && host.status().fresh;}),
            "Rapid selections during a pending start equip the latest requested script after unloading");
        check(host.status().processId==pid && !window.titanFeedbackEnabled() && green->isChecked() && !aim->isChecked(),
            "Rapid script changes never restart capture or rearm controller output");
        window.stopForClose(); check(waitFor([&]{return host.state()==WorkerState::Stopped;}),"Script switching fixture stops cleanly");
    }
    {
        QTemporaryDir backendDirectory;
        {
            CvWindow window(backendDirectory.path(),nullptr,[] { return CaptureDevices{}; });
            window.selectScript(script.fileName());
            auto* backend=window.findChild<QComboBox*>("cvMeterBackend");
            auto* raw=window.findChild<QPlainTextEdit*>("cvScriptSettings");
            auto* timing=window.findChild<QSpinBox*>("cvMeterDelay");
            auto* startVision=window.findChild<QPushButton*>("cvStart");
            check(backend && raw && waitFor([&]{return backend->isEnabled();}),"Meter processing is editable when vision is stopped");
            const auto calibrationContext=window.meterCalibrationContext();
            const auto oldTiming=timing->value();timing->setValue(-22);
            check(!calibrationContext.isEmpty() && window.meterTimingMs()==-22 && window.meterCalibrationContext()==calibrationContext,
                  "NetX can read the actual meter timing without treating a timing adjustment as a new capture profile");
            timing->setValue(oldTiming);
            check(backend->count()==3 && backend->currentData().toString()=="auto" &&
                !QJsonDocument::fromJson(raw->toPlainText().toUtf8()).object().contains("meter_backend"),
                "Missing backend defaults to Auto without adding a conflicting saved setting");
            raw->setPlainText(R"({"meter_backend":"cpu","target":"bar_top","roi":{"x":25},"marker":"preserved"})");
            check(window.meterCalibrationContext()!=calibrationContext,"Detector/backend changes isolate previously recorded network calibrations");
            check(backend->currentData().toString()=="cpu","Raw backend selection is reflected in the Controls tab");
            backend->setCurrentIndex(backend->findData("cuda"));
            const auto chosen=QJsonDocument::fromJson(raw->toPlainText().toUtf8()).object();
            check(chosen.value("meter_backend").toString()=="cuda" && chosen.value("target").toString()=="bar_top" &&
                chosen.value("roi").toObject().value("x").toInt()==25 && chosen.value("marker").toString()=="preserved",
                "Processing selection merges into raw settings without losing the target or custom fields");
            QSettings saved(backendDirectory.filePath("cv.ini"),QSettings::IniFormat);
            check(QJsonDocument::fromJson(saved.value("scriptSettings").toString().toUtf8()).object()==chosen &&
                !saved.contains("meterBackend"),"Backend persists only inside the existing script settings JSON");
            for (const int delta:{-120,120}) {
                backend->setFocus(); const auto position=backend->rect().center();
                QWheelEvent wheel(position,backend->mapToGlobal(position),{},QPoint(0,delta),Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);
                QApplication::sendEvent(backend,&wheel);
                check(backend->currentData().toString()=="cuda" && QJsonDocument::fromJson(raw->toPlainText().toUtf8()).object()==chosen,
                    "Scrolling over processing does not change or persist a different backend");
            }
            raw->setPlainText("{");
            check(!backend->isEnabled() && backend->currentIndex()==-1 && raw->toPlainText()=="{",
                "Invalid raw JSON is preserved and cannot be overwritten by the backend control");
            raw->setPlainText(R"({"meter_backend":"future_backend"})");
            check(backend->isEnabled() && backend->currentIndex()==-1 && raw->toPlainText().contains("future_backend"),
                "An unknown explicit backend is not silently displayed or replaced as Auto");
            raw->setPlainText(QString::fromUtf8(QJsonDocument(chosen).toJson()));
            auto& host=window.workerHost(); auto config=fixture(directory.path()); config.scriptPath.clear();
            check(host.start(config),"Meter backend capture-only fixture starts");
            check(waitFor([&]{return host.status().fresh && backend->isEnabled() && startVision->isEnabled();}),
                "Processing remains editable during capture-only operation");
            startVision->click();
            const bool backendStarted=waitFor([&]{return host.status().visionRunning && !host.status().visionPending && !backend->isEnabled() &&
                QJsonDocument::fromJson(host.latest().feedback).object().value("settings").toObject().value("meter_backend").toString()=="cuda";});
            if(!backendStarted) std::cerr<<"Backend debug: "<<host.status().visionRunning<<" / "<<host.status().visionPending
                <<" enabled "<<backend->isEnabled()<<" status "<<window.findChild<QLabel*>("cvStatus")->text().toStdString()
                <<" raw "<<raw->toPlainText().toStdString()<<" feedback "<<host.latest().feedback.toStdString()<<'\n';
            check(backendStarted,"Starting vision uses the selected backend and locks processing changes");
            const auto pid=host.status().processId;
            timing->setValue(-60);
            check(waitFor([&]{const auto actual=QJsonDocument::fromJson(host.latest().feedback).object().value("settings").toObject();
                return actual.value("delay_ms").toInt()==-60 && actual.value("meter_backend").toString()=="cuda" &&
                    actual.value("target").toString()=="bar_top" && host.status().settingsAppliedRevision==1;}),
                "Live timing preserves the selected processing backend and full-bar target");
            check(host.status().processId==pid && timing->isEnabled() && !backend->isEnabled(),
                "Timing remains live without restarting vision or unlocking the backend");
            window.findChild<QPushButton*>("cvStop")->click();
            check(waitFor([&]{return !host.status().visionRunning && !host.status().visionPending && backend->isEnabled();}),
                "Stopping vision unlocks processing without stopping capture");
            auto* style=window.findChild<QComboBox*>("cvMeterTarget");
            check(style&&style->isEnabled(),"Stopped vision unlocks meter style");
            style->setCurrentIndex(style->findData("green_cap"));
            const auto cap=QJsonDocument::fromJson(raw->toPlainText().toUtf8()).object();
            check(cap["target"]=="green_cap"&&cap["meter_backend"]=="cpu"&&cap["marker"]=="preserved",
                "Visible-cap mode selects CPU while preserving unrelated detector settings");
            raw->setPlainText(QString::fromUtf8(QJsonDocument(chosen).toJson()));
            window.stopForClose();check(waitFor([&]{return host.state()==WorkerState::Stopped;}),"Backend fixture stops cleanly");
        }
        CvWindow reopened(backendDirectory.path(),nullptr,[] {return CaptureDevices{};});
        check(reopened.findChild<QComboBox*>("cvMeterBackend")->currentData().toString()=="cuda",
            "Reopening restores processing from the same raw settings source");
        reopened.stopForClose();
    }
    {
        QTemporaryDir modelDirectory;CvWindow window(modelDirectory.path(),nullptr,[]{return CaptureDevices{};});
        QFile model(modelDirectory.filePath("bo2.onnx"));check(model.open(QIODevice::WriteOnly),"Temporary model fixture can be created");model.write("UI fixture only");model.close();
        QFile manifest(modelDirectory.filePath("bo2.json"));check(manifest.open(QIODevice::WriteOnly),"Temporary manifest fixture can be created");manifest.write(QJsonDocument(QJsonObject{{"schema","apollo.aim-model/1"},{"model","bo2.onnx"},{"classes",QJsonArray{"Hero","Mega","Pack"}}}).toJson());manifest.close();
        check(window.selectDetectionModel(manifest.fileName())&&window.isAimScript(),"Use model selects detection script and generated model together");
        check(!window.aimControls().enabled()&&!window.titanFeedbackEnabled()&&!window.workerHost().status().visionRunning,"Loading a trained model keeps vision and Titan output off");
        QSettings saved(modelDirectory.filePath("cv.ini"),QSettings::IniFormat);check(saved.value("aim/model").toString()==manifest.fileName(),"Trained model selection persists");
        check(!window.selectDetectionModel(modelDirectory.filePath("missing.json")),"Missing training output cannot replace the selected model");
        auto* teamFilter=window.aimControls().findChild<QComboBox*>("aimTeamFilter");
        const auto summary=window.aimControls().findChild<QLabel*>("aimModelSummary")->text();
        check(summary.contains("Hero, Mega, Pack") && summary.contains("These labels do not identify teams"),
              "Generic model classes are shown with a teammate-selection warning");
        check(teamFilter && teamFilter->currentData().toString()=="off" && window.aimControls().settings().value("aim_team_filter")=="off",
              "Team-color filtering defaults off for existing game profiles");
        teamFilter->setCurrentIndex(teamFilter->findData("red_blue"));
        check(saved.value("aim/teamFilter").toString()=="red_blue" && !window.aimControls().enabled(),
              "Choosing a team filter persists its explicit mode without enabling aim");
        apollo::app::AimControls reopened(saved);
        check(reopened.settings().value("aim_team_filter")=="red_blue" && !reopened.enabled(),
              "Reopening restores the team filter while aim remains off");
    }
    {
        QTemporaryDir models;
        const auto writeModel=[&](const QString& name,const QString& label){
            QFile onnx(models.filePath(name+".onnx"));check(onnx.open(QIODevice::WriteOnly),"Create model-switch ONNX fixture");onnx.write("UI fixture only");onnx.close();
            QFile json(models.filePath(name+".json"));check(json.open(QIODevice::WriteOnly),"Create model-switch manifest fixture");
            json.write(QJsonDocument(QJsonObject{{"schema","apollo.aim-model/1"},{"model",name+".onnx"},{"classes",QJsonArray{label}}}).toJson());json.close();return json.fileName();
        };
        const auto first=writeModel("first","enemy"),second=writeModel("second","enemy"),ball=writeModel("ball","baseball");
        QSettings saved(models.filePath("cv.ini"),QSettings::IniFormat);saved.setValue("swing/timingMs",-248);saved.sync();
        CvWindow window(models.path(),nullptr,[]{return CaptureDevices{};});
        check(window.selectDetectionModel(first),"Initial aim model can be selected without starting capture");
        auto& host=window.workerHost();auto config=fixture(directory.path());config.scriptPath=window.selectedScriptPath();config.settings=window.aimControls().settings();
        check(host.start(config)&&waitFor([&]{return host.status().fresh&&host.status().visionRunning;}),"Model-switch fixture has live aim detection");
        const auto pid=host.status().processId;
        window.aimControls().setAvailability(true,true,{});window.aimControls().findChild<QCheckBox*>("aimEnabled")->setChecked(true);
        check(window.aimControls().enabled(),"Model-switch fixture starts with explicitly enabled aiming");
        const auto revision=host.status().visionRevision;
        check(window.selectDetectionModel(second),"Library can request a different aim model during live vision");
        check(waitFor([&]{return host.status().visionRunning&&!host.status().visionPending&&host.status().visionRevision==revision+2&&host.configuration().settings["aim_model"]==second;}),"Old detector unloads and the worker acknowledges the selected aim model");
        check(host.status().processId==pid&&!window.aimControls().enabled(),"Model reload keeps capture worker and disables controller output");
        check(saved.value("aim/model").toString()==second,"Reloaded aim model is the persisted selection");
        const auto unchanged=host.status().visionRevision;
        check(!window.selectSwingModel(second)&&!window.selectDetectionModel(models.filePath("missing.json"))&&host.status().visionRevision==unchanged&&host.status().visionRunning,"Missing and non-ball models cannot interrupt the live detector");
        const auto boxes=window.swingControls().settings().value("swing_pitch_box");
        check(window.selectSwingModel(ball),"MLB button can switch from running aim detection to the ball script");
        check(waitFor([&]{return window.isSwingScript()&&host.status().visionRunning&&!host.status().visionPending&&host.configuration().settings["swing_model"]==ball;}),"MLB handoff loads the ball model into the correct script");
        check(host.status().processId==pid&&saved.value("aim/model").toString()==second&&saved.value("swing/model").toString()==ball,"Aim and MLB model selections stay independent while capture remains open");
        check(host.configuration().settings["swing_timing_ms"].toInt()==-248&&host.configuration().settings["swing_pitch_box"]==boxes&&!window.swingControls().enabled(),"MLB handoff preserves timing and boxes without enabling automatic swings");
        window.swingControls().setAvailability(true,true,{});
        check(window.selectSwingModel(ball),"A running MLB model can also be reloaded with locked browse controls");
        check(waitFor([&]{return host.status().visionRunning&&!host.status().visionPending;}),"MLB reload completes after unloading");
        check(host.status().processId==pid,"Reloading MLB does not reopen the capture source");
        check(window.selectDetectionModel(first),"A pending model change can be cancelled");
        window.findChild<QPushButton*>("cvStop")->click();
        check(waitFor([&]{return !host.status().visionPending&&!host.status().visionRunning;}),"Stop vision cancels pending automatic reload");
        check(window.selectSwingModel(ball)&&!host.status().visionRunning,"Selecting with capture only does not start vision");
        window.stopForClose();check(waitFor([&]{return host.state()==WorkerState::Stopped;}),"Model-switch fixture closes cleanly");
        auto invalid=fixture(directory.path());invalid.pythonExecutable=models.filePath("missing-python.exe");
        check(!host.start(invalid)&&host.state()==WorkerState::Fault,"Model recovery fixture enters a real host failure");
        check(!window.selectDetectionModel(models.filePath("missing.json"))&&host.state()==WorkerState::Fault,
              "Invalid model does not clear the failed worker's diagnostic");
        check(window.selectDetectionModel(first),"A valid Aim model can be equipped after a worker fault");
        check(waitFor([&]{return host.state()==WorkerState::Stopped&&window.isAimScript()&&window.aimControls().settings().value("aim_model")==first;}),
              "Fault recovery clears the dead session and applies the Aim selection");
        check(!host.status().visionRunning&&!window.aimControls().enabled()&&saved.value("aim/model").toString()==first,
              "Recovered model is saved without restarting capture or enabling output");
        check(!host.start(invalid)&&host.state()==WorkerState::Fault,"Second host failure is reproducible");
        check(window.selectSwingModel(ball)&&waitFor([&]{return host.state()==WorkerState::Stopped&&window.isSwingScript()&&window.swingControls().settings().value("swing_model")==ball;}),
              "MLB model selection uses the same recovery path");
    }
    {
        QTemporaryDir captureDirectory;
        std::atomic_bool sourcePresent{true};
        CvWindow window(captureDirectory.path(),nullptr,[&] {
            CaptureDevices devices;
            if(sourcePresent.load()) devices.devices.push_back({0,"Fixture capture","test://capture"});
            return devices;
        });
        window.selectScript(script.fileName());
        auto config=fixture(directory.path()); config.scriptPath.clear();
        auto& host=window.workerHost();
        auto* resolution=window.findChild<QComboBox*>("cvResolution");
        auto* fps=window.findChild<QComboBox*>("cvFps");
        auto* stopCapture=window.findChild<QPushButton*>("cvStopCapture");
        auto* startVision=window.findChild<QPushButton*>("cvStart");
        auto* output=window.findChild<QCheckBox*>("cvTitanFeedbackEnabled");
        check(host.start(config),"Live capture-mode fixture starts");
        check(waitFor([&]{return host.status().fresh && resolution->isEnabled() && fps->isEnabled();}),"Capture presets stay enabled while running");
        const auto firstPid=host.status().processId;
        resolution->setCurrentIndex(resolution->findData(QSize(1280,720)));
        fps->setCurrentIndex(fps->findData(30));
        check(host.status().processId==firstPid && host.state()==WorkerState::Running,"Rapid preset selections coalesce before reopening");
        check(waitFor([&]{return host.status().processId && host.status().processId!=firstPid && host.status().fresh &&
            host.latest().width==1280 && host.latest().height==720 && host.configuration().fps==30;},5000),
            "Mode selection automatically reopens the same capture with the newest dimensions and frame rate");
        check(!host.status().visionRunning && host.configuration().pythonExecutable==config.pythonExecutable,"Capture-only mode and selected runtime survive a mode change");
        QSettings saved(captureDirectory.filePath("cv.ini"),QSettings::IniFormat);
        check(saved.value("width").toInt()==1280 && saved.value("height").toInt()==720 && saved.value("fps").toInt()==30,"Live capture mode persists");
        window.setTitanFeedbackAvailable(true); startVision->click();
        check(waitFor([&]{return host.status().visionRunning && host.status().fresh && output->isEnabled();}),"Vision is running before live mode change");
        output->setChecked(true);check(window.titanFeedbackEnabled(),"Output explicitly enabled before live mode change");
        const auto visionPid=host.status().processId;
        fps->setCurrentIndex(fps->findData(120));
        check(!window.titanFeedbackEnabled(),"Mode change immediately disarms output");
        check(waitFor([&]{return host.status().processId && host.status().processId!=visionPid && host.status().fresh &&
            host.status().visionRunning && !host.status().visionPending && host.configuration().fps==120;},5000),
            "Running vision resumes automatically after fresh capture returns");
        check(!window.titanFeedbackEnabled(),"Capture restart never restores enabled output");
        resolution->setCurrentIndex(resolution->findData(QSize(640,480))); stopCapture->click();
        check(waitFor([&]{return host.state()==WorkerState::Stopped;}),"Explicit Stop cancels a pending mode change");
        QElapsedTimer settled;settled.start();waitFor([&]{return settled.elapsed()>650;});
        check(host.state()==WorkerState::Stopped && host.status().processId==0,"Cancelled mode change cannot restart later");
        check(host.start(config),"Disconnected-source fixture restarts explicitly");
        check(waitFor([&]{return host.status().fresh;}),"Disconnected-source fixture is initially fresh");
        sourcePresent=false;fps->setCurrentIndex(fps->findData(15));
        check(waitFor([&]{return host.state()==WorkerState::Stopped && window.findChild<QLabel*>("cvStatus")->text().contains("selected source changed");},5000),
            "A missing source cancels reconfiguration without opening another device index");
        sourcePresent=true;
        check(host.start(config),"Close-cancellation fixture restarts explicitly");
        check(waitFor([&]{return host.status().fresh;}),"Close-cancellation fixture is fresh");
        fps->setCurrentIndex(fps->findData(60));window.stopForClose();
        check(waitFor([&]{return host.state()==WorkerState::Stopped;}),"Closing cancels a pending mode change");
        settled.restart();waitFor([&]{return settled.elapsed()>650;});
        check(host.state()==WorkerState::Stopped && host.status().processId==0,"Closing leaves no delayed capture restart");
    }
    {
        // The pitching reader owns capture; its display must still work while
        // the normal worker is stopped, and must not survive stop or stale video.
        CvWindow pitching(directory.path(),nullptr,[] { return CaptureDevices{}; });
        pitching.resize(1000,700);pitching.show();QApplication::processEvents();
        auto* video=pitching.findChild<QLabel*>("cvPreview");
        QImage image(64,36,QImage::Format_RGB32);image.fill(Qt::red);
        QByteArray jpeg;QBuffer buffer(&jpeg);buffer.open(QIODevice::WriteOnly);image.save(&buffer,"JPEG");
        pitching.showPitchingPreview(jpeg,WorkerHost::monotonicNs());
        check(waitFor([&]{return !video->pixmap().isNull();}),"Pitching uses main Live view with normal capture stopped");
        check(pitching.workerHost().state()==WorkerState::Stopped && video->pixmap().toImage().pixelColor(10,10).red()>240,
              "Pitching display never starts another capture worker");
        check(waitFor([&]{return video->pixmap().isNull();},1500),"Stalled pitching display expires without controller activity");
        pitching.showPitchingPreview(jpeg,WorkerHost::monotonicNs());pitching.clearPitchingPreview();
        QElapsedTimer settled;settled.start();waitFor([&]{return settled.elapsed()>150;});
        check(video->pixmap().isNull(),"A background pitching decode cannot restore a stopped preview");
        pitching.showPitchingPreview(jpeg,WorkerHost::monotonicNs()-2'000'000'000ULL);
        pitching.showPitchingPreview(jpeg,WorkerHost::monotonicNs()+2'000'000'000ULL);
        settled.restart();waitFor([&]{return settled.elapsed()>150;});
        check(video->pixmap().isNull(),"Old or future pitching frames never become live video");
        pitching.stopForClose();
    }
    {
        // An empty discovery provider guarantees the test cannot even enumerate a physical source.
        QMainWindow workspace;
        CvWindow window(directory.path(),&workspace,[] { return CaptureDevices{}; });
        window.selectScript(script.fileName());
        auto* timing=window.findChild<QSpinBox*>("cvMeterDelay");
        auto* output=window.findChild<QCheckBox*>("cvTitanFeedbackEnabled");
        auto* preview=window.findChild<QLabel*>("cvPreview");
        auto* settings=window.findChild<QPlainTextEdit*>("cvScriptSettings");
        check(timing && output && preview && settings,"CV controls are available");
        auto* controlsDock=new QDockWidget("Python",&workspace); controlsDock->setWidget(&window);
        auto* videoDock=new QDockWidget("Video",&workspace); videoDock->setWidget(window.videoPanel());
        auto* captureDock=new QDockWidget("Capture",&workspace); captureDock->setWidget(window.capturePanel());
        workspace.addDockWidget(Qt::LeftDockWidgetArea,controlsDock);
        workspace.addDockWidget(Qt::RightDockWidgetArea,videoDock);
        workspace.addDockWidget(Qt::BottomDockWidgetArea,captureDock);
        workspace.resize(1100,800); workspace.show();
        auto* settingsWindow=window.findChild<QDialog*>("cvScriptSettingsWindow");
        check(preview->window()==&workspace && settingsWindow && timing->window()==settingsWindow && settings->window()==settingsWindow,
              "Preview stays docked while tuning has one separate settings window");
        check(waitFor([&] { return timing->isEnabled(); }),"Capture discovery completes without device access");
        check(timing->value()==20 && timing->minimum()==-350 && timing->maximum()==250,"Timing restores its value and supports earlier and later release");
        check(timing->toolTip()=="Negative earlier; positive later. Changes apply to the next shot.","Timing explains when changes take effect");
        bool feedbackBeforeFirstPreview{},feedbackBeforeNextPreview{},firstFrameSeen{},firstUpdatedFrameSeen{};
        window.onFrame=[&](const FrameResult& frame) {
            if (!firstFrameSeen) { firstFrameSeen=true; feedbackBeforeFirstPreview=preview->pixmap().isNull(); }
            const auto frameSettings=QJsonDocument::fromJson(frame.feedback).object().value("settings").toObject();
            if (!firstUpdatedFrameSeen && frameSettings.value("delay_ms").toInt()==-35) {
                firstUpdatedFrameSeen=true;
                const auto image=preview->pixmap().toImage();
                feedbackBeforeNextPreview=!image.isNull() && image.pixelColor(image.width()/2,image.height()/2).red()<10;
            }
        };
        auto& host=window.workerHost();
        check(host.start(fixture(directory.path())),"Hardware-free UI worker starts");
        check(waitFor([&] { return host.status().fresh && !preview->pixmap().isNull(); }),"Initial frame is displayed");
        check(feedbackBeforeFirstPreview,"Feedback callback runs before decoding and displaying the first preview");
        auto* diagnostics=window.findChild<QPlainTextEdit*>("cvDiagnostics");
        check(waitFor([&] { return diagnostics->toPlainText().contains("Worker diagnostic 59"); }) &&
              diagnostics->document()->blockCount()<=40 && host.status().standardError.contains("Worker diagnostic 0"),
              "The script log shows the bounded tail while worker status retains the full small log");
        const auto diagnosticRevision=diagnostics->document()->revision();
        check(preview->pixmap().devicePixelRatio()==preview->devicePixelRatioF(),
              "Preview pixmap retains physical display pixels at Windows scaling");
        auto* previewMode=window.videoPanel()->findChild<QComboBox*>("cvPreviewMode");
        auto* viewport=window.videoPanel()->findChild<QWidget*>("cvPreviewViewport");
        check(previewMode && viewport && !previewMode->currentData().toBool(),"Preview defaults to showing the complete frame");
        if(qAbs(preview->width()*1080-preview->height()*1920)>1920 ||
            qAbs(preview->pixmap().deviceIndependentSize().width()-preview->width())>1 ||
            qAbs(preview->pixmap().deviceIndependentSize().height()-preview->height())>1)
            std::cerr<<"Preview geometry "<<preview->width()<<'x'<<preview->height()<<" pixmap "
                <<preview->pixmap().deviceIndependentSize().width()<<'x'<<preview->pixmap().deviceIndependentSize().height()<<'\n';
        check(qAbs(preview->width()*1080-preview->height()*1920)<=1920 &&
            qAbs(preview->pixmap().deviceIndependentSize().width()-preview->width())<=1 &&
            qAbs(preview->pixmap().deviceIndependentSize().height()-preview->height())<=1,
            "Fit uses a video-shaped viewport without extra black padding around the frame");
        const auto displayPid=host.status().processId;
        previewMode->setCurrentIndex(1);
        check(preview->geometry()==viewport->rect() &&
            preview->pixmap().deviceIndependentSize().toSize()==viewport->size(),
            "Fill occupies the whole panel with a centered display crop");
        check(host.status().processId==displayPid && host.latest().width==1920 && host.latest().height==1080 &&
            host.configuration().width==1920 && host.configuration().height==1080,
            "Preview cropping never alters capture, inference dimensions or the worker");
        previewMode->setCurrentIndex(0);
        check(timing->isEnabled() && !settings->isEnabled(),"Timing remains editable while other startup settings stay locked");
        window.setTitanFeedbackAvailable(true);
        int enabledEvents{},disabledEvents{};
        window.onFeedbackEnabledChanged=[&](bool enabled) { if (enabled) ++enabledEvents; else ++disabledEvents; };
        output->setChecked(true);
        check(window.titanFeedbackEnabled(),"Explicit output enable is retained during a fresh worker session");
        const auto pid=host.status().processId;
        workspace.addDockWidget(Qt::BottomDockWidgetArea,videoDock); workspace.resize(1200,850);
        check(waitFor([&] { return host.status().fresh && preview->pixmap().deviceIndependentSize().width()<=preview->width(); }),
              "The detached video panel resizes its preview using its own resize events");
        check(host.status().processId==pid && window.titanFeedbackEnabled(),
              "Moving the video panel preserves the running worker and enabled feedback");
        const auto beforeHide=host.latest().sequence;
        videoDock->hide();
        check(waitFor([&] { return host.latest().sequence >= beforeHide+3; }) && preview->pixmap().isNull(),
              "Hidden Live view stops presenting images while capture continues");
        videoDock->show();
        check(waitFor([&] { return !preview->pixmap().isNull(); }) &&
              host.status().processId==pid && window.titanFeedbackEnabled(),
              "Showing Live view resumes with a fresh image in the same session");
        check(diagnostics->document()->revision()==diagnosticRevision,
              "Status refreshes do not rewrite an unchanged, truncated script log");
        const auto initialSequence=host.latest().sequence;
        timing->setValue(-10); timing->setValue(-35);
        check(host.status().settingsRequestedRevision==0,"Timing changes are debounced instead of sending each intermediate value");
        check(waitFor([&] { return host.status().settingsAppliedRevision==1 &&
            QJsonDocument::fromJson(host.latest().feedback).object().value("settings").toObject().value("delay_ms").toInt()==-35; }),
            "Debounced timing applies without stopping vision");
        const auto feedback=QJsonDocument::fromJson(host.latest().feedback).object();
        const auto actual=feedback.value("settings").toObject();
        check(actual.value("delay_ms").toInt()==-35 && actual.value("roi").toObject().value("x").toInt()==25 &&
              actual.value("marker").toString()=="preserved","Live update merges timing into existing script settings and overrides the old delay");
        check(feedback.value("session").toInt()==117 && host.status().processId==pid && host.latest().sequence>initialSequence && host.status().droppedFrames==0,
              "Live timing keeps the existing worker session and frame sequence");
        check(feedbackBeforeNextPreview && waitFor([&] { return preview->pixmap().toImage().pixelColor(10,10).red()>240; }),
              "Feedback sees the previous preview, then the new preview is displayed");
        check(window.titanFeedbackEnabled() && enabledEvents==1 && disabledEvents==0,
              "Timing updates do not toggle or silently disable auto-release");
        timing->setValue(25);
        check(waitFor([&] { return host.status().settingsAppliedRevision==2 &&
            QJsonDocument::fromJson(host.latest().feedback).object().value("settings").toObject().value("delay_ms").toInt()==25; }),
            "Timing can change from early to late during the same run");
        check(QJsonDocument::fromJson(host.latest().feedback).object().value("settings").toObject().value("delay_ms").toInt()==25 &&
              host.status().processId==pid && window.titanFeedbackEnabled(),"Later timing also keeps vision and output running");
        const auto physicalTime=WorkerHost::monotonicNs();
        ControllerInput physical{physicalTime,physicalTime,1,true,true};
        bool physicalInputForwarded{};
        window.onFrame=[&](const FrameResult& frame) {
            // Verify IPC identity independently of a loaded runner's ability to
            // encode/display 1080p frames inside the production 75 ms lease.
            // The next block separately verifies the exact freshness/output gate.
            physicalInputForwarded |= frame.controller && frame.controller->sequence>0 &&
                frame.controller->pressGeneration==physical.pressGeneration &&
                frame.controller->pressNs==physical.pressNs &&
                frame.controller->receivedNs>=physicalTime && frame.capturedNs>=physical.pressNs;
        };
        window.setControllerInput(physical);
        check(waitFor([&] {
            // Native monitoring continually refreshes the held input sample.
            physical.receivedNs=WorkerHost::monotonicNs();
            window.setControllerInput(physical);
            return physicalInputForwarded;
        }),
              "CV panel forwards native physical input identity through the existing worker");
        check(physicalInputForwarded && host.status().settingsAppliedRevision==2 && window.titanFeedbackEnabled(),
              "Physical input forwarding preserves live settings and explicit output enable");
        timing->setValue(30); // Stop must cancel this pending debounce.
        window.stopForClose();
        check(!window.titanFeedbackEnabled(),"Closing still disables output immediately");
        check(waitFor([&] { return host.state()==WorkerState::Stopped; }),"Closing stops the UI worker");
        QElapsedTimer debounce; debounce.start(); waitFor([&] { return debounce.elapsed()>150; });
        check(host.status().settingsRequestedRevision==2 && !host.latest().sequence && preview->pixmap().isNull(),
              "Stop cancels pending timing and a background decode cannot restore a stopped preview");
        QSettings saved(directory.filePath("cv.ini"),QSettings::IniFormat); saved.sync();
        check(saved.value("meterDelayMs").toInt()==30,"Newest timing is persisted even when Stop cancels its live delivery");
    }
    {
        CvWindow window(directory.path(),nullptr,[] { return CaptureDevices{}; });
        const auto now=WorkerHost::monotonicNs();
        ControllerInput physical{now,now-5'000'000,7,true,true};
        window.setControllerInput(physical);
        FrameResult frame; frame.capturedNs=now;
        FrameControllerInput metadata; static_cast<ControllerInput&>(metadata)=physical;
        metadata.sequence=2; metadata.fresh=true; frame.controller=metadata;
        check(window.hasCurrentControllerPress(frame),"Current fresh physical Square press authorizes its own captured frame");
        auto previous=frame; previous.controller->pressGeneration=6;
        check(!window.hasCurrentControllerPress(previous),"Release and repress cannot reuse an in-flight result from an earlier hold");
        previous=frame; previous.capturedNs=physical.pressNs-1;
        check(!window.hasCurrentControllerPress(previous),"A video frame captured before the Square edge is rejected");
        previous=frame; previous.controller->pressNs-=1;
        check(!window.hasCurrentControllerPress(previous),"A mismatched physical press timestamp cannot authorize feedback");
        previous=frame; previous.controller.reset();
        check(!window.hasCurrentControllerPress(previous),"Legacy workers without physical input identity remain preview-only");
        previous=frame; previous.controller->fresh=false;
        check(!window.hasCurrentControllerPress(previous),"An expired processing input snapshot cannot authorize output");
        physical.squareHeld=false; window.setControllerInput(physical);
        check(!window.hasCurrentControllerPress(frame),"Physical release immediately rejects a previously held frame");
        physical.squareHeld=true; physical.receivedNs=now-100'000'000; window.setControllerInput(physical);
        check(!window.hasCurrentControllerPress(frame),"Stale native input cannot keep the meter active");
        window.setControllerInput({0,0,7,false,false});
        check(!window.hasCurrentControllerPress(frame),"Disconnect rejects held feedback without inventing a release timestamp");
        window.stopForClose();
    }
    {
        CvWindow window(directory.path(),nullptr,[] { return CaptureDevices{}; });
        window.selectScript(script.fileName());
        auto* preview=window.findChild<QLabel*>("cvPreview");
        window.onFrame=[&](const FrameResult&) { window.stopForClose(); };
        auto& host=window.workerHost();
        check(host.start(fixture(directory.path())),"Reentrant Stop fixture starts");
        check(waitFor([&] { return host.state()==WorkerState::Stopped; }),"Feedback callback can stop the worker");
        check(preview->pixmap().isNull() && !host.latest().sequence,"A feedback callback that stops vision cannot restore the pending preview");
    }
    {
        QFile aimScript(directory.filePath("aim_engine.py"));
        check(aimScript.open(QIODevice::WriteOnly),"Aim script fixture created"); aimScript.write("# UI fixture only\n"); aimScript.close();
        QFile manifest(directory.filePath("model.json"));
        check(manifest.open(QIODevice::WriteOnly),"Model path fixture created"); manifest.write("{}"); manifest.close();
        QSettings saved(directory.filePath("cv.ini"),QSettings::IniFormat); saved.setValue("aim/model",manifest.fileName());
        saved.setValue("aim/smoothing",29); saved.sync();
        CvWindow window(directory.path(),nullptr,[] {return CaptureDevices{};});
        window.selectScript(aimScript.fileName());
        check(window.findChild<QWidget*>("cvMeterControls")->isHidden(),"Meter processing controls stay hidden for the aim script");
        auto& controls=window.aimControls();
        check(window.isAimScript() && !controls.enabled(),"Aim profile starts with output off");
        check(window.meterCalibrationContext().isEmpty(),"Aim Engine cannot be mistaken for a Green Meter calibration profile");
        auto* point=controls.findChild<QSpinBox*>("aimpoint");
        auto* activation=controls.findChild<QComboBox*>("aimButton");
        auto* teamFilter=controls.findChild<QComboBox*>("aimTeamFilter");
        auto* enabled=controls.findChild<QCheckBox*>("aimEnabled");
        auto* settingsWindow=window.findChild<QDialog*>("cvScriptSettingsWindow");
        auto* openSettings=window.findChild<QPushButton*>("cvSettingsToggle");
        auto* pointSlider=controls.findChild<QSlider*>("aimpointSlider");
        auto* smoothing=controls.findChild<QSpinBox*>("aimsmoothing");
        auto* smoothingSlider=controls.findChild<QSlider*>("aimsmoothingSlider");
        check(smoothing && smoothingSlider && smoothing->suffix().isEmpty() && smoothing->maximum()==200 &&
              smoothing->value()==29 && smoothingSlider->value()==29,
              "Distance smoothing has no time unit and preserves the saved amount");
        auto* scroll=window.findChild<QScrollArea*>("aimSettingsArea");
        check(settingsWindow && openSettings && pointSlider && scroll,"Script settings and paired sliders exist");
        check(settingsWindow->windowTitle()=="Aim Engine - Controls" && settingsWindow->width()<=520 && settingsWindow->height()<=680,
              "A script gets a named, compact controls window by default");
        openSettings->click(); settingsWindow->resize(560,520);
        controls.findChild<QToolButton*>("aimMoreTuning")->click();
        check(waitFor([&] { return settingsWindow->isVisible() && scroll->verticalScrollBar()->maximum()>0; }),
              "Settings open modelessly with scrollable tuning on smaller windows");
        check(!settingsWindow->isModal() && controls.window()==settingsWindow,"Settings leave the main window usable");
        const auto beforeWheel=controls.settings();
        for (auto* field:QList<QWidget*>{point,point->findChild<QLineEdit*>(),pointSlider,activation,teamFilter}) {
            for (const int delta:{-120,120}) {
                field->setFocus();
                auto* bar=scroll->verticalScrollBar(); const int previous=delta<0?0:bar->maximum(); bar->setValue(previous);
                const auto position=field->rect().center();
                QWheelEvent wheel(position,field->mapToGlobal(position),{},QPoint(0,delta),Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);
                QApplication::sendEvent(field,&wheel);
                check(controls.settings()==beforeWheel,"Wheel over focused numbers, editors, sliders and dropdowns preserves values and revision");
                if (!(delta<0?bar->value()>previous:bar->value()<previous))
                    std::cerr<<"Wheel debug: "<<field->metaObject()->className()<<" "<<field->objectName().toStdString()
                             <<" delta "<<delta<<" before "<<previous<<" after "<<bar->value()<<" max "<<bar->maximum()<<'\n';
                check(delta<0?bar->value()>previous:bar->value()<previous,"Wheel over a tuning control scrolls its panel in either direction");
            }
        }
        const auto oldPoint=point->value();
        QKeyEvent right(QEvent::KeyPress,Qt::Key_Right,Qt::NoModifier); QApplication::sendEvent(pointSlider,&right);
        check(point->value()==oldPoint+1 && saved.value("aim/point").toInt()==oldPoint+1,
              "Intentional keyboard slider changes update the exact field and saved setting");
        auto& host=window.workerHost();
        check(host.start(fixture(directory.path())),"Aim live-settings UI fixture starts");
        check(waitFor([&]{return host.status().fresh;}),"Aim UI fixture is fresh");
        const auto pid=host.status().processId;
        controls.setAvailability(true,true,{}); enabled->setChecked(true);
        check(controls.enabled(),"Aim requires explicit enable");
        pointSlider->setValue(20); pointSlider->setValue(19); pointSlider->setValue(18);
        check(point->value()==18 && host.status().settingsRequestedRevision==0,"Dragging keeps values synchronized and coalesces live updates");
        const bool aimApplied=waitFor([&]{return host.status().settingsAppliedRevision==1 &&
            QJsonDocument::fromJson(host.latest().feedback).object().value("settings").toObject().value("aim_y").toDouble()==.18;});
        if(!aimApplied) std::cerr<<"Aim debug: "<<host.status().settingsRequestedRevision<<" / "<<host.status().settingsAppliedRevision
            <<" state "<<static_cast<int>(host.state())<<" point "<<point->value()<<" profile "<<window.isAimScript()
            <<" feedback "<<host.latest().feedback.toStdString()<<" detail "<<host.status().detail.toStdString()<<'\n';
        check(aimApplied,"Aim point applies live");
        const auto actual=QJsonDocument::fromJson(host.latest().feedback).object().value("settings").toObject();
        check(actual.value("aim_y").toDouble()==.18 && host.status().processId==pid && controls.enabled(),"Aim tuning preserves the worker and enabled state");
        auto* strengthSlider=controls.findChild<QSlider*>("aimstrengthSlider");
        auto* strength=controls.findChild<QSpinBox*>("aimstrength");
        check(strengthSlider->maximum()==100 && strength->maximum()==100,"Assist strength exposes the full stick range");
        strengthSlider->setValue(100);
        check(strength->value()==100 && saved.value("aim/strength").toInt()==100,"Full strength synchronizes and persists");
        check(waitFor([&]{return QJsonDocument::fromJson(host.latest().feedback).object().value("settings").toObject().value("aim_strength").toInt()==100;}),
              "Full strength applies to the live worker");
        check(host.status().processId==pid && controls.enabled(),"Full strength tuning preserves the worker and enabled output");
        smoothingSlider->setValue(120);
        check(smoothing->value()==120 && saved.value("aim/smoothing").toInt()==120,
              "Distance smoothing synchronizes and persists");
        check(waitFor([&]{return QJsonDocument::fromJson(host.latest().feedback).object().value("settings").toObject().value("aim_smoothing_ms").toInt()==120;}),
              "Distance smoothing applies live through the compatible settings key");
        check(host.status().processId==pid && controls.enabled(),"Smoothing changes preserve the worker and enabled output");
        auto* recoil=controls.findChild<QCheckBox*>("aimRecoilEnabled");
        auto* recoilX=controls.findChild<QSpinBox*>("aimrecoilX");
        auto* recoilY=controls.findChild<QSpinBox*>("aimrecoilY");
        auto* recoilXSlider=controls.findChild<QSlider*>("aimrecoilXSlider");
        auto* recoilYSlider=controls.findChild<QSlider*>("aimrecoilYSlider");
        check(recoil && recoilX && recoilY && recoilXSlider && recoilYSlider && !controls.recoilEnabled(),
              "Recoil toggle and both axes exist and default off");
        check(!recoilX->isEnabled() && !recoilY->isEnabled() && recoilX->minimum()==-100 && recoilY->maximum()==100,
              "Recoil values are disabled when off and support both correction directions");
        int recoilToggles=0; controls.onRecoilToggled=[&]{++recoilToggles;};
        recoil->setChecked(true); recoilXSlider->setValue(-7); recoilYSlider->setValue(13);
        check(controls.recoilEnabled() && recoilX->isEnabled() && recoilY->isEnabled() &&
              controls.recoilX()==-7 && controls.recoilY()==13 && recoilToggles==1,
              "Recoil toggles separately and signed sliders synchronize the exact values");
        check(waitFor([&]{return QJsonDocument::fromJson(host.latest().feedback).object().value("settings").toObject().value("recoil").toArray()==QJsonArray{true,-7,13};}),
              "Recoil settings apply to the running worker revision");
        check(saved.value("aim/recoilEnabled").toBool() && saved.value("aim/recoilX").toInt()==-7 && saved.value("aim/recoilY").toInt()==13 &&
              host.status().processId==pid && controls.enabled(),"Recoil settings persist without restarting vision or disabling Titan aiming");
        {
            apollo::app::AimControls restored(saved);
            check(restored.recoilEnabled() && restored.recoilX()==-7 && restored.recoilY()==13 && !restored.enabled(),
                  "Reopening preserves recoil preference and strengths but never enables master output automatically");
        }
        recoil->setChecked(false);
        check(recoilToggles==2 && controls.enabled() && !recoilX->isEnabled() && controls.recoilX()==-7,
              "Switching recoil off notifies the output gate while preserving aim enable and tuning");
        check(waitFor([&]{return QJsonDocument::fromJson(host.latest().feedback).object().value("settings").toObject().value("recoil").toArray()==QJsonArray{false,-7,13};}),
              "Recoil disable reaches the live settings revision");
        const auto previousFilterRevision=controls.revision();
        teamFilter->setCurrentIndex(teamFilter->findData("red_blue"));
        check(controls.revision()==previousFilterRevision+1 && saved.value("aim/teamFilter").toString()=="red_blue",
              "Team filter changes invalidate older feedback and save the selected mode");
        check(waitFor([&]{return QJsonDocument::fromJson(host.latest().feedback).object().value("settings").toObject().value("aim_team_filter").toString()=="red_blue";}),
              "Team filter applies to the running worker without a restart");
        check(host.status().processId==pid && controls.enabled(),"Live team filtering preserves explicit enable and the worker");
        window.findChild<QPushButton*>("cvSettingsDone")->click();
        check(!settingsWindow->isVisible() && host.status().processId==pid && host.status().fresh && controls.enabled(),
              "Closing settings leaves live capture, vision and explicit aim enable running");
        openSettings->click();
        check(settingsWindow->isVisible() && window.findChildren<QDialog*>("cvScriptSettingsWindow").size()==1,
              "Reopening settings reuses the same window and tuning state");
        controls.findChild<QSpinBox*>("aimdeadzone")->setValue(18);
        controls.findChild<QSpinBox*>("aimsettle")->setValue(4);
        check(waitFor([&]{const auto values=QJsonDocument::fromJson(host.latest().feedback).object().value("settings").toObject();
            return values.value("aim_deadzone").toInt()==18 && values.value("aim_settle_px").toInt()==4;}),"Deadzone and stopping distance apply live");
        check(controls.enabled()&&host.status().processId==pid,"Deadzone tuning preserves enabled output and worker");
        int holdChanges=0,enableChanges=0;
        controls.onHoldButtonChanged=[&]{++holdChanges;};
        controls.onEnabledChanged=[&](bool){++enableChanges;};
        for(const int button:{17,16,17}) {
            const auto previousRevision=controls.revision();
            activation->setCurrentIndex(button);
            check(controls.enabled() && controls.button()==static_cast<unsigned>(button) && enableChanges==0,
                  "Changing L2/R2 keeps explicit aim enable on without toggling it");
            check(controls.revision()==previousRevision+1 && saved.value("aim/button").toInt()==button,
                  "Hold changes invalidate older feedback immediately and persist the new button");
            check(waitFor([&]{const auto values=QJsonDocument::fromJson(host.latest().feedback).object().value("settings").toObject();
                return values.value("aim_button").toInt()==button && values.value("aim_revision").toInteger()==controls.revision();}),
                  "The new hold button and revision apply to the running worker");
            check(controls.enabled() && host.status().processId==pid,"Hold changes preserve enabled output and the worker process");
        }
        check(holdChanges==3,"Each hold change notifies the feedback route to clear the old hold");
        enabled->setChecked(false); const auto disabledChanges=enableChanges;
        teamFilter->setCurrentIndex(teamFilter->findData("off"));
        check(!controls.enabled() && enableChanges==disabledChanges && holdChanges==3,
              "Changing team filtering while aiming is off cannot rearm it or change the hold button");
        activation->setCurrentIndex(16);
        check(!controls.enabled() && enableChanges==disabledChanges && holdChanges==4,
              "Changing the hold button while aiming is off leaves it off");
        enabled->setChecked(true); controls.setAvailability(true,false,"receiver lost");
        check(!controls.enabled(),"Receiver loss disarms aim");
        controls.setAvailability(true,true,{});check(!controls.enabled(),"Recovery never auto-enables aim");
        enabled->setChecked(true);window.stopForClose();check(!controls.enabled(),"Closing stops aim immediately");
        check(waitFor([&]{return host.state()==WorkerState::Stopped;}),"Aim UI worker stops");
    }
    {
        QTemporaryDir swingDirectory;
        QFile swingScript(swingDirectory.filePath("mlb_auto_swing.py"));
        check(swingScript.open(QIODevice::WriteOnly),"Swing script fixture created");
        swingScript.write("# IPC fixture only\n");swingScript.close();
        CvWindow window(swingDirectory.path(),nullptr,[] {return CaptureDevices{};});
        window.swingMenuAccessValid=[]{return true;};
        window.selectScript(swingScript.fileName());
        check(window.isSwingScript() && !window.swingControls().enabled(),"Auto Swing selection starts disarmed");
        auto& host=window.workerHost();auto config=fixture(directory.path());config.scriptPath.clear();
        check(host.start(config),"Swing calibration capture starts without a model");
        check(waitFor([&]{return host.status().fresh && window.findChild<QPushButton*>("cvStart")->isEnabled();}),"Swing has fresh capture before vision");
        const auto pid=host.status().processId;
        auto* edit=window.findChild<QPushButton*>("swingEditPitch");edit->click();
        const auto before=window.swingControls().settings()["swing_pitch_box"].toArray();
        for(int i=0;i<5;++i)window.swingControls().adjustFromController(1,0,0,0,.02);
        const auto after=window.swingControls().settings()["swing_pitch_box"].toArray();
        check(after[0].toDouble()>before[0].toDouble() && !window.swingControls().enabled(),"Controller calibration moves the pitching box before a model exists");
        window.findChild<QPushButton*>("swingEditDone")->click();
        window.findChild<QPushButton*>("cvScript_mlb_auto_swing")->click();
        auto* swingSettings=window.findChild<QDialog*>("cvSwingSettingsWindow");
        check(swingSettings && swingSettings->isVisible(),"licensed controls open before explicit MLB start");
        auto* startMlb=swingSettings->findChild<QPushButton*>("swingStartVision");
        startMlb->click();
        check(swingSettings->isVisible(),"Start MLB vision keeps controls open during script selection and loading");
        check(waitFor([&]{return host.status().visionRunning && !host.status().visionPending;}),"Swing vision starts on current capture");
        check(swingSettings && swingSettings->isVisible() && !swingSettings->isModal() && swingSettings->windowTitle()=="Apollo | MLB Auto Swing",
              "Authorized Swing startup opens the dedicated licensed controls without blocking the workspace");
        startMlb->click();
        check(swingSettings->isVisible() && host.status().visionRunning && host.status().processId==pid,
              "repeated MLB start keeps the existing vision session and controls open");
        swingSettings->close();
        check(host.status().visionRunning && host.status().processId==pid,
              "Dismissing automatically opened controls keeps the existing capture and script running");
        auto* timing=window.findChild<QSpinBox*>("swingTiming");timing->setValue(-75);
        const bool swingApplied=waitFor([&]{return QJsonDocument::fromJson(host.latest().feedback).object()["settings"].toObject()["swing_timing_ms"].toInt()==-75;});
        if(!swingApplied)std::cerr<<"Swing settings debug "<<host.status().settingsRequestedRevision<<'/'<<host.status().settingsAppliedRevision
            <<" state "<<int(host.state())<<" selected "<<window.isSwingScript()<<" vision "<<host.status().visionRunning
            <<" pending "<<host.status().visionPending<<" feedback "<<host.latest().feedback.toStdString()
            <<" error "<<host.status().settingsError.toStdString()<<" detail "<<host.status().detail.toStdString()
            <<" stderr "<<host.status().standardError.toStdString()<<'\n';
        check(swingApplied,"Swing timing changes reach the existing worker live");
        const auto applied=QJsonDocument::fromJson(host.latest().feedback).object()["settings"].toObject();
        check(host.status().processId==pid && applied["swing_pitch_box"].toArray()==after && applied["swing_strikes_only"].toBool(),
            "Live swing settings preserve capture, calibrated region and strike-only default");
        window.swingControls().setAvailability(true,true,{});
        check(!window.findChild<QCheckBox*>("swingEnabled")->isEnabled(),"Missing trained ball model cannot arm Auto Swing even with a receiver");
        window.swingControls().setStatus("Stopped by X / Cross. Enable Auto Swing to resume.");
        auto* outputStatus=window.findChild<QLabel*>("cvSwingOutputStatus");
        auto* outputToggle=window.findChild<QPushButton*>("cvSwingOutputToggle");
        check(waitFor([&]{return outputStatus->text().contains("OFF") && outputStatus->text().contains("Stopped by X / Cross");}),
            "Live view exposes the stop reason outside the settings window");
        check(!outputToggle->isEnabled(),"Live-view enable cannot bypass a missing model");
        window.stopForAuthorizationLoss();
        check(!window.swingControls().enabled() && !window.titanFeedbackEnabled(),"Authorization loss immediately disarms output");
        check(waitFor([&]{return host.state()==WorkerState::Stopped;}),"Authorization loss stops the worker even without a model or network");
        check(host.latest().feedback.isEmpty(),"Authorization loss discards pending worker feedback");
        window.stopForClose();check(waitFor([&]{return host.state()==WorkerState::Stopped;}),"Swing fixture closes cleanly");
    }
    std::cout<<"PASS: "<<checks<<" CV window timing and feedback-order checks (no hardware).\n";
}
