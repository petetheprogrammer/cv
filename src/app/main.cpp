#include "main_window.h"
#include "cv_window.h"
#include "aim_controls.h"
#include "fishing_controls.h"
#include "roblox_panel.h"
#include "swing_controls.h"
#include "pinpoint_controls.h"
#ifdef APOLLO_INTERNAL_TOOLS
#ifdef NDEBUG
#error Internal tools must never be enabled in a release build
#endif
#include "dataset_studio.h"
#endif
#include "network_timing_panel.h"
#include "resource_library.h"
#include "titan_slots_window.h"
#include "titan_script_start.h"
#include "workspace_dock.h"
#include "branding.h"
#include "update_dialog.h"
#include "account_dialog.h"
#include "updates/controller.h"
#include "licensing/account_client.h"
#include "licensing/model_delivery.h"
#include "devices/device_discovery.h"
#include "titan/bridge.h"
#include "titan/native_bridge.h"
#include "output/bridge.h"
#include "output/titan_face_tap.h"
#include "connection_dialog.h"
#include "titan/slot_refresh.h"
#include "titan/startup_connection.h"
#include "titan/meter_feedback.h"
#include "titan/aim_feedback.h"
#include "titan/fishing_feedback.h"
#include "titan/swing_feedback.h"
#include "titan/receiver_identity.h"
#include <QApplication>
#include <QPalette>
#include <QStyleHints>
#include <QCommandLineParser>
#include <QDir>
#include <QDateTime>
#include <QFileInfo>
#include <QFileDialog>
#include <QFile>
#include <QJsonArray>
#include <QIcon>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QDialog>
#include <QDesktopServices>
#include <QMenuBar>
#include <QMessageBox>
#include <QPushButton>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QVBoxLayout>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>
#include <QStringList>
#include <QTimer>
#include <QElapsedTimer>
#include <QPointer>
#include <future>
#include <cstdio>
#include <utility>

namespace {
bool writeJson(const QString& path,const QJsonObject& value) {
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly)&&file.write(QJsonDocument(value).toJson())>=0&&file.commit();
}
}
int main(int argc,char** argv) {
    apollo::updates::Installer::startup(); // Velopack install/update hooks precede Qt and hardware startup.
    QApplication app(argc,argv);
    app.setApplicationName(apollo::branding::name);
    app.setOrganizationName(apollo::branding::organization);
    app.setApplicationVersion(APOLLO_VERSION);
    app.setWindowIcon(QIcon(":/branding/apollo-icon.png"));
    app.styleHints()->setColorScheme(Qt::ColorScheme::Dark);
    app.setStyle("Fusion");
    // Dialogs opened before the workspace (including the updater) also use Apollo's colors.
    auto palette = app.palette();
    palette.setColor(QPalette::Window, QColor("#191e24"));
    palette.setColor(QPalette::Base, QColor("#161c22"));
    palette.setColor(QPalette::AlternateBase, QColor("#252c34"));
    palette.setColor(QPalette::Button, QColor("#303943"));
    palette.setColor(QPalette::ToolTipBase, QColor("#223b4c"));
    for (auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText, QPalette::ToolTipText}) {
        palette.setColor(role, QColor("#edf1f4"));
        palette.setColor(QPalette::Disabled, role, QColor("#8b98a4"));
    }
    palette.setColor(QPalette::PlaceholderText, QColor("#a4b2be"));
    palette.setColor(QPalette::Highlight, QColor("#31566e"));
    palette.setColor(QPalette::HighlightedText, QColor("#edf1f4"));
    palette.setColor(QPalette::Link, QColor("#81c9f3"));
    palette.setColor(QPalette::LinkVisited, QColor("#b8b1ec"));
    app.setPalette(palette);
    QCommandLineParser parser;
    parser.addHelpOption(); parser.addVersionOption();
    parser.addOption({"smoke-test","Verify clean disconnected desktop without generated data.","directory"});
    parser.addOption({"verify-layout","Verify layout in a fresh process.","directory"});
    parser.addOption({"settings-dir","Use a separate directory for layout and logs.","directory"});
    parser.addOption({"connect","Connect immediately instead of waiting for automatic Titan Two discovery."});
    parser.addOption({"hardware-report","Write real-connection evidence after ten seconds.","path"});
    parser.addOption({"show-cv","Show the docked Computer Vision panel without starting capture."});
    parser.addOption({"show-pitching","Open Assisted Pitching without starting capture or controller output."});
    parser.addOption({"show-slots","Open the Titan memory-slot manager without programming."});
#ifdef APOLLO_INTERNAL_TOOLS
    parser.addOption({"show-datasets","Open Dataset Studio without starting capture."});
#endif
    parser.addOption({"show-network-timing","Open NetX network timing without starting probes."});
    parser.addOption({"show-resources","Open the built-in script resource library."});
    // Reject unavailable/invalid entry points before constructing any panels or
    // opening settings. Do not turn CLI errors into blocking GUI dialogs.
    if(!parser.parse(app.arguments())) {
        std::fprintf(stderr,"%s\n",qPrintable(parser.errorText()));
        return 2;
    }
    parser.process(app);
    const auto smoke=parser.value("smoke-test"), verify=parser.value("verify-layout");
    const bool noHardware=!smoke.isEmpty()||!verify.isEmpty()||qEnvironmentVariableIntValue("APOLLO_TEST_NO_HARDWARE")==1;
    if(noHardware && (parser.isSet("connect")||parser.isSet("hardware-report"))) {
        std::fprintf(stderr,"Hardware connection/report options are forbidden in no-hardware verification.\n");
        return 2;
    }
    QString dataDirectory=parser.value("settings-dir");
    if(!smoke.isEmpty()) dataDirectory=smoke+"/settings";
    if(!verify.isEmpty()) dataDirectory=verify+"/settings";
    if(dataDirectory.isEmpty()) dataDirectory=QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    QDir().mkpath(dataDirectory);
    apollo::updates::Controller updates(apollo::updates::productionConfig(dataDirectory));
    if(smoke.isEmpty()&&verify.isEmpty()&&updates.configured()&&apollo::updates::Installer::installed(QCoreApplication::applicationDirPath())){
        apollo::app::UpdateDialog startupUpdates(updates,nullptr,apollo::app::UpdateDialog::Mode::Startup);
        if(!startupUpdates.runStartupCheck())return 0;
    }
    apollo::app::MainWindow window(dataDirectory);
    apollo::output::Bridge nativeBridge;
    const auto connectionConfigPath=dataDirectory+"/connection.json";
    QFile connectionConfig(connectionConfigPath);
    QJsonObject savedConnection;
    if(!noHardware&&connectionConfig.open(QIODevice::ReadOnly)){
        savedConnection=QJsonDocument::fromJson(connectionConfig.readAll()).object();
        nativeBridge.configureRemote(savedConnection["remote"].toBool()&&savedConnection["console"]!="xbox",
            {QUuid(savedConnection["pairingId"].toString()),savedConnection["autoConnect"].toBool()});
        connectionConfig.close();
    }
    apollo::titan::MeterFeedbackRouter meterRouter;
    apollo::titan::AimFeedbackRouter aimRouter;
    apollo::titan::FishingFeedbackRouter fishingRouter;
    apollo::titan::SwingFeedbackRouter swingRouter;
    apollo::app::CvWindow cvWindow(dataDirectory,&window);
    auto& roblox = cvWindow.robloxPanel();
    apollo::output::TitanFaceTap titanFaceTap;
    std::optional<apollo::titan::ActiveScriptMetadata> robloxTitanSlot;
    std::uint64_t lastRemoteTapNs{};
    roblox.onStopped = [&] {
        titanFaceTap.stop(nativeBridge);
        nativeBridge.cancelRemoteCross();
        robloxTitanSlot.reset();
        lastRemoteTapNs = 0;
    };
    cvWindow.setRemotePlay(nativeBridge.remoteSelected());
    // Migrate the existing Titan label choice when connection.json predates
    // console selection. An old Remote Play profile always means PS5.
    bool xboxConsole=!nativeBridge.remoteSelected() && (savedConnection.contains("console")?
        savedConnection["console"]=="xbox":cvWindow.swingControls().settings()["swing_console"]=="xbox");
    cvWindow.swingControls().setConsole(xboxConsole);
    window.setConnectionSelection(xboxConsole,nativeBridge.remoteSelected());
    apollo::app::TitanSlotsWindow slotsWindow(dataDirectory,&window);
#ifdef APOLLO_INTERNAL_TOOLS
    apollo::app::DatasetStudio datasetStudio(dataDirectory,&window);
#endif
    apollo::app::NetworkTimingPanel networkTiming(dataDirectory,&window);
    apollo::app::ResourceLibrary resources(&window);
    apollo::licensing::AccountClient account(dataDirectory);
#ifdef APOLLO_MANAGED_MODELS
    apollo::licensing::ModelDelivery models(dataDirectory+"/managed-models",account.serverUrl());
    cvWindow.useManagedModels();
    bool prepareSelectedAim=false;quint64 gameCatalogRequest=0;
    cvWindow.aimControls().onGameChanged=[&]{
        if(cvWindow.isAimScript()&&account.currentProduct()=="aim-engine"){
            models.cancel();prepareSelectedAim=!cvWindow.preparingVision()&&!cvWindow.aimControls().gameTarget().isEmpty();
        }
    };
    cvWindow.aimControls().onGamesRequested=[&]{
        const auto request=++gameCatalogRequest;
        account.requestAimGames([&,request](QJsonArray games,QString error){
            if(request!=gameCatalogRequest)return;
            ++gameCatalogRequest;cvWindow.aimControls().setGames(games,error);
        });
        QTimer::singleShot(20000,&models,[&,request]{
            if(request!=gameCatalogRequest)return;
            ++gameCatalogRequest;cvWindow.aimControls().setGames({},"Could not load games. Sign in and click Refresh to retry.");
        });
    };
    cvWindow.onBeginVisionStart=[&]{
        prepareSelectedAim=false;models.cancel();
        if(cvWindow.isAimScript()&&cvWindow.aimControls().gameTarget().isEmpty())cvWindow.aimControls().requestGames();
    };
    QTimer modelLoaded;
    modelLoaded.setInterval(500);
    QObject::connect(&modelLoaded,&QTimer::timeout,&window,[&]{
        const auto state=cvWindow.workerHost().status();
        const auto config=cvWindow.workerHost().configuration();
        const auto product=account.currentProduct();const auto field=product=="auto-swing"?"swing_model":product=="aim-engine"?"aim_model":"meter_model";
        if(state.visionRunning&&!state.visionPending&&state.fresh&&models.ready())models.confirmLoaded(config.settings[field].toString());
        // Selecting a game prepares data only: no capture, controller output or
        // decrypted weights. Start vision still rechecks the host assignment.
        auto& aim=cvWindow.aimControls();
        if(prepareSelectedAim&&product=="aim-engine"&&cvWindow.isAimScript()&&aim.isVisible()&&
           !state.visionRunning&&!state.visionPending&&!cvWindow.preparingVision()&&!aim.gameTarget().isEmpty()){
            account.requestSwingExecution();
            if(account.executionPreparing()){aim.setGameModelStatus("Checking Aim Engine access...");return;}
            const auto error=account.swingExecutionError();
            if(!error.isEmpty()){aim.setGameModelStatus(error);prepareSelectedAim=false;return;}
            models.prepare(product,aim.gameTarget(),APOLLO_VERSION,[&](const QString& p,const QString& target,apollo::licensing::ModelDelivery::Done done){account.requestModelAssignment(p,target,std::move(done));});
            aim.setGameModelStatus(models.error().isEmpty()?models.detail():models.error());
            if(!models.error().isEmpty()){prepareSelectedAim=false;return;}
            if(models.ready()){
                if(!cvWindow.installManagedModel(product,models.manifest(),{}))aim.setGameModelStatus("The approved model is incompatible. Click Refresh to retry.");
                prepareSelectedAim=false;
            }
        }
    });modelLoaded.start();
#endif
    apollo::app::AccountDialog accountDialog(account,&window);
    apollo::app::PinpointControls pinpoint(dataDirectory,account,nativeBridge,&window);
    const auto scriptProduct=[](const QString& path){const auto name=QFileInfo(path).completeBaseName().toLower();return name=="mlb_auto_swing"?QString("auto-swing"):name=="aim_engine"?QString("aim-engine"):name=="green_meter"?QString("auto-green"):QString{};};
    cvWindow.swingMenuAccessValid=[&]{return account.currentProduct()=="auto-swing"&&account.swingMenuAllowed();};
    cvWindow.onSwingMenuRequested=[&]{
        account.selectProduct("auto-swing");
        account.configureSwing(cvWindow.swingControls().settings());
        account.requestSwingMenu();
        accountDialog.showIfSignInRequired();
    };
    account.swingMenuAccessChanged=[&](bool open){
        if(!account.swingMenuAllowed())cvWindow.lockProductMenu(account.currentProduct());
        else if(open){if(account.currentProduct()=="auto-swing")cvWindow.completeSwingMenuRequest();else cvWindow.completeProductMenuRequest(account.currentProduct());}
    };
    QObject::connect(window.menuBar()->addAction("Account"),&QAction::triggered,&accountDialog,[&]{accountDialog.show();accountDialog.raise();});
    // Python supplies raw detections only. Licensed timing/PCI stays in native
    // code and verifies package, device possession and per-frame lease expiry.
#ifndef APOLLO_DEVELOPMENT
    cvWindow.productMenuAccessValid=[&](const QString& product){return product==account.currentProduct()&&account.swingMenuAllowed();};
    cvWindow.onProductMenuRequested=[&](const QString& product){account.selectProduct(product);account.requestSwingMenu();accountDialog.showIfSignInRequired();};
    cvWindow.onPaidSettings=[&](const QString& path,const QJsonObject& settings){const auto product=scriptProduct(path);if(!product.isEmpty()&&product==account.currentProduct()&&product!="auto-swing")account.configureSwing(settings);};
    const auto swingSettingsChanged=cvWindow.swingControls().onSettingsChanged;
    cvWindow.swingControls().onSettingsChanged=[&,swingSettingsChanged]{
        if(!pinpoint.ownsOutput() && account.currentProduct()=="auto-swing")account.configureSwing(cvWindow.swingControls().settings());
        if(swingSettingsChanged)swingSettingsChanged();
    };
    account.configureSwing(cvWindow.swingControls().settings());
    cvWindow.workerHost().authorizeScript=[&](const QString& path){
        if(pinpoint.ownsOutput())return QString("Switch to Batting before starting another script.");
        const auto product=scriptProduct(path);if(product.isEmpty())return QString{};
        account.selectProduct(product);
        account.requestSwingExecution();return account.swingExecutionError();
    };
    cvWindow.selectVisionProduct=[&](const QString& path){const auto product=scriptProduct(path);if(!product.isEmpty())account.selectProduct(product);};
    cvWindow.authorizeVisionStart=[&](const QString& path){
        if(pinpoint.ownsOutput())return apollo::app::VisionPreparation{apollo::app::VisionPreparation::Failed,"Switch to Batting before starting another script."};
        const auto product=scriptProduct(path);if(product.isEmpty())return apollo::app::VisionPreparation{};
        if(account.currentProduct()!=product)return apollo::app::VisionPreparation{apollo::app::VisionPreparation::Failed,"The selected license changed. Press Start vision again for this script."};
        account.requestSwingExecution();
        const auto error=account.swingExecutionError();
        if(!error.isEmpty()&&account.executionPreparing())return apollo::app::VisionPreparation{apollo::app::VisionPreparation::Pending,"Verifying script access and preparing its engine..."};
        return apollo::app::VisionPreparation{error.isEmpty()?apollo::app::VisionPreparation::Ready:
            apollo::app::VisionPreparation::Failed,error};
    };
#endif
    account.profileContext=[&]{
        const auto config=cvWindow.workerHost().configuration();const auto status=cvWindow.workerHost().status();
        const auto model=config.settings[cvWindow.isMeterScript()?"meter_model":cvWindow.isAimScript()?"aim_model":"swing_model"].toString();
        return QJsonObject{{"apolloVersion",APOLLO_VERSION},{"scriptId",cvWindow.paidProduct().isEmpty()?"unknown":cvWindow.paidProduct()},
            {"scriptVersion",!cvWindow.paidProduct().isEmpty()&&cvWindow.paidProduct()==account.currentProduct()?account.scriptVersion():"unknown"},{"_qtVersion",QString(qVersion())},{"_pythonExecutable",cvWindow.supportPython()},
            {"_modelPath",model},{"_captureName",cvWindow.supportCaptureName()},
            {"captureConfiguration",config.deviceIndex<0?QString("unknown"):QString("%1x%2@%3").arg(config.width).arg(config.height).arg(config.fps)},
            {"titanConnection",nativeBridge.status().hasControllerData?"connected":"disconnected"},
            {"paths",QJsonArray{config.scriptPath,model}},
            {"events",status.state==apollo::cv::WorkerState::Fault?QJsonArray{QJsonObject{{"code","WORKER_FAULT"},{"component","vision"},{"at",QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)}}}:QJsonArray{}}};
    };
    cvWindow.workerHost().requestModelKey=[&](const QJsonObject& request,apollo::cv::WorkerHost::ModelKeyDone done){
        const auto config=cvWindow.workerHost().configuration();const auto product=scriptProduct(config.scriptPath);
        const auto field=product=="auto-swing"?"swing_model":product=="auto-green"?"meter_model":"aim_model";
        QFile manifest(config.settings[field].toString());
        if(product.isEmpty() || product!=request["product"].toString() || !manifest.open(QIODevice::ReadOnly) || manifest.size()>65536 ||
           QString::fromLatin1(QCryptographicHash::hash(manifest.readAll(),QCryptographicHash::Sha256).toHex())!=request["manifestSha256"].toString()) {
            done({},"This encrypted model does not match the selected script and model.");return;
        }
        account.requestModelKey(request,std::move(done));
    };
    // Start only in an ordinary interactive launch, after the context is ready.
    // No backend request is made until authenticated device registration.
    if(!noHardware)QTimer::singleShot(0,&account,&apollo::licensing::AccountClient::prepareDeviceProfile);
    networkTiming.meterContext=[&]() -> std::optional<apollo::app::MeterTimingContext> {
        const auto context=cvWindow.meterCalibrationContext();
        if(context.isEmpty())return {};
        const auto status=cvWindow.workerHost().status();const auto frame=cvWindow.workerHost().latest();
        const bool ready=status.state==apollo::cv::WorkerState::Running&&status.visionRunning&&!status.visionPending&&status.fresh;
        apollo::app::MeterTimingContext result{context,cvWindow.meterTimingMs(),ready};
        const auto now=apollo::cv::WorkerHost::monotonicMs();
        if(ready&&frame.sequence&&frame.capturedMs<=now){result.processingMs=frame.processingMs;result.frameAgeMs=double(now-frame.capturedMs);}
        return result;
    };
    networkTiming.applyMeterTiming=[&](int value){return cvWindow.applyNetworkMeterTimingMs(value);};
#ifdef APOLLO_INTERNAL_TOOLS
    window.installPanels(&cvWindow, &slotsWindow, cvWindow.videoPanel(), cvWindow.capturePanel(), &datasetStudio,&networkTiming,&resources);
    datasetStudio.canRunInference=[&] {const auto status=cvWindow.workerHost().status();return !status.visionRunning&&!status.visionPending;};
    datasetStudio.onLoadModel=[&](const QString& path){return cvWindow.selectDetectionModel(path);};
    datasetStudio.onLoadSwingModel=[&](const QString& path){return cvWindow.selectSwingModel(path);};
    datasetStudio.onPitchCapture=[&](const QJsonObject& settings){return cvWindow.workerHost().setPitchCapture(settings);};
    cvWindow.visionStartBlockReason=[&]{if(datasetStudio.busy())return QString("Wait for Dataset Studio processing to finish, or stop its job before starting vision.");return datasetStudio.releaseIdleModels()?QString{}:QString("Could not release the annotation model yet. Retry Start vision.");};
#else
    // No widgets, background jobs or settings access for withheld Dataset Studio. Old
    // dock-layout entries and command-line arguments cannot resurrect them.
    window.installPanels(&cvWindow,&slotsWindow,cvWindow.videoPanel(),cvWindow.capturePanel(),nullptr,&networkTiming,&resources);
    // In internal builds Dataset Studio can still consume preview JPEGs
    // while the Live view dock is hidden or covered by another tab.
    cvWindow.followPreviewDock(window.panel("videoDisplayDock"));
#endif
    window.panel("networkTimingDock")->onClosed=[&]{networkTiming.stop();};
    window.onPythonScriptSelected = [&](const QString& path) {
        cvWindow.selectScript(path);
    };
    window.panel("computerVisionDock")->onClosed = [&] { cvWindow.stopForClose(); };
    window.panel("titanSlotsDock")->canClose = [&] { return slotsWindow.requestClose(); };
    bool deviceMaintenance=false, resumeAfterMaintenance=false;
    apollo::titan::StartupConnection startupConnection(!noHardware&&!nativeBridge.remoteSelected());
    bool remoteStartupPending=!noHardware&&nativeBridge.remoteSelected()&&nativeBridge.remoteConfiguration().autoConnect&&!nativeBridge.remoteConfiguration().pairingId.isNull();
    apollo::titan::SlotRefreshSchedule slotRefresh;
    auto sourceStatus=[&]{return nativeBridge.status();};
    QTimer connectionTimeout;
    connectionTimeout.setSingleShot(true);
    QString connectionError;
    QString lastConnectionState;
    bool devicePresent=false, discoveryComplete=false;
    resources.onUseScript=[&](const QString& path) {
        cvWindow.selectScript(path);
        window.onComputerVisionRequested();
    };
    const auto resourceTarget=[&]() -> std::pair<int,QString> {
        if(deviceMaintenance||nativeBridge.remoteSelected())return {};
        const auto active=nativeBridge.activeScript();
        const auto directory=nativeBridge.slotStatus();
        if(!active || active->slot<1 || active->slot>9 || !directory.connected || directory.pending ||
           directory.activationPending || !directory.directory)return {};
        const auto& entry=(*directory.directory)[active->slot-1];
        if(entry.number!=active->slot)return {};
        const auto title=entry.hasScript?QString("%1 v%2.%3").arg(QString::fromStdString(entry.title))
            .arg(entry.majorVersion).arg(entry.minorVersion,2,10,QChar('0')):QString{};
        return {active->slot,title};
    };
    resources.onInstallGpc=[&](const QString& path,int displayedSlot,const QString& displayedTitle) {
        if(deviceMaintenance || slotsWindow.busy()) return;
        const auto [slot,title]=resourceTarget();
        resources.setActiveTitanSlot(slot,title);
        if(slot==0 || slot!=displayedSlot || title!=displayedTitle)return;
        window.onTitanSlotsRequested();
        slotsWindow.setNativeSlotStatus(nativeBridge.slotStatus());
        slotsWindow.setActiveSlot(slot);
        slotsWindow.programActiveSource(path,slot,title);
    };
    resources.onGpcDragStarted=[&] {window.onTitanSlotsRequested();};
    QTimer resourceRefresh; resourceRefresh.setInterval(500);
    const auto refreshResources=[&] {
        resources.setSelectedScript(cvWindow.selectedScriptPath());
        if(!deviceMaintenance && !slotsWindow.busy()) {
            const auto [slot,title]=resourceTarget();
            resources.setActiveTitanSlot(slot,title);
        }
        resources.setScriptSelectionAvailable(!deviceMaintenance,"Wait for the Titan import to finish.");
        resources.setTitanInstallAvailable(!nativeBridge.remoteSelected() && devicePresent && !deviceMaintenance && !slotsWindow.busy(),
            devicePresent?"Wait for the current Titan task to finish.":"Connect the Titan Two PROG port to set up a memory slot.");
    };
    QObject::connect(&resourceRefresh,&QTimer::timeout,&window,refreshResources);
    refreshResources();resourceRefresh.start();
    std::uint64_t observedFrames=0,lastSequence=0,firstObservedNs=0,lastObservedNs=0; bool observedNonNeutral=false;
    std::future<std::vector<apollo::devices::DeviceInfo>> discovery;
    auto meterReceiver=[&] {return apollo::titan::apolloReceiver(nativeBridge.activeScript(),apollo::titan::ReceiverProfile::GreenMeter);};
    auto fishingReceiver=[&] {return apollo::titan::apolloReceiver(nativeBridge.activeScript(),apollo::titan::ReceiverProfile::Fishing);};
    std::optional<apollo::titan::ActiveScriptMetadata> lastMeterReceiver,lastFishingReceiver;
    std::uint64_t fishingEnabledNs{};
    std::uint64_t swingEnabledNs{},lastSwingAdjustmentNs{};
    std::optional<apollo::titan::ActiveScriptMetadata> lastSwingReceiver;
    auto swingReceiver=[&]() -> std::optional<apollo::titan::ActiveScriptMetadata> {
        return apollo::titan::apolloReceiver(nativeBridge.activeScript(),apollo::titan::ReceiverProfile::Swing);
    };
    auto stopSwingFeedback=[&] {
        nativeBridge.clearFeedback();
        if(auto neutral=swingRouter.stop();neutral && lastSwingReceiver && nativeBridge.status().hasControllerData)
            (void)nativeBridge.submitFeedback(*neutral,apollo::titan::NativeBridge::monotonicNs()+10'000'000ULL,lastSwingReceiver);
    };
    cvWindow.swingControls().onEnabledChanged=[&](bool enabled) {
        swingEnabledNs=apollo::titan::NativeBridge::monotonicNs();
        stopSwingFeedback();
        cvWindow.swingControls().setStatus(enabled?"Auto Swing enabled. Waiting for a tracked pitch.":"Auto Swing off.");
        window.appendEvent("titan.swing_output",enabled?"Auto Swing enabled.":"Auto Swing disabled; scheduled input cancelled.");
    };
    cvWindow.swingControls().onLiveSettingsChanged=[&] {
        if(!cvWindow.isSwingScript())return;
        swingEnabledNs=apollo::titan::NativeBridge::monotonicNs();
        stopSwingFeedback();
        if(cvWindow.swingControls().enabled())
            cvWindow.swingControls().setStatus("Timing updated. Reacquiring the pitch with the new settings.");
    };
    auto stopFishingFeedback=[&] {
        nativeBridge.clearFeedback();
        if(auto neutral=fishingRouter.stop();neutral && lastFishingReceiver && nativeBridge.status().hasControllerData)
            (void)nativeBridge.submitFeedback(*neutral,apollo::titan::NativeBridge::monotonicNs()+10'000'000ULL,lastFishingReceiver);
    };
    cvWindow.fishingControls().onEnabledChanged=[&](bool enabled) {
        fishingEnabledNs=apollo::titan::NativeBridge::monotonicNs();
        stopFishingFeedback();
        cvWindow.fishingControls().setStatus(enabled?"Starting fishing - watch the preview countdown.":"Auto-fishing off.");
        window.appendEvent("titan.fishing_output",enabled?"Auto-fishing enabled.":"Auto-fishing disabled; pending L2 / LT input cancelled.");
    };
    cvWindow.fishingControls().onStatusChanged=[&](const QString& reason) {
        window.appendEvent("titan.fishing_status",reason);
    };
    auto readControllerInput=[&] {
        const auto source=nativeBridge.controllerInput();
        apollo::cv::ControllerInput input;
        input.pressGeneration=source.pressGeneration;
        if (!deviceMaintenance && source.connected) {
            input.connected=true; input.squareHeld=source.squareHeld;
            input.receivedNs=source.receivedNs; input.pressNs=source.pressNs;
        }
        return input;
    };
    auto stopFeedback=[&] {
        nativeBridge.clearFeedback();
        if(auto neutral=meterRouter.stop(); neutral && lastMeterReceiver && nativeBridge.status().hasControllerData) {
            const auto now=apollo::titan::NativeBridge::monotonicNs();
            (void)nativeBridge.submitFeedback(*neutral,now+20'000'000ULL,lastMeterReceiver);
        }
    };
    auto meterReceiverActive=[&] {
        return meterReceiver().has_value();
    };
    auto aimReceiver=[&]() -> std::optional<apollo::titan::ActiveScriptMetadata> {
        return apollo::titan::apolloReceiver(nativeBridge.activeScript(),apollo::titan::ReceiverProfile::Aim);
    };
    bool aimReadyForHold=false;
    std::optional<apollo::titan::ActiveScriptMetadata> lastAimReceiver;
    auto stopAimFeedback=[&] {
        nativeBridge.clearFeedback();
        if(auto neutral=aimRouter.stop(); neutral && lastAimReceiver && nativeBridge.status().hasControllerData)
            (void)nativeBridge.submitFeedback(*neutral,apollo::titan::NativeBridge::monotonicNs()+10'000'000ULL,lastAimReceiver);
    };
    cvWindow.aimControls().onEnabledChanged=[&](bool enabled) {
        aimReadyForHold=false;
        if(!enabled) stopAimFeedback();
        cvWindow.aimControls().setStatus(enabled?(cvWindow.aimControls().recoilEnabled()?
            "Release R2 / RT and the aim button, then hold them as needed.":"Release the activation button, then hold it to aim."):"Aiming is off.");
        window.appendEvent("titan.aim_output",enabled?"Titan aiming enabled.":"Titan aiming disabled.");
    };
    cvWindow.aimControls().onHoldButtonChanged=[&] {
        aimReadyForHold=false;
        stopAimFeedback();
        if(cvWindow.aimControls().enabled())
            cvWindow.aimControls().setStatus("Hold button updated. Release it, then hold it to aim.");
        window.appendEvent("titan.aim_hold_changed",QString("Hold button changed to %1; aiming %2.")
            .arg(cvWindow.aimControls().button()).arg(cvWindow.aimControls().enabled()?"enabled":"off"));
    };
    cvWindow.aimControls().onRecoilToggled=[&] {
        aimReadyForHold=false;
        stopAimFeedback();
        if(cvWindow.aimControls().enabled())
            cvWindow.aimControls().setStatus("Recoil setting updated. Release R2 / RT and the aim button, then hold them as needed.");
    };
    cvWindow.onFeedbackEnabledChanged=[&](bool enabled) {
        if(!enabled) stopFeedback();
        cvWindow.setTitanFeedbackStatus(enabled?"Auto-release armed. Hold Square / X while the meter is visible.":QString{});
        window.appendEvent("titan.meter_output",enabled?"Vision-assisted Square / X release enabled.":"Vision-assisted Square / X release disabled.");
    };
    account.authorizationLost=[&]{
#ifdef APOLLO_MANAGED_MODELS
        models.cancel();
#endif
        if(pinpoint.ownsOutput())pinpoint.disarm("MLB access ended. Pitching stopped.");
        if(cvWindow.paidProduct().isEmpty())return;
        if(cvWindow.paidProduct()!=account.currentProduct())return;
        if(!cvWindow.isSwingScript()){
            const bool aim=cvWindow.isAimScript();
            const auto aimNeutral=aimRouter.stop();const auto meterNeutral=meterRouter.stop();
            const auto receiver=aim?lastAimReceiver:lastMeterReceiver;
            cvWindow.stopForAuthorizationLoss();account.stopPackage();
            // Disarming other controls also clears this shared queue. Cancel LAST.
            nativeBridge.clearFeedback();
            if(receiver && nativeBridge.status().hasControllerData){
                if(aim && aimNeutral)(void)nativeBridge.submitFeedback(*aimNeutral,nativeBridge.monotonicNs()+10'000'000ULL,receiver);
                if(!aim && meterNeutral)(void)nativeBridge.submitFeedback(*meterNeutral,nativeBridge.monotonicNs()+10'000'000ULL,receiver);
            }
            window.appendEvent("account.access_ended","Paid execution stopped; pending controller commands cancelled.");return;
        }
        const auto neutral=swingRouter.stop();
        cvWindow.stopForAuthorizationLoss();
        account.stopPackage();
        // Disarming controls can clear the queue several times. Submit the saved
        // cancellation LAST so no later disarm removes it from the queue.
        nativeBridge.clearFeedback();
        if(neutral && lastSwingReceiver && nativeBridge.status().hasControllerData)
            (void)nativeBridge.submitFeedback(*neutral,apollo::titan::NativeBridge::monotonicNs()+10'000'000ULL,lastSwingReceiver);
        window.appendEvent("account.access_ended","Paid execution stopped; pending controller commands cancelled.");
    };
    slotsWindow.onActivateSlot=[&](int slot) {
        if(nativeBridge.remoteSelected() || deviceMaintenance || slotsWindow.busy()) return false;
        roblox.disarm("Titan slot changed. Press Start to resume.");
        pinpoint.disarm("Pitching stopped while switching Titan slots.");
        cvWindow.aimControls().disarm();
        cvWindow.fishingControls().disarm();
        cvWindow.swingControls().disarm();
        cvWindow.setTitanFeedbackAvailable(false,"Switching Titan memory slot...");
        nativeBridge.clearFeedback();
        const bool accepted=nativeBridge.activateSlot(slot);
        if(accepted) window.appendEvent("titan.slot_activation",QString("Requested slot %1.").arg(slot));
        return accepted;
    };
    // Explicit diagnostic sessions only; sample actual Titan input/output before
    // routing this frame. Output is asynchronous, never an acknowledgement of
    // this particular command. QPC/sequence fields allow offline alignment.
    QFile swingTrace,nativeSwingTrace;
    const auto swingTraceRoot=qEnvironmentVariable("APOLLO_SWING_DIAGNOSTICS");
    if(!swingTraceRoot.isEmpty() && QDir().mkpath(swingTraceRoot)) {
        swingTrace.setFileName(QDir(swingTraceRoot).filePath(QString("titan-%1.jsonl").arg(nativeBridge.monotonicNs())));
        if(!swingTrace.open(QIODevice::WriteOnly|QIODevice::NewOnly))
            window.appendEvent("titan.swing_diagnostic", "Could not open requested diagnostic log.");
#ifndef APOLLO_DEVELOPMENT
        nativeSwingTrace.setFileName(QDir(swingTraceRoot).filePath(QString("native-vision-%1.jsonl").arg(nativeBridge.monotonicNs())));
        if(!nativeSwingTrace.open(QIODevice::WriteOnly|QIODevice::NewOnly))window.appendEvent("titan.swing_diagnostic","Could not open requested native measurement log.");
#endif
    }
    const auto swingTraceStart=nativeBridge.monotonicNs();
    cvWindow.onFrame=[&](const apollo::cv::FrameResult& frame) {
        if(pinpoint.ownsOutput())return;
        QByteArray paidFeedback=frame.feedback;
        // In-memory signature-verified lease snapshot only; no networking or disk access here.
        if(account.protectedExecutionRunning() && !account.executionAllowed()){account.authorizationLost();return;}
#ifndef APOLLO_DEVELOPMENT
        const auto visionState=cvWindow.workerHost().status();
        const bool activeVision=visionState.visionRunning&&!visionState.visionPending;
        // Capture-only frames can arrive before any script or license is started.
        // They must neither stop capture nor advance an engine's initial handshake.
        if(activeVision&&!cvWindow.paidProduct().isEmpty()&&cvWindow.paidProduct()!=account.currentProduct()){cvWindow.stopForAuthorizationLoss();return;}
        if(activeVision&&(cvWindow.isAimScript()||cvWindow.isMeterScript())){
            const auto result=account.processSwing(frame,readControllerInput());paidFeedback=result.feedback;
            if(paidFeedback.isEmpty()){cvWindow.aimControls().disarm();if(cvWindow.isAimScript())stopAimFeedback();else stopFeedback();cvWindow.aimControls().setStatus(result.status);cvWindow.setTitanFeedbackStatus(result.status);return;}
        }
#endif
#ifdef APOLLO_INTERNAL_TOOLS
        datasetStudio.offerPitchFrame(frame);
#endif
        if(cvWindow.isSwingScript()) {
            if(swingTrace.isOpen()) {
                const auto now=nativeBridge.monotonicNs();
                if(now-swingTraceStart>240'000'000'000ULL || swingTrace.size()>16*1024*1024) swingTrace.close();
                else {
                    const auto state=nativeBridge.status();
                    const auto sent=nativeBridge.feedbackStatus();
                    const auto input=nativeBridge.controllerInput();
                    const auto active=swingReceiver();
                    const QJsonObject row{{"observed_ns",qint64(now)},{"captured_ns",qint64(frame.capturedNs)},
                        {"fresh",state.hasControllerData},{"input_ns",qint64(input.receivedNs)},
                        {"input_sticks",QJsonArray{state.input.sticks[0],state.input.sticks[1]}},
                        {"output_sticks",QJsonArray{state.output.sticks[0],state.output.sticks[1]}},
                        {"input_buttons",int(state.input.buttons)},{"output_buttons",int(state.output.buttons)},
                        {"output_sequence",qint64(state.output.sequence)},{"sent",qint64(sent.sent)},
                        {"dropped",qint64(sent.dropped)},{"last_sent_ns",qint64(sent.lastSentNs)},
                        {"receiver",active.has_value()},{"enabled",cvWindow.swingControls().enabled()},
                        {"feedback",QString::fromLatin1(frame.feedback.toHex())}};
                    swingTrace.write(QJsonDocument(row).toJson(QJsonDocument::Compact)+'\n');
                    swingTrace.flush();
                }
            }
            auto& controls=cvWindow.swingControls();
            const auto receiver=swingReceiver();
            QByteArray swingFeedback=frame.feedback;
            QString nativeSwingStatus;
#ifndef APOLLO_DEVELOPMENT
            const auto nativeResult=account.processSwing(frame);
            QJsonArray runtimeZone;
            if(nativeResult.alignedZone)for(double value:*nativeResult.alignedZone)runtimeZone.append(value);
            cvWindow.setNativeSwingZone(runtimeZone);
            if(nativeSwingTrace.isOpen()){
                if(nativeBridge.monotonicNs()-swingTraceStart>240'000'000'000ULL || nativeSwingTrace.size()>32*1024*1024)nativeSwingTrace.close();
                else {auto row=account.swingDiagnostic();row["sequence"]=qint64(frame.sequence);row["captured_ns"]=qint64(frame.capturedNs);nativeSwingTrace.write(QJsonDocument(row).toJson(QJsonDocument::Compact)+'\n');}
            }
            swingFeedback=nativeResult.feedback;nativeSwingStatus=nativeResult.status;
            if(swingFeedback.isEmpty()){
                controls.disarm();stopSwingFeedback();controls.setRuntimeStatus(nativeSwingStatus);return;
            }
            controls.setRuntimeStatus(nativeSwingStatus);
#endif
            if(!controls.enabled() || deviceMaintenance || !nativeBridge.status().hasControllerData ||
               !receiver || frame.capturedNs<swingEnabledNs)return;
            const auto bytes=std::span(reinterpret_cast<const std::uint8_t*>(swingFeedback.constData()),static_cast<std::size_t>(swingFeedback.size()));
            if(bytes.size()==apollo::titan::SwingFeedbackRouter::Payload{}.size()) {
                std::uint32_t revision=0;for(int i=22;i<26;++i)revision=(revision<<8)|bytes[i];
                if(revision!=controls.revision())return;
            }
            const auto now=apollo::titan::NativeBridge::monotonicNs();
            const auto packet=swingRouter.prepare(bytes,frame.capturedNs,now,controls.revision());
            if(!packet) {
                // Drop stale input and cancel waiting actions. A committed,
                // bounded full swing can finish instead of becoming a check
                // swing. Explicit user Stop still cancels immediately.
                const auto reason=QString::fromStdString(swingRouter.error());
                if(swingRouter.retryable()) {
                    nativeBridge.suspendSwingFeedback();
                    if(auto neutral=swingRouter.suspend();neutral)
                        (void)nativeBridge.submitFeedback(*neutral,now+10'000'000ULL,receiver);
                }
                else controls.disarm();
                controls.setStatus(reason);return;
            }
            lastSwingReceiver=receiver;
            const auto ttl=(unsigned((*packet)[20])<<8)|(*packet)[21];
            const auto expiry=std::min<std::uint64_t>(frame.capturedNs+75'000'000ULL,now+ttl*1'000'000ULL);
            if(!nativeBridge.submitFeedback(*packet,expiry,receiver)) {
                controls.disarm();controls.setStatus("Auto Swing stopped: controller output unavailable.");return;
            }
#ifndef APOLLO_DEVELOPMENT
            account.recordSwingTrigger(*packet);
#endif
            controls.setStatus(!nativeSwingStatus.isEmpty()?nativeSwingStatus:(*packet)[5]==3?"One swing scheduled. Watch the pitch prediction in the preview.":
                "Auto Swing enabled. Waiting for a confirmed strike prediction.");
            return;
        }
        if(cvWindow.isFishingScript()) {
            auto& controls=cvWindow.fishingControls();
            const auto receiver=fishingReceiver();
            if(!controls.enabled() || deviceMaintenance || !nativeBridge.status().hasControllerData ||
               !receiver || frame.capturedNs<fishingEnabledNs)return;
            const auto bytes=std::span(reinterpret_cast<const std::uint8_t*>(frame.feedback.constData()),static_cast<std::size_t>(frame.feedback.size()));
            // Settings are delivered asynchronously. Old-generation frames may
            // arrive after a toggle; they must not arm the new session.
            if(bytes.size()==28) {
                std::uint32_t revision=0;for(int i=22;i<26;++i)revision=(revision<<8)|bytes[i];
                if(revision!=controls.revision())return;
            }
            const auto now=apollo::titan::NativeBridge::monotonicNs();
            const auto packet=fishingRouter.prepare(bytes,frame.capturedNs,now,controls.revision());
            if(!packet) {
                const auto reason=QString::fromStdString(fishingRouter.error());
                if(fishingRouter.retryable()) {
                    // Expired output is cancelled, never played late. Restart
                    // the worker handshake at most four times per second while
                    // retaining the explicit user enable across brief jitter.
                    stopFishingFeedback();
                    if(now>=fishingEnabledNs && now-fishingEnabledNs>=250'000'000ULL) {
                        fishingEnabledNs=now;
                        controls.resynchronize(reason);
                        window.appendEvent("titan.fishing_recovery",QString("%1 Frame age: %2 ms.")
                            .arg(reason).arg(now>=frame.capturedNs?(now-frame.capturedNs)/1e6:0,0,'f',1));
                    } else controls.setStatus(reason);
                } else controls.disarm(reason);
                return;
            }
            const auto ttl=(unsigned((*packet)[20])<<8)|(*packet)[21];
            const auto expiry=std::min<std::uint64_t>(frame.capturedNs+75'000'000ULL,now+ttl*1'000'000ULL);
            lastFishingReceiver=receiver;
            if(!nativeBridge.submitFeedback(*packet,expiry,receiver)) {
                controls.disarm("Fishing stopped: Titan feedback unavailable.");return;
            }
            controls.setStatus("Auto-fishing enabled. Watch the preview for bobber tracking and fishing state.");
            return;
        }
        if(cvWindow.isAimScript()) {
            auto& controls=cvWindow.aimControls();
            const auto receiver=aimReceiver();
            if(!controls.enabled() || deviceMaintenance || !receiver || !nativeBridge.status().hasControllerData) return;
            const auto now=apollo::titan::NativeBridge::monotonicNs();
            const auto hold=nativeBridge.aimHold(controls.button());
            const auto fire=nativeBridge.aimHold(17);
            if(!hold.held && (!controls.recoilEnabled() || !fire.held)) aimReadyForHold=true;
            const bool held=aimReadyForHold && hold.held && frame.capturedNs>=hold.pressedNs;
            const bool firing=aimReadyForHold && fire.held && frame.capturedNs>=fire.pressedNs;
            const auto bytes=std::span(reinterpret_cast<const std::uint8_t*>(paidFeedback.constData()),static_cast<std::size_t>(paidFeedback.size()));
            const auto packet=aimRouter.prepare(bytes,frame.capturedNs,now,controls.button(),controls.revision(),held,
                {controls.recoilEnabled(),controls.recoilX(),controls.recoilY(),firing});
            if(!packet) { stopAimFeedback(); controls.setStatus(QString::fromStdString(aimRouter.error())); return; }
            lastAimReceiver=receiver;
            const auto ttl=(unsigned((*packet)[22])<<8)|(*packet)[23];
            const auto expiry=std::min<std::uint64_t>(frame.capturedNs+50'000'000ULL,now+ttl*1'000'000ULL);
            const auto requirement=((*packet)[5]&1)?std::optional<apollo::titan::AimHold>(hold):std::nullopt;
            const auto recoilRequirement=((*packet)[5]&2)?std::optional<apollo::titan::AimHold>(fire):std::nullopt;
            if(!nativeBridge.submitFeedback(*packet,expiry,receiver,std::nullopt,requirement,recoilRequirement)) {
                stopAimFeedback(); controls.setStatus("Aim feedback dropped; waiting for fresh input."); return;
            }
            controls.setStatus(!aimReadyForHold?(controls.recoilEnabled()?"Release R2 / RT and the aim button to arm output.":"Release the activation button to arm aiming."):
                (*packet)[5]==3?"Tracking with recoil resistance while firing.":
                (*packet)[5]==2?"Recoil resistance active while firing; no target assistance.":
                (*packet)[5]==1?"Tracking; stick correction queued for the controller.":
                !hold.held?(controls.recoilEnabled()?"Hold the aim button to assist; hold R2 / RT for recoil resistance.":"Hold your activation button to aim."):
                "No target inside the aiming radius.");
            return;
        }
        const auto receiver=meterReceiver();
        if(!cvWindow.titanFeedbackEnabled() || deviceMaintenance || !nativeBridge.status().hasControllerData || !receiver) return;
        const auto now=apollo::titan::NativeBridge::monotonicNs();
        const auto bytes=std::span(reinterpret_cast<const std::uint8_t*>(paidFeedback.constData()),static_cast<std::size_t>(paidFeedback.size()));
        const auto packet=meterRouter.prepare(bytes,frame.capturedNs,now);
        if(!packet) {
            const auto reason=QString::fromStdString(meterRouter.lastError());
            stopFeedback();
            cvWindow.setTitanFeedbackStatus(reason);
            return;
        }
        const auto physicalInput=readControllerInput();
        cvWindow.setControllerInput(physicalInput);
        const auto flags=(*packet)[5];
        if (flags && !cvWindow.hasCurrentControllerPress(frame)) {
            stopFeedback();
            cvWindow.setTitanFeedbackStatus("Waiting for a fresh frame from the current Square / X press.");
            return;
        }
        const auto ttl=(static_cast<unsigned>((*packet)[20])<<8)|(*packet)[21];
        const auto expiry=std::min<std::uint64_t>(frame.capturedNs+75'000'000ULL,now+ttl*1'000'000ULL);
        const auto expectedPress=flags?std::optional<std::uint64_t>(frame.controller->pressGeneration):std::nullopt;
        lastMeterReceiver=receiver;
        if(!nativeBridge.submitFeedback(*packet,expiry,receiver,expectedPress)) {
            stopFeedback();
            cvWindow.setTitanFeedbackStatus("Controller output was not queued. Waiting for a fresh connection and frame.");
            return;
        }
        cvWindow.setTitanFeedbackStatus(flags==3?"Release queued for the controller.":
            flags==1?"Meter tracked. Waiting for the release point.":
            physicalInput.squareHeld?"Auto-release armed. Looking for the meter.":"Hold Square / X to look for your shot meter.");
    };
    auto refreshDevices=[&]{
        // Disconnected verification must not query real HID devices. A driver
        // can block synchronous product-string reads even without a connection.
        if(noHardware){discoveryComplete=true;devicePresent=false;return;}
        if(!discovery.valid()) discovery=std::async(std::launch::async,[]{return apollo::devices::discoverDevices();});
    };
    bool pitchingSetupConnection{};
    auto disconnect=[&]{
        roblox.disarm();
        if(!pitchingSetupConnection && !(deviceMaintenance&&pinpoint.preparingTitan()))pinpoint.disarm("Pitching stopped. Controller disconnected.");
        startupConnection.cancel();
        remoteStartupPending=false;
        connectionTimeout.stop();
        slotRefresh.reset();
        cvWindow.aimControls().setAvailability(false,false,"Connect your controller output to enable aiming.");
        cvWindow.fishingControls().setAvailability(false,false,"Connect Titan to enable fishing.");
        cvWindow.swingControls().setAvailability(false,false,"Connect your controller output to enable Auto Swing.");
        cvWindow.setTitanFeedbackAvailable(false,"Connect your controller output to enable auto-release.");
        // Keep device sequence continuity when PROG reconnects while the GPC
        // remains powered by OUTPUT. No queued intent survives disconnect.
        nativeBridge.disconnect();
        cvWindow.setControllerInput(readControllerInput());
        window.setSessionActive(false);
        window.clearControllerState("Connection stopped");
    };
    auto connect=[&]{
        if(noHardware || deviceMaintenance || slotsWindow.busy()) return;
        if(nativeBridge.remoteSelected()&&nativeBridge.remoteConfiguration().pairingId.isNull()){
            if(window.onConnectionSetupRequested)window.onConnectionSetupRequested();return;
        }
        disconnect(); connectionError.clear();
        observedFrames=0;lastSequence=0;firstObservedNs=0;lastObservedNs=0;observedNonNeutral=false;
        if(nativeBridge.remoteSelected())nativeBridge.selectRemoteScript(cvWindow.selectedScriptPath());
        nativeBridge.connect(); connectionTimeout.start(nativeBridge.remoteSelected()?25000:5000);
        slotRefresh.requestNow();
        window.setSessionActive(true);
        window.appendEvent("controller.connect_requested",nativeBridge.remoteSelected()?"Connecting USB DualSense through PS5 Remote Play.":"Opening direct Titan Two HID monitoring.");
    };
    window.onConnectRequested=connect; window.onDisconnectRequested=disconnect; window.onRefreshRequested=refreshDevices;
    const auto applyConnection=[&](bool xbox,bool remote,const apollo::remote::Configuration& config) {
        xboxConsole=xbox;
        nativeBridge.configureRemote(remote,config);
        cvWindow.setRemotePlay(remote);
        cvWindow.swingControls().setConsole(xbox);
        window.setConnectionSelection(xbox,remote);
        if(!writeJson(connectionConfigPath,{{"console",xbox?"xbox":"ps5"},{"remote",remote},
            {"pairingId",config.pairingId.toString(QUuid::WithoutBraces)},{"autoConnect",config.autoConnect}}))
            QMessageBox::warning(&window,"Connection settings","The connection changed, but its settings could not be saved.");
        connectionError.clear();
        window.setBridgeStatus("Disconnected",remote?"Connect your PS5, then start your script.":"Start your script to connect Titan and prepare slot 1.",false,!noHardware);
        window.appendEvent("controller.transport",QString("%1 / %2 selected. Scripts are off.").arg(xbox?"Xbox":"PS5",remote?"Remote Play":"Titan Two"));
    };
    window.onConnectionSelectionRequested=[&](bool xbox,bool remote) {
        if((xbox&&remote)||deviceMaintenance||slotsWindow.busy())return;
        if(xbox==xboxConsole&&remote==nativeBridge.remoteSelected())return;
        cvWindow.stopForClose();account.stopPackage();disconnect();
        const auto config=nativeBridge.remoteConfiguration();
        applyConnection(xbox,remote,config);
        if(remote&&config.pairingId.isNull())window.onConnectionSetupRequested();
    };
    window.onConnectionSetupRequested=[&]{
        if(deviceMaintenance||slotsWindow.busy())return;
        // Setup owns a manual-only test connection. Release the app connection
        // before opening the modal UI; a canceled setup never rearms scripts.
        cvWindow.stopForClose();account.stopPackage();disconnect();
        apollo::app::ConnectionDialog dialog(nativeBridge.remoteSelected(),nativeBridge.remoteConfiguration(),&window);
        if(dialog.exec()!=QDialog::Accepted)return;
        applyConnection(xboxConsole,dialog.remoteSelected(),dialog.configuration());
        if(dialog.connectRequested())connect();
    };
    QObject::connect(window.menuBar()->addAction("Connection"),&QAction::triggered,&window,[&]{window.onConnectionSetupRequested();});
    slotsWindow.onReadSlots=[&]{
        if(deviceMaintenance || nativeBridge.remoteSelected()) return;
        if(!nativeBridge.status().receiverActive) connect();
        slotRefresh.requestNow();
    };
    window.canClose=[&]{
        if(slotsWindow.busy()){window.onTitanSlotsRequested();return false;}
        networkTiming.stop();
#ifdef APOLLO_INTERNAL_TOOLS
        datasetStudio.stopForClose();
#endif
        cvWindow.stopForClose();disconnect();return true;
    };
    apollo::app::UpdateDialog updateDialog(updates,&window);
    window.onUpdatesRequested=[&]{updateDialog.openUpdates();};
    updates.restartBlockReason=[&]() -> QString {
        if(slotsWindow.busy()||deviceMaintenance) return "Finish Titan programming before restarting.";
#ifdef APOLLO_INTERNAL_TOOLS
        if(datasetStudio.updateBlocked()) return "Finish training, annotation or pitch recording before restarting.";
#endif
        return {};
    };
    bool preparingUpdate=false;
    const auto ordinaryClose=window.canClose;
    window.canClose=[&]{return !preparingUpdate&&ordinaryClose();};
    updates.restartRequested=[&]{
        if(preparingUpdate||!updates.restartBlockReason().isEmpty())return;
#ifdef APOLLO_INTERNAL_TOOLS
        if(!datasetStudio.saveForUpdate()){
            QMessageBox::warning(&updateDialog,"Update postponed","Apollo could not save the current annotations. Finish or save your review before restarting.");return;
        }
#endif
        preparingUpdate=true;
        QList<QPointer<QWidget>> disabled;
        for(auto* widget:QApplication::topLevelWidgets())if(widget->isEnabled()){widget->setEnabled(false);disabled<<widget;}
        networkTiming.stop();
        cvWindow.stopForClose();
        auto* timer=new QTimer(&updates);auto elapsed=std::make_shared<QElapsedTimer>();elapsed->start();timer->setInterval(100);
        QObject::connect(timer,&QTimer::timeout,&updates,[&,timer,elapsed,disabled]{
            const auto state=cvWindow.workerHost().state();
            if(state!=apollo::cv::WorkerState::Stopped&&state!=apollo::cv::WorkerState::Fault&&elapsed->elapsed()<10000)return;
            timer->stop();timer->deleteLater();preparingUpdate=false;
            // Flush/disarm feedback before handing off replacement. A failed
            // update remains disconnected; it never restores controller output.
            disconnect();window.saveLayout();
            if((state==apollo::cv::WorkerState::Stopped||state==apollo::cv::WorkerState::Fault)&&updates.apply()){
                window.close();QApplication::quit();return;
            }
            for(const auto& widget:disabled)if(widget)widget->setEnabled(true);
            QMessageBox::warning(&updateDialog,"Update postponed","Apollo could not safely restart. Your installed version is unchanged. Stop active work and try again.");
        });timer->start();
    };
    QObject::connect(&updates,&apollo::updates::Controller::changed,&window,[&]{
        if(updates.state()==apollo::updates::Controller::State::Available)updateDialog.openUpdates();
    });
    slotsWindow.onSuspendTitan=[&]{
        resumeAfterMaintenance=sourceStatus().receiverActive;deviceMaintenance=true;disconnect();
        window.appendEvent("titan.import_started","Temporarily releasing PROG for the Titan import task.");
    };
    slotsWindow.onResumeTitan=[&]{
        deviceMaintenance=false;
        window.appendEvent("titan.import_finished","The Titan import task released PROG.");
        if(resumeAfterMaintenance){resumeAfterMaintenance=false;pitchingSetupConnection=pinpoint.preparingTitan();connect();pitchingSetupConnection=false;}
    };
    std::vector<apollo::app::ScriptReceiver> receivers;
    for(const auto& resource:apollo::app::builtinResources()) {
        const auto version=resource.receiverVersion.split('.');
        receivers.push_back({resource.pythonPath(),resource.controllerReference(),resource.receiverTitle,
            version.value(0).toInt(),version.value(1).toInt()});
    }
    apollo::app::TitanScriptStart scriptStart(std::move(receivers),{
        [&] {return apollo::app::TitanScriptStart::Snapshot{nativeBridge.slotStatus(),nativeBridge.activeScript(),
            sourceStatus().receiverActive,deviceMaintenance||slotsWindow.busy(),
            slotsWindow.startupProgramResult(),slotsWindow.programmingDetail()};},
        connect,
        [&] {slotsWindow.onReadSlots();},
        [&] {slotsWindow.cancelStartupProgram();},
        [&](int slot) {return slotsWindow.onActivateSlot(slot);},
        [&](const QString& path,const QString& title) {
            slotsWindow.setNativeSlotStatus(nativeBridge.slotStatus());
            return slotsWindow.programStartupSource(path,title);
        }});
    apollo::app::TitanScriptStart pitchingStart({{QCoreApplication::applicationFilePath(),"apollo-controller:universal","Apollo Universal",1,0}},{
        [&]{return apollo::app::TitanScriptStart::Snapshot{nativeBridge.slotStatus(),nativeBridge.activeScript(),sourceStatus().receiverActive,deviceMaintenance||slotsWindow.busy(),slotsWindow.startupProgramResult(),slotsWindow.programmingDetail()};},
        connect,[&]{slotsWindow.onReadSlots();},[&]{slotsWindow.cancelStartupProgram();},[&](int slot){nativeBridge.clearFeedback();return nativeBridge.activateSlot(slot);},
        [&](const QString& path,const QString& title){slotsWindow.setNativeSlotStatus(nativeBridge.slotStatus());return slotsWindow.programStartupSource(path,title);}});
    cvWindow.captureStartBlockReason=[&]{return pinpoint.ownsCapture()?QString("Pitching capture is closing. Switch to Batting and start vision when it finishes."):QString{};};
    cvWindow.setPitchingControls(&pinpoint,[&](bool active){if(active)pinpoint.openPractice();else pinpoint.leavePractice();});
    pinpoint.captureAvailable=[&]{const auto state=cvWindow.workerHost().state();return state==apollo::cv::WorkerState::Stopped||state==apollo::cv::WorkerState::Fault;};
    pinpoint.captureSetup=[&]{const auto c=cvWindow.pitchingCaptureRuntime();return apollo::app::PitchCapture{c.pythonExecutable,c.workerPath,cvWindow.pitchingCaptureName(),c.width,c.height,c.fps,c.deviceIndex};};
    pinpoint.prepareTitan=[&]{pitchingSetupConnection=true;const auto result=pitchingStart.prepare(QCoreApplication::applicationFilePath(),static_cast<qint64>(nativeBridge.monotonicNs()/1'000'000));pitchingSetupConnection=false;return result;};
    pinpoint.cancelSetup=[&]{pitchingStart.cancel();};
    pinpoint.onPreview=[&](const QByteArray& jpeg,quint64 capturedNs){cvWindow.showPitchingPreview(jpeg,capturedNs);};
    pinpoint.onPreviewStopped=[&]{cvWindow.clearPitchingPreview();};
    pinpoint.takeOutput=[&]{
        scriptStart.cancel();cvWindow.aimControls().disarm();cvWindow.fishingControls().disarm();cvWindow.swingControls().disarm();
        cvWindow.setTitanFeedbackAvailable(false,"Assisted Pitching owns controller output.");
        cvWindow.stopForPitching();nativeBridge.clearFeedback();
    };
    pinpoint.returnOutput=[&]{account.configureSwing(cvWindow.swingControls().settings());nativeBridge.clearFeedback();};
    QObject::connect(&app,&QCoreApplication::aboutToQuit,&pinpoint,[&]{pinpoint.leavePractice();});
    apollo::app::RemoteVisionStart remoteVisionStart;
    cvWindow.prepareVisionStart=[&](const QString& path) {
        if(!pinpoint.ownsOutput()&&pinpoint.ownsCapture())return apollo::app::VisionPreparation{apollo::app::VisionPreparation::Pending,"Waiting for pitching capture to close..."};
        if(pinpoint.ownsOutput())return apollo::app::VisionPreparation{apollo::app::VisionPreparation::Failed,"Switch to Batting before starting another script."};
#ifndef APOLLO_DEVELOPMENT
        const auto product=scriptProduct(path);
        if(!product.isEmpty()){
            account.selectProduct(product);account.requestSwingExecution();
            const auto error=account.swingExecutionError();
            if(!error.isEmpty()&&account.executionPreparing())return apollo::app::VisionPreparation{apollo::app::VisionPreparation::Pending,"Verifying script access and preparing its engine..."};
            if(!error.isEmpty())return apollo::app::VisionPreparation{apollo::app::VisionPreparation::Failed,error};
        }
#endif
#ifdef APOLLO_MANAGED_MODELS
        // Auto Green's color/meter tracker has no neural weights. Only model-
        // based products use delivery; inference and licensed output stay local.
        if(product=="auto-swing"||product=="aim-engine"){
            const auto target=product=="aim-engine"?cvWindow.aimControls().gameTarget():QString("default");
            if(target.isEmpty()&&cvWindow.aimControls().gamesPending())return apollo::app::VisionPreparation{apollo::app::VisionPreparation::Pending,"Loading available games..."};
            if(target.isEmpty())return apollo::app::VisionPreparation{apollo::app::VisionPreparation::Failed,"Choose a game in Aim Engine controls before starting vision."};
            models.prepare(product,target,APOLLO_VERSION,[&](const QString& p,const QString& target,apollo::licensing::ModelDelivery::Done done){account.requestModelAssignment(p,target,std::move(done));});
            if(product=="aim-engine")cvWindow.aimControls().setGameModelStatus(models.error().isEmpty()?models.detail():models.error());
            if(!models.error().isEmpty())return apollo::app::VisionPreparation{apollo::app::VisionPreparation::Failed,models.error()};
            if(!models.ready())return apollo::app::VisionPreparation{apollo::app::VisionPreparation::Pending,models.detail(),40 + 30 * models.bundlePercent() / 100};
            QJsonObject calibrations;
            for(const auto& camera:{"retro","strike-zone-2"})for(const auto& transport:{"titan","remote-play"})for(int button=1;button<=3;++button){
                const auto context=QString(camera)+"-"+transport+"-"+QString::number(button);const auto file=models.calibration(context);
                if(!file.isEmpty())calibrations.insert(context,file);
            }
            if(!cvWindow.installManagedModel(product,models.manifest(),calibrations))return apollo::app::VisionPreparation{apollo::app::VisionPreparation::Failed,"The approved model or calibration is incompatible. Stop vision and retry."};
        }
#endif
        apollo::app::VisionPreparation connection;
        if(nativeBridge.remoteSelected()){
            if(!nativeBridge.selectRemoteScript(path))return apollo::app::VisionPreparation{apollo::app::VisionPreparation::Failed,"This script currently requires Titan Two."};
            const auto status=nativeBridge.status();
            connection=remoteVisionStart.prepare(!nativeBridge.remoteConfiguration().pairingId.isNull(),status.hasControllerData,
                status.receiverActive,connectionError.isEmpty()&&status.state==apollo::titan::State::Fault?status.detail:connectionError,
                static_cast<qint64>(nativeBridge.monotonicNs()/1'000'000),connect);
        }else{
            connection=scriptStart.prepare(path,static_cast<qint64>(nativeBridge.monotonicNs()/1'000'000));
        }
        connection.startupPercent=70;
        return connection;
    };
    cvWindow.onCancelVisionStart=[&]{
#ifdef APOLLO_MANAGED_MODELS
        models.cancel();
#endif
        scriptStart.cancel();if(remoteVisionStart.cancel())disconnect();
    };
    cvWindow.outputPreparation=[&]() -> apollo::app::VisionPreparation {
        using Preparation=apollo::app::VisionPreparation;
        if(!cvWindow.isSwingScript()&&!cvWindow.isAimScript()&&!cvWindow.isMeterScript()&&!cvWindow.isFishingScript())return {};
#ifndef APOLLO_DEVELOPMENT
        if(!scriptProduct(cvWindow.selectedScriptPath()).isEmpty()) {
            auto error=account.swingExecutionError();if(error.isEmpty())error=account.swingConfigurationError();
            if(!error.isEmpty()&&account.executionPreparing())return {Preparation::Pending,"Verifying script access and preparing its engine..."};
            if(!error.isEmpty())return {Preparation::Failed,error};
        }
#endif
        if(deviceMaintenance||slotsWindow.busy())return {Preparation::Pending,"Finishing Titan slot setup..."};
        const auto status=sourceStatus();
        if(!connectionError.isEmpty())return {Preparation::Failed,connectionError};
        if(status.state==apollo::titan::State::Fault)return {Preparation::Failed,status.detail};
        if(status.state==apollo::titan::State::Stale)return {Preparation::Failed,nativeBridge.remoteSelected()?QString("Controller input paused. Check the USB controller and Remote Play connection."):QString("Controller input paused. Check the Titan USB connection and reconnect.")};
        if(status.hasControllerData&&devicePresent)return {};
        if(status.receiverActive||!discoveryComplete)return {Preparation::Pending,nativeBridge.remoteSelected()?QString("Waiting for Remote Play controller input..."):QString("Waiting for Titan controller input...")};
        return {Preparation::Failed,nativeBridge.remoteSelected()?QString("Connect PS5 Remote Play, then start vision again."):QString("Connect the Titan Two PROG port to this PC, then start vision again.")};
    };
    QObject::connect(&connectionTimeout,&QTimer::timeout,&window,[&]{
        const auto status=sourceStatus();
        if(status.hasControllerData) return;
        disconnect(); connectionError=status.state==apollo::titan::State::Fault?status.detail:
                nativeBridge.remoteSelected()?"Remote Play did not connect. Check PS5 pairing, close other Remote Play sessions and reconnect.":"Titan Two did not provide controller reports. Check the PROG connection and reconnect.";
    });
    QTimer refresh; refresh.setInterval(16);
    QObject::connect(&refresh,&QTimer::timeout,&window,[&]{
        if(discovery.valid()&&discovery.wait_for(std::chrono::seconds(0))==std::future_status::ready) {
            try {
                const auto devices=discovery.get(); devicePresent=false;
                for(const auto& d:devices) if(d.vendorId==0x2508&&d.productId==0x0032) devicePresent=true;
                discoveryComplete=true;
            } catch(...) { discoveryComplete=true; }
        }
        if(nativeBridge.remoteSelected())devicePresent=true;
        window.setDeviceIdentity(nativeBridge.remoteSelected()?"PS5 Remote Play · USB DualSense":devicePresent?"Titan Two  ·  USB detected":"Titan Two");
        if(remoteStartupPending&&!deviceMaintenance&&!slotsWindow.busy()&&!preparingUpdate){remoteStartupPending=false;connect();}
        // --connect preserves the explicit diagnostic path without scheduling
        // a second attempt alongside normal discovery.
        if(startupConnection.takeRequest(devicePresent||parser.isSet("connect"),deviceMaintenance||slotsWindow.busy()||preparingUpdate,sourceStatus().receiverActive)) {
            window.appendEvent("titan.startup_connect",devicePresent?"Titan Two detected; connecting automatically.":"Explicit startup connection requested.");
            connect();
        }
        const auto s=sourceStatus();
        if(!nativeBridge.remoteSelected() && !deviceMaintenance && !slotsWindow.busy() && s.receiverActive &&
           slotRefresh.takeRequest(nativeBridge.slotStatus(),apollo::titan::NativeBridge::monotonicNs()))
            (void)nativeBridge.requestSlots();
        const auto activeSlot=nativeBridge.activeScript();
        if(!deviceMaintenance)slotsWindow.setActiveSlot(activeSlot?activeSlot->slot:0);
        const auto slotStatus = nativeBridge.slotStatus();
        slotsWindow.setNativeSlotStatus(slotStatus);
        cvWindow.setControllerInput(readControllerInput());
        bool aimLicensed=true,meterLicensed=true;
        QString paidReason;
#ifndef APOLLO_DEVELOPMENT
        aimLicensed=account.currentProduct()=="aim-engine"&&account.swingOutputReady();
        meterLicensed=account.currentProduct()=="auto-green"&&account.swingOutputReady();
        paidReason=account.swingExecutionError();if(paidReason.isEmpty())paidReason=account.swingConfigurationError();
#endif
        cvWindow.setTitanFeedbackAvailable(meterLicensed && !deviceMaintenance && s.hasControllerData && devicePresent && meterReceiverActive(),
            !meterLicensed&&!paidReason.isEmpty()?paidReason:nativeBridge.remoteSelected()?QString("Connect the USB DualSense and press Start vision to prepare Auto Green."):QString("Press Start vision to connect Titan and prepare Auto Green in slot 1."));
        const auto aimState=cvWindow.workerHost().status();
        const bool robloxRemote = nativeBridge.remoteSelected();
        QString robloxBlock;
        if (preparingUpdate || deviceMaintenance || slotsWindow.busy() || slotStatus.activationPending)
            robloxBlock = "Wait for Apollo to finish the current operation.";
        else if (pinpoint.ownsOutput() || cvWindow.preparingVision() || aimState.visionRunning || aimState.visionPending)
            robloxBlock = "Stop vision or Assisted Pitching to use the clicker.";
        else if (!s.hasControllerData || !devicePresent)
            robloxBlock = robloxRemote ? "Connect a USB DualSense through PS5 Remote Play." : "Connect a controller through Titan Two.";
        else if (!robloxRemote && (!activeSlot || !apollo::titan::isApolloUniversal(*activeSlot)))
            robloxBlock = "Activate Apollo Universal v1.00 in Titan Slots.";
        const auto robloxButton = xboxConsole ? apollo::core::Button::West : apollo::core::Button::South;
        roblox.setAvailability(xboxConsole ? "Xbox X" : "PlayStation Cross (×)", robloxBlock);
        if (roblox.running() && robloxTitanSlot && robloxTitanSlot != activeSlot)
            roblox.disarm("Titan slot changed. Press Start to resume.");
        if (roblox.running()) {
            roblox.observeOutput(s.input, s.output, robloxButton);
            const auto now = nativeBridge.monotonicNs();
            const int interval = roblox.intervalMs();
            if (robloxRemote) {
                if (s.input.pressed(robloxButton)) {
                    nativeBridge.cancelRemoteCross();
                } else if (!lastRemoteTapNs || now - lastRemoteTapNs >= std::uint64_t(interval) * 1'000'000) {
                    if (nativeBridge.tapRemoteCross()) lastRemoteTapNs = now;
                    else roblox.disarm("Controller input paused. Press Start to retry.");
                }
            } else if (activeSlot) {
                robloxTitanSlot = activeSlot;
                if (s.input.pressed(robloxButton) || s.input.pressed(apollo::core::Button::East))
                    titanFaceTap.stop(nativeBridge);
                else if (!titanFaceTap.advance(nativeBridge, *activeSlot, robloxButton, interval, now))
                    roblox.disarm("Controller output stopped. Check Titan and press Start to retry.");
            }
        }
        const auto swingScript=swingReceiver();
#ifndef APOLLO_DEVELOPMENT
        const auto executionError=account.swingExecutionError();
        cvWindow.swingControls().setExecutionAvailability(account.currentProduct()=="auto-swing" && executionError.isEmpty() && account.swingOutputReady(),
            !executionError.isEmpty()?executionError:account.swingConfigurationError());
#endif
        const auto swingPreparation=cvWindow.isSwingScript()&&aimState.visionRunning&&cvWindow.outputPreparation
            ?cvWindow.outputPreparation():apollo::app::VisionPreparation{};
        cvWindow.swingControls().setAvailability(cvWindow.isSwingScript() && (aimState.visionRunning || aimState.visionPending),
            !deviceMaintenance && s.hasControllerData && devicePresent && swingScript.has_value() &&
            aimState.visionRunning && !aimState.visionPending && aimState.state==apollo::cv::WorkerState::Running && aimState.fresh,
            !swingPreparation.detail.isEmpty()?swingPreparation.detail:nativeBridge.remoteSelected()?"Connect the USB DualSense and press Start MLB vision. Test timing in practice.":"Press Start MLB vision to start capture and prepare Auto Swing in Titan slot 1.");
        const auto swingNow=apollo::titan::NativeBridge::monotonicNs();
        const auto swingPhysicalInput=nativeBridge.controllerInput();
        const bool swingStopHeld=s.input.pressed(apollo::core::Button::East); // Physical Circle only.
        // Native physical input only. Existing freshness/enable checks remain
        // authoritative; generated controller output cannot press the shortcut.
        const auto swingR2=nativeBridge.aimHold(17);
        const auto swingLeft=nativeBridge.aimHold(static_cast<unsigned>(apollo::core::Button::Left));
        const auto swingRight=nativeBridge.aimHold(static_cast<unsigned>(apollo::core::Button::Right));
        const bool swingShortcutFresh=!pinpoint.ownsOutput() && cvWindow.isSwingScript() && !deviceMaintenance && devicePresent &&
            swingPhysicalInput.connected && !swingStopHeld && !(swingLeft.held && swingRight.held);
        cvWindow.swingControls().toggleFromController(swingR2.held,swingLeft.held,swingShortcutFresh);
        cvWindow.swingControls().togglePitchBoxFromController(swingR2.held,swingRight.held,swingShortcutFresh);
        if(cvWindow.isSwingScript() && cvWindow.swingControls().editBox() && !deviceMaintenance &&
           lastSwingAdjustmentNs && swingNow>lastSwingAdjustmentNs) {
            // This snapshot validates freshness on the same QPC clock as the
            // edit interval. Status timestamps use GetTickCount64 on Windows;
            // comparing those with QPC can reject every fresh stick report.
            if(swingPhysicalInput.connected)
                cvWindow.swingControls().adjustFromController(swingPhysicalInput.sticks[0],swingPhysicalInput.sticks[1],swingPhysicalInput.sticks[2],swingPhysicalInput.sticks[3],
                    (swingNow-lastSwingAdjustmentNs)/1e9);
        }
        lastSwingAdjustmentNs=swingNow;
        if(cvWindow.swingControls().enabled() && swingStopHeld) {
            cvWindow.swingControls().disarm();
            const auto reason=QString("Stopped by Circle / B. Press R2 / RT + D-pad Left or click Enable Auto Swing to resume swing and PCI.");
            cvWindow.swingControls().setStatus(reason);
            window.appendEvent("titan.swing_manual_stop",QString("%1 Input buttons: %2; output buttons: %3.")
                .arg(reason).arg(s.input.buttons).arg(s.output.buttons));
        }
        const auto fishingScript=fishingReceiver();
        cvWindow.fishingControls().setAvailability(cvWindow.isFishingScript() && (aimState.visionRunning || aimState.visionPending),
            !deviceMaintenance && s.hasControllerData && devicePresent && fishingScript &&
            aimState.visionRunning && !aimState.visionPending && aimState.state==apollo::cv::WorkerState::Running && aimState.fresh,
            "Start vision to prepare Apollo Universal in Titan slot 1.");
        if(cvWindow.fishingControls().enabled() && nativeBridge.aimHold(16).held) {
            cvWindow.fishingControls().disarm("Stopped by manual L2 / LT input. Enable Auto-fishing to resume.");
        }
        const bool aimBusy=cvWindow.isAimScript() && (aimState.visionRunning || aimState.visionPending) && (aimState.state==apollo::cv::WorkerState::Running ||
            aimState.state==apollo::cv::WorkerState::Starting || aimState.state==apollo::cv::WorkerState::Stopping);
        cvWindow.aimControls().setAvailability(aimBusy,aimLicensed && !deviceMaintenance && s.hasControllerData &&
            devicePresent && aimReceiver().has_value() && aimState.visionRunning && !aimState.visionPending && aimState.state==apollo::cv::WorkerState::Running && aimState.fresh,
            !aimLicensed&&!paidReason.isEmpty()?paidReason:nativeBridge.remoteSelected()?QString("Connect the USB DualSense and press Start vision to prepare Aim Engine."):QString("Press Start vision to connect Titan and prepare Aim Engine in slot 1."));
        const bool autoRelease=cvWindow.titanFeedbackEnabled();
        const auto cvState=cvWindow.workerHost().state();
        const QString cvNotice=cvState==apollo::cv::WorkerState::Running?(aimState.visionRunning?" · Computer Vision active":" · Capture active"):
            cvState==apollo::cv::WorkerState::Starting?" · Starting capture":QString{};
        QString title,detail;
        if(nativeBridge.remoteSelected()){title=s.hasControllerData?"PS5 connected":s.receiverActive?"Connecting Remote Play":"Remote Play disconnected";detail=connectionError.isEmpty()?s.detail:connectionError;}
        else if(deviceMaintenance){title="Titan import in progress";detail="The memory-slot manager is using the Titan. Monitoring will resume afterward.";}
        else if(!connectionError.isEmpty()) { title="Connection needs attention"; detail=connectionError; }
        else if(s.hasControllerData&&devicePresent) { title="Connected"; detail="Receiving controller input directly from Titan Two"; }
        else if(s.state==apollo::titan::State::Stale) { title="Waiting for input"; detail="The controller stream paused. Check the Titan USB connection."; }
        else if(s.state==apollo::titan::State::Fault) { title="Connection interrupted"; detail=s.detail; }
        else if(s.receiverActive) { title="Connecting"; detail="Opening the Titan Two PROG interface…"; }
        else { title=devicePresent?"Ready to connect":discoveryComplete?"Titan Two not found":"Looking for Titan Two…"; detail=devicePresent?"Connect to view your controller’s live input":"Connect the Titan Two PROG port to this PC."; }
        const auto connectionState=title+"\n"+detail;
        if(connectionState!=lastConnectionState) {
            lastConnectionState=connectionState;
            window.appendEvent("titan.connection_state",connectionState);
        }
        window.setBridgeStatus(title,detail,s.connected&&devicePresent,!deviceMaintenance); window.setSessionActive(s.receiverActive);
        if(s.hasControllerData&&devicePresent) {
            connectionTimeout.stop();
            window.setControllerState(s.input,nativeBridge.remoteSelected()?QString("USB DualSense · PS5 Remote Play")+cvNotice:(
                autoRelease?QStringLiteral("Titan Two · Direct USB · Square / X auto-release enabled"):
                cvWindow.fishingControls().enabled()?QStringLiteral("Titan Two - Direct USB - Auto-fishing enabled"):
                cvWindow.aimControls().enabled()?QStringLiteral("Titan Two · Direct USB · Aim assistance enabled"):QStringLiteral("Titan Two · Direct USB · Read only"))+cvNotice);
            if(s.sequence!=lastSequence) {
                ++observedFrames; lastSequence=s.sequence;
                if(!firstObservedNs) firstObservedNs=s.lastFrameTimestampNs;
                lastObservedNs=s.lastFrameTimestampNs;
            }
            if(!s.input.neutral()) observedNonNeutral=true;
        } else window.clearControllerState((s.receiverActive?QStringLiteral("Waiting for verified controller data"):QStringLiteral("Connect to monitor your controller"))+cvNotice);
        if (s.hasControllerData && devicePresent)
            window.setControllerOutput(s.output, robloxRemote ? "Sent via PS5 Remote Play" : "Titan Two device monitor");
        // The Connection tab is usually hidden. Keep the live controller
        // and transport work above independent of its formatted report.
        if (!window.diagnosticsVisible()) return;
        const auto feedback=nativeBridge.feedbackStatus();
        const auto& script=activeSlot;
        const auto scriptName=script?QString(robloxRemote?"%1 v%2.%3 (PC receiver %4)":"%1 v%2.%3 (slot %4)").arg(QString::fromStdString(script->title))
            .arg(static_cast<unsigned>(script->majorVersion)).arg(static_cast<unsigned>(script->minorVersion),2,10,QChar('0'))
            .arg(static_cast<unsigned>(script->slot)):QStringLiteral("Unknown");
        if (robloxRemote) {
            window.setDiagnostics(QString("Source: USB DualSense\nOutput: PS5 Remote Play\nFresh physical input: %1\nPC receiver: %2\nReceiver packets consumed: %3; dropped: %4\n%5\n\nRequested output is computed locally. The PS5 does not acknowledge individual button execution here. Check timing in practice.")
                .arg(s.hasControllerData?"yes":"no").arg(scriptName).arg(feedback.sent).arg(feedback.dropped).arg(s.detail));
            return;
        }
        const auto source=QStringLiteral("Titan Two direct Windows HID");
        const auto transport=QStringLiteral("exclusive PROG HID interface; captured monitor protocol");
        const auto stickMonitor=QString("\nPhysical right stick: %1, %2%\nTitan right-stick output: %3")
            .arg(s.input.sticks[2]*100,0,'f',2).arg(s.input.sticks[3]*100,0,'f',2)
            .arg(s.output.connected?QString("%1, %2% (device monitor)").arg(s.output.sticks[2]*100,0,'f',2).arg(s.output.sticks[3]*100,0,'f',2):QString("unavailable"));
        const auto squareMonitor=QString("\nPhysical Square / X: %1\nTitan Square / X output: %2")
            .arg(s.hasControllerData ? (s.input.pressed(apollo::core::Button::West) ? "held" : "released") : "unavailable")
            .arg(s.output.connected ? (s.output.pressed(apollo::core::Button::West) ? "held" : "released") : "unavailable");
        window.setDiagnostics(QString("Source: %1\nTitan USB detected: %2\nFresh controller data: %3\nTransport: %4\nNative receive rate: %5 Hz\nSquare / X auto-release enabled: %6\nGCV messages written: %7; dropped: %8\nActive script: %9\n\n%10")
            .arg(source,devicePresent?"yes":"no",s.hasControllerData?"yes":"no").arg(transport)
            .arg(nativeBridge.receivedHz(),0,'f',1).arg(autoRelease?"yes":"no")
            .arg(feedback.sent).arg(feedback.dropped).arg(scriptName,s.detail)+stickMonitor+squareMonitor+
            QString("\nUSB deadline drops: %1; writes completed after wait: %2")
                .arg(feedback.deadlineDrops).arg(feedback.completedAfterWait));
    });
    refresh.start();
    QTimer enumeration; enumeration.setInterval(3000);
    QObject::connect(&enumeration,&QTimer::timeout,&window,refreshDevices);
    enumeration.start(); refreshDevices(); window.show();
    if(parser.isSet("show-cv")) window.onComputerVisionRequested();
    if(parser.isSet("show-pitching")&&!noHardware)cvWindow.showPitchingControls();
    if(parser.isSet("show-slots")) window.onTitanSlotsRequested();
#ifdef APOLLO_INTERNAL_TOOLS
    if(parser.isSet("show-datasets")){auto* dock=window.panel("datasetStudioDock");dock->show();dock->raise();}
#endif
    if(parser.isSet("show-network-timing")){auto* dock=window.panel("networkTimingDock");dock->show();dock->raise();}
    if(parser.isSet("show-resources")){auto* dock=window.panel("resourceLibraryDock");dock->show();dock->raise();}
    const auto hardwareReport=parser.value("hardware-report");
    if(!hardwareReport.isEmpty()) QTimer::singleShot(10000,&window,[&]{
        const auto s=sourceStatus(); QDir().mkpath(QFileInfo(hardwareReport).absolutePath());
        writeJson(hardwareReport,{{"realHardwareOnly",true},{"usbPresent",devicePresent},{"helperConnected",s.helperConnected},
            {"source","direct Windows HID"},{"nativeReceivedHz",nativeBridge.receivedHz()},
            {"freshControllerData",s.hasControllerData},{"observedLiveUpdates",static_cast<qint64>(observedFrames)},
            {"observedNonNeutral",observedNonNeutral},{"sequence",static_cast<qint64>(s.sequence)},
            {"monitorObservedHz",lastObservedNs>firstObservedNs?(observedFrames-1)*1e9/(lastObservedNs-firstObservedNs):0.0},
            {"physicalOutputEnabled",cvWindow.titanFeedbackEnabled()},{"error",connectionError}});
        window.grab().save(QFileInfo(hardwareReport).absolutePath()+"/apollo-hardware.png");
    });
    if(!smoke.isEmpty()) QTimer::singleShot(500,&window,[&]{
        const bool clean=!window.panel("videoDisplayDock")->isHidden() && !window.panel("computerVisionDock")->isHidden() && !window.panel("titanSlotsDock")->isHidden()
            && cvWindow.workerHost().state()==apollo::cv::WorkerState::Stopped && !cvWindow.titanFeedbackEnabled();
        const bool noData=!window.controllerDataAvailable();
        const auto before=window.findChild<QLabel*>("axis0")->text();
        window.resize(1400,850); window.saveLayout(); window.resize(1440,880); window.restoreLayout();
        const bool restored=window.layoutRestored()&&window.size()==QSize(1400,850);
        QJsonArray panelGeometry;
        for (const auto* id : {"filesDock", "computerVisionDock", "videoDisplayDock", "titanBridgeDock", "detailsDock"}) {
            const auto* dock = window.panel(id);
            panelGeometry.append(QJsonObject{{"id", id}, {"width", dock->width()}, {"height", dock->height()},
                {"minimumWidth", dock->minimumSizeHint().width()}, {"minimumHeight", dock->minimumSizeHint().height()}});
        }
        QDir().mkpath(smoke); const bool screenshot=window.grab().save(smoke+"/apollo.png");
        const bool internalToolsPresent=window.panel("datasetStudioDock")||window.findChild<QAction*>("openDatasetStudio");
        const bool networkTimingPresent=window.panel("networkTimingDock")&&window.findChild<QAction*>("openNetworkTiming");
#ifdef APOLLO_INTERNAL_TOOLS
        const bool toolsPolicy=internalToolsPresent;
#else
        const bool toolsPolicy=!internalToolsPresent;
#endif
        const bool networkIdle=!networkTiming.monitoring()&&!networkTiming.timingFollowing();
        const bool pass=clean&&noData&&restored&&screenshot&&!sourceStatus().receiverActive&&toolsPolicy&&networkTimingPresent&&networkIdle;
        writeJson(smoke+"/results.json",{{"passed",pass},{"internalToolsPresent",internalToolsPresent},{"networkTimingPresent",networkTimingPresent},{"networkMonitoringStarted",networkTiming.monitoring()},{"networkTimingFollowEnabled",networkTiming.timingFollowing()},{"noSimulatedData",noData},{"workspaceVisibleAndIdle",clean},{"layoutRoundTrip",restored},{"unavailableAxisText",before},{"screenshotSaved",screenshot},{"panels",panelGeometry}});
        window.close(); app.exit(pass?0:1);
    });
    if(!verify.isEmpty()) QTimer::singleShot(300,&window,[&]{
        const bool passed=window.layoutRestored()&&window.size()==QSize(1400,850)&&!window.controllerDataAvailable()&&!sourceStatus().receiverActive;
        writeJson(verify+"/restart-results.json",{{"layoutPersistedAcrossProcesses",passed},{"noAutomaticOutput",true},
            {"geometryRestored",window.layoutRestored()},{"width",window.width()},{"height",window.height()},
            {"controllerDataAvailable",window.controllerDataAvailable()},{"receiverActive",sourceStatus().receiverActive}});
        window.close(); app.exit(passed?0:1);
    });
    const int result=app.exec(); scriptStart.cancel();
#ifdef APOLLO_MANAGED_MODELS
    modelLoaded.stop();models.cancel();cvWindow.aimControls().onGameChanged={};cvWindow.aimControls().onGamesRequested={};
#endif
    cvWindow.prepareVisionStart={}; cvWindow.authorizeVisionStart={}; cvWindow.selectVisionProduct={}; cvWindow.onCancelVisionStart={}; cvWindow.onBeginVisionStart={}; cvWindow.outputPreparation={};
    cvWindow.setPitchingControls(nullptr,{});pinpoint.leavePractice();pinpoint.cancelSetup={};pinpoint.prepareTitan={};pinpoint.returnOutput={};
    disconnect();
    roblox.onStopped = {};
    return result;
}
