#include "app/main_window.h"
#include "app/workspace_dock.h"
#include <QAction>
#include <QApplication>
#include <QCoreApplication>
#include <QEventLoop>
#include <QFile>
#include <QMenu>
#include <QPlainTextEdit>
#include <QTabWidget>
#include <QLabel>
#include <QPushButton>
#include <QSettings>
#include <QScrollArea>
#include <QScrollBar>
#include <QTemporaryDir>
#include <QTimer>
#include <QWidget>
#include <array>
#include <cstdlib>
#include <iostream>

using apollo::app::MainWindow;
using apollo::app::WorkspaceDock;

namespace {
int checks{};
void check(bool condition, const char* message) {
    ++checks;
    if (!condition) { std::cerr << "FAIL: " << message << '\n'; std::exit(1); }
}
void events() {
    for (int pass = 0; pass != 3; ++pass)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
}
constexpr std::array<const char*, 8> ids{
    "titanMonitorDock", "computerVisionDock", "titanSlotsDock", "detailsDock",
    "filesDock", "titanBridgeDock", "videoDisplayDock", "captureDock"};

void install(MainWindow& window) {
    auto* cv = new QWidget;
    cv->setObjectName("TestComputerVisionContent");
    auto* slotsPanel = new QWidget;
    slotsPanel->setObjectName("TestTitanSlotsContent");
    window.installPanels(cv, slotsPanel);
    window.show();
    events();
}

void controllerRefresh(const QString& directory) {
    MainWindow window(directory);
    install(window);
    auto* preview = window.findChild<QWidget*>("controllerPreview");
    auto* buttons = window.findChild<QLabel*>("controllerButtons");
    auto* output = window.findChild<QLabel*>("controllerOutputButtons");
    auto* axis = window.findChild<QLabel*>("axis0");
    auto* footer = window.findChild<QLabel*>("workspaceFooter");
    auto* diagnostics = window.findChild<QPlainTextEdit*>("bridgeDiagnostics");
    check(preview && buttons && output && axis && footer && diagnostics, "Monitor readouts are present");
    check(!window.diagnosticsVisible(), "Connection report starts hidden behind the event log");
    window.panel("detailsDock")->findChild<QTabWidget*>()->setCurrentWidget(diagnostics);
    events();
    check(window.diagnosticsVisible(), "Selecting Connection requests diagnostics");
    window.setDiagnostics("Current connection");
    const auto revision = diagnostics->document()->revision();
    window.setDiagnostics("Current connection");
    check(diagnostics->document()->revision() == revision, "Unchanged diagnostics keep the same document");
    window.panel("detailsDock")->hide();
    check(!window.diagnosticsVisible(), "Hiding Output suspends the report");
    window.setBridgeStatus("Connected", {}, true, true);
    window.setBridgeStatus("Disconnected", {}, false, true);
    check(!footer->text().contains("Titan connected"), "Disconnect clears waiting-for-input status");
    window.setBridgeStatus("Connected", {}, true, true);
    apollo::core::ControllerState state{};
    state.connected = true;
    window.setControllerState(state, "Device");
    window.setControllerOutput(state, "Output A");
    events();
    struct PaintCounter final : QObject {
        int paints{};
        bool eventFilter(QObject*, QEvent* event) override {
            if (event->type() == QEvent::Paint) ++paints;
            return false;
        }
    } counter;
    preview->installEventFilter(&counter);
    for (int i=1; i<=10; ++i) {
        state.sequence=i;
        state.timestampNs=i*100;
        window.setControllerState(state, "Device");
        window.setControllerOutput(state, "Output A");
        events();
    }
    check(counter.paints==0 && window.displayedControllerState().sequence==10 &&
          window.displayedControllerState().timestampNs==1000,
          "Identical reports advance timestamps without repainting the analog monitor");
    state.sticks[0]=0.5f;
    window.setControllerState(state, "Device");
    events();
    check(counter.paints>0 && axis->text()=="0.50" && axis->accessibleName().contains("0.50"),
          "An analog change repaints the preview and updates the accessible readout");
    state.buttons=1;
    window.setControllerState(state, "New source");
    window.setControllerOutput(state, "Output B");
    check(buttons->text().contains("Cross / A") && output->text().contains("Cross / A") &&
          output->accessibleName()==output->text() && footer->text()=="New source",
          "Button and source changes reach both monitor readouts");
    window.setControllerOutput(state, "Output C");
    check(output->text().contains("Output C"), "Output source changes even when buttons are unchanged");
    state.triggers[0]=2;
    window.setControllerState(state);
    check(!window.controllerDataAvailable() && !output->text().contains("Cross / A") &&
          !buttons->text().contains("Cross / A") && !axis->text().contains("0.50"),
          "An invalid input immediately clears both displays");
    window.setBridgeStatus("Disconnected", {}, false, true);
    window.clearControllerState("Waiting for input");
    window.setBridgeStatus("Disconnected", {}, false, true);
    check(footer->text()=="Waiting for input", "Repeated disconnects preserve the waiting reason");
}

void defaultsAndMovement(const QString& directory) {
    MainWindow window(directory);
    install(window);
    for (const auto* id : ids) {
        const auto* dock = window.panel(QString::fromLatin1(id));
        check(dock != nullptr, "Every built-in panel has a stable dock ID");
        check(dock->window() == &window && dock->widget()->window() == &window,
              "Panels and their content share Apollo's only top-level window");
        check(dock->allowedAreas() == Qt::AllDockWidgetAreas,
              "Panels can be placed on any edge of the workspace");
        check(dock->features().testFlag(QDockWidget::DockWidgetMovable) &&
              dock->features().testFlag(QDockWidget::DockWidgetClosable) &&
              !dock->features().testFlag(QDockWidget::DockWidgetFloatable),
              "Panels are movable and closable without detachable windows");
    }
    check(window.panel("missingPanel") == nullptr, "Unknown panel IDs do not resolve to unrelated widgets");
    for (const auto* id : {"filesDock", "titanMonitorDock", "detailsDock"})
        check(!window.panel(id)->isHidden() && window.panel(id)->panelAction()->isChecked(),
              "Files, output and controller are visible by default");
    const auto files = window.panel("filesDock")->geometry();
    const auto scripts = window.panel("computerVisionDock")->geometry();
    const auto video = window.panel("videoDisplayDock")->geometry();
    const auto titan = window.panel("titanBridgeDock")->geometry();
    const auto output = window.panel("detailsDock")->geometry();
    const auto controller = window.panel("titanMonitorDock")->geometry();
    check(files.right() < scripts.left() && scripts.right() < video.left() && video.right() < titan.left(),
          "The default columns are Files, Scripts/Capture, video and Titan in that order");
    check(output.left() == scripts.left() && output.right() == titan.right() && output.top() > video.bottom() && controller.bottom() == output.bottom(),
          "Shallow output spans the working columns beside the bottom-left controller");
    check(controller.left() == files.left() && controller.right() == files.right() && controller.top() > files.bottom() &&
          !window.panel("titanMonitorDock")->visibleRegion().isEmpty(),
          "Controller is visible below Files in the bottom-left corner");
    check(output.height() < window.height()/4 && !window.tabifiedDockWidgets(window.panel("videoDisplayDock")).contains(window.panel("titanMonitorDock")),
          "The log stays shallow and controller monitoring does not replace live video");
    check(window.panel("videoDisplayDock")->width() > window.panel("computerVisionDock")->width() &&
          window.panel("videoDisplayDock")->width() > window.panel("titanBridgeDock")->width(),
          "Video has more horizontal space than either control column");
    check(window.panel("computerVisionDock")->width() < window.width()/3 &&
          window.panel("titanBridgeDock")->width() < window.width()/3,
          "Script and Titan controls occupy compact side columns");
    auto* cvScroll=window.findChild<QScrollArea*>("cvPanelScroll");
    check(cvScroll && cvScroll->widgetResizable(),"Python panel provides a scrollable viewport for tall controls");
    cvScroll->widget()->setMinimumHeight(1100); events();
    check(cvScroll->verticalScrollBar()->maximum()>0,"Tall Python content scrolls instead of being clipped by the dock");
    cvScroll->widget()->setMinimumHeight(0); events();
    for (const auto* id : {"computerVisionDock", "captureDock", "videoDisplayDock", "titanBridgeDock", "titanSlotsDock"})
        check(!window.panel(id)->isHidden() && window.panel(id)->panelAction()->isChecked(),
              "The default workspace exposes script, capture, video and Titan controls");

    auto* cv = window.panel("computerVisionDock");
    cv->close(); cv->panelAction()->trigger();
    events();
    check(!cv->isHidden() && cv->panelAction()->isChecked(), "The panel action opens its embedded content");
    for (const auto area : {Qt::LeftDockWidgetArea, Qt::RightDockWidgetArea,
                            Qt::BottomDockWidgetArea, Qt::TopDockWidgetArea}) {
        window.addDockWidget(area, cv);
        events();
        check(window.dockWidgetArea(cv) == area && !cv->isFloating() && cv->window() == &window,
              "Moving a panel to another edge keeps it inside Apollo");
    }
}

void guardedCloseAndTabs(const QString& directory) {
    MainWindow window(directory);
    install(window);
    auto* cv = window.panel("computerVisionDock");
    auto* slotsPanel = window.panel("titanSlotsDock");
    int closed{};
    cv->onClosed = [&] { ++closed; };
    cv->show();
    slotsPanel->show();
    window.tabifyDockWidget(cv, slotsPanel);
    cv->raise();
    events();
    slotsPanel->raise();
    events();
    check(window.tabifiedDockWidgets(cv).contains(slotsPanel), "Two plugin panels can share a tabbed area");
    check(closed == 0 && !cv->isHidden() && cv->panelAction()->isChecked(),
          "Selecting another tab keeps the CV panel open without running its close callback");
    window.hide();
    events();
    window.show();
    events();
    check(closed == 0, "Temporarily hiding the workspace never stops a panel through its close callback");

    cv->raise();
    cv->canClose = [] { return false; };
    cv->panelAction()->trigger();
    events();
    check(!cv->isHidden() && cv->panelAction()->isChecked() && closed == 0,
          "A rejected menu close preserves panel visibility and its checked action");
    check(!cv->close(), "The title-bar close path honors the same busy guard");
    events();
    check(!cv->isHidden() && cv->panelAction()->isChecked() && closed == 0,
          "A rejected direct close preserves the open state without cleanup");

    cv->canClose = [] { return true; };
    cv->panelAction()->trigger();
    events();
    check(cv->isHidden() && !cv->panelAction()->isChecked() && closed == 1,
          "An accepted menu close hides the panel and runs cleanup exactly once");
    cv->close();
    events();
    check(closed == 1, "Closing an already closed panel does not repeat cleanup");
    cv->panelAction()->trigger();
    events();
    check(!cv->isHidden() && cv->panelAction()->isChecked() && closed == 1,
          "A closed panel can reopen without triggering cleanup");
}

void guardedReset(const QString& directory) {
    MainWindow window(directory);
    install(window);
    auto* cv = window.panel("computerVisionDock");
    auto* slotsPanel = window.panel("titanSlotsDock");
    int cvClosed{}, slotsClosed{};
    cv->onClosed = [&] { ++cvClosed; };
    slotsPanel->onClosed = [&] { ++slotsClosed; };
    cv->show();
    slotsPanel->show();
    window.addDockWidget(Qt::BottomDockWidgetArea, cv);
    window.addDockWidget(Qt::LeftDockWidgetArea, slotsPanel);
    events();
    auto* reset = window.findChild<QAction*>("resetWorkspaceLayout");
    check(reset != nullptr, "Reset workspace has a discoverable action");
    slotsPanel->canClose = [] { return false; };
    reset->trigger();
    events();
    check(!cv->isHidden() && !slotsPanel->isHidden() && cvClosed == 0 && slotsClosed == 0,
          "A busy slot panel blocks reset before any other plugin closes");
    check(window.dockWidgetArea(cv) == Qt::BottomDockWidgetArea &&
          window.dockWidgetArea(slotsPanel) == Qt::LeftDockWidgetArea,
          "A rejected reset preserves the existing workspace arrangement");
    slotsPanel->canClose = [] { return true; };
    reset->trigger();
    events();
    check(!cv->isHidden() && !slotsPanel->isHidden() && cvClosed == 1 && slotsClosed == 1,
          "An accepted reset stops active work once and restores the visible workspace");
    for (const auto* id : {"filesDock", "titanMonitorDock", "detailsDock"})
        check(!window.panel(id)->isHidden(), "Reset restores the visible files, output and controller");
    const auto controller = window.panel("titanMonitorDock")->geometry();
    const auto files = window.panel("filesDock")->geometry();
    check(controller.left() == files.left() && controller.right() == files.right() && controller.top() > files.bottom(),
          "Reset restores the controller below Files");
    check(cv->panelAction()->isChecked() && slotsPanel->panelAction()->isChecked(),
          "Reset updates the Panels menu to match the restored visible tools");
}

void persistence(const QString& directory) {
    QByteArray savedGeometry;
    {
        MainWindow window(directory);
        install(window);
        auto* monitor = window.panel("titanMonitorDock");
        auto* cv = window.panel("computerVisionDock");
        auto* slotsPanel = window.panel("titanSlotsDock");
        auto* details = window.panel("detailsDock");
        for (auto* dock : {monitor, cv, slotsPanel, details}) dock->show();
        window.addDockWidget(Qt::BottomDockWidgetArea, monitor);
        window.splitDockWidget(monitor, cv, Qt::Horizontal);
        window.tabifyDockWidget(cv, slotsPanel);
        window.addDockWidget(Qt::LeftDockWidgetArea, details);
        details->close();
        slotsPanel->raise();
        window.resize(1120, 760);
        window.move(25, 30);
        events();
        check(window.dockWidgetArea(cv) == Qt::BottomDockWidgetArea &&
              window.tabifiedDockWidgets(cv).contains(slotsPanel),
              "A split-and-tabbed plugin arrangement is established before saving");
        savedGeometry = window.saveGeometry();
        window.saveLayout();
        QSettings stored(directory + "/workspace.ini", QSettings::IniFormat);
        check(stored.value("schemaVersion").toInt() == 6 &&
              stored.value("geometry").toByteArray() == savedGeometry,
              "The workspace saves its schema and actual window geometry");
        check(!stored.value("layout").toByteArray().isEmpty(), "Dock placement is saved along with geometry");
    }
    MainWindow restored(directory);
    install(restored);
    auto* monitor = restored.panel("titanMonitorDock");
    auto* cv = restored.panel("computerVisionDock");
    auto* slotsPanel = restored.panel("titanSlotsDock");
    auto* details = restored.panel("detailsDock");
    check(restored.layoutRestored(), "A fresh application instance accepts the saved workspace");
    check(restored.dockWidgetArea(monitor) == Qt::BottomDockWidgetArea &&
          restored.dockWidgetArea(cv) == Qt::BottomDockWidgetArea &&
          restored.dockWidgetArea(slotsPanel) == Qt::BottomDockWidgetArea &&
          restored.dockWidgetArea(details) == Qt::LeftDockWidgetArea,
          "A fresh application instance restores panel edge placement");
    check(restored.tabifiedDockWidgets(cv).contains(slotsPanel) &&
          !restored.tabifiedDockWidgets(monitor).contains(cv),
          "Restoration preserves both a separate split pane and the plugin tab group");
    check(!monitor->isHidden() && !cv->isHidden() && !slotsPanel->isHidden() && details->isHidden(),
          "Restoration preserves explicit open and closed panel states");
    check(cv->panelAction()->isChecked() && slotsPanel->panelAction()->isChecked() &&
          !details->panelAction()->isChecked(),
          "The Panels menu reflects the restored layout, including inactive tabs");
    for (const auto* id : ids)
        check(restored.panel(QString::fromLatin1(id))->window() == &restored,
              "Restored panels remain inside the same top-level window");
}

void legacyAndFloatingState(const QString& directory) {
    QByteArray geometry;
    QByteArray floatingLayout;
    QByteArray legacyLayout;
    {
        MainWindow source(directory + "/source");
        install(source);
        geometry = source.saveGeometry();
        auto* cv = source.panel("computerVisionDock");
        cv->show();
        // Application code can request floating even when the drag feature is
        // disabled. Exercise restoration of an older or externally saved state.
        cv->setFloating(true);
        events();
        check(cv->isFloating(), "The migration fixture contains a genuinely floating panel");
        floatingLayout = source.saveState(6);
        legacyLayout = source.saveState(4);
    }
    for (const int schema : {2, 3, 4, 5}) {
        const auto legacyDirectory = directory + QString("/legacy-%1").arg(schema);
        QSettings legacy(legacyDirectory + "/workspace.ini", QSettings::IniFormat);
        legacy.setValue("schemaVersion", schema);
        legacy.setValue("geometry", geometry);
        legacy.setValue("layout", legacyLayout);
        legacy.sync();
        MainWindow migrated(legacyDirectory);
        install(migrated);
        check(migrated.layoutRestored(), "An older workspace still restores its window geometry");
        for (const auto* id : {"computerVisionDock", "captureDock", "videoDisplayDock", "titanBridgeDock", "titanSlotsDock"})
            check(!migrated.panel(id)->isHidden(), "Legacy migration exposes the new primary workspace panels");
        for (const auto* id : {"filesDock", "titanMonitorDock", "detailsDock"})
            check(!migrated.panel(id)->isHidden(), "Legacy migration uses the new files, output and bottom-left controller layout");
        check(!migrated.panel("computerVisionDock")->isFloating(),
              "Legacy migration ignores obsolete floating dock state");
        migrated.saveLayout();
        QSettings stored(legacyDirectory + "/workspace.ini", QSettings::IniFormat);
        check(stored.value("schemaVersion").toInt() == 6 &&
              stored.value("schemaBeforeRefresh").toInt() == schema &&
              stored.value("layoutBeforeRefresh").toByteArray() == legacyLayout &&
              stored.value("geometryBeforeRefresh").toByteArray() == geometry,
              "Migration preserves the previous layout and geometry while saving the new schema");
    }
    {
        QSettings settings(directory + "/floating/workspace.ini", QSettings::IniFormat);
        settings.setValue("schemaVersion", 6);
        settings.setValue("geometry", geometry);
        settings.setValue("layout", floatingLayout);
        settings.sync();
        MainWindow normalized(directory + "/floating");
        install(normalized);
        auto* cv = normalized.panel("computerVisionDock");
        check(!cv->isFloating() && cv->window() == &normalized &&
              normalized.dockWidgetArea(cv) != Qt::NoDockWidgetArea,
              "Restoring floating state reattaches the plugin to the single workspace");
        check(!cv->isHidden(), "Normalizing a formerly floating panel preserves its open state");
    }
}

void datasetPanel(const QString& directory) {
    MainWindow window(directory);
    window.installPanels(new QWidget,new QWidget,new QWidget,new QWidget,new QWidget,new QWidget);
    window.show();events();
    auto* dock=window.panel("datasetStudioDock");
    auto* network=window.panel("networkTimingDock");
    check(network && network->isHidden(),"NetX is available without changing the default visible panels");
    window.findChild<QAction*>("openNetworkTiming")->trigger();events();
    check(!network->isHidden()&&!network->isFloating(),"Tools opens NetX inside the existing window");
    window.addDockWidget(Qt::LeftDockWidgetArea,network);events();
    check(dock && dock->isHidden(),"Dataset Studio is available without cluttering the default layout");
    dock->panelAction()->trigger();events();
    check(!dock->isHidden() && dock->window()==&window && !dock->isFloating(),"Dataset Studio opens in Apollo's existing window");
    window.addDockWidget(Qt::LeftDockWidgetArea,dock);events();window.saveLayout();
    window.close();
    MainWindow restored(directory);
    restored.installPanels(new QWidget,new QWidget,new QWidget,new QWidget,new QWidget,new QWidget);
    restored.show();events();
    check(restored.dockWidgetArea(restored.panel("datasetStudioDock"))==Qt::LeftDockWidgetArea && !restored.panel("datasetStudioDock")->isHidden(),"Dataset Studio placement and visibility survive restart");
    check(restored.dockWidgetArea(restored.panel("networkTimingDock"))==Qt::LeftDockWidgetArea && !restored.panel("networkTimingDock")->isHidden(),"NetX placement and visibility survive restart");
}

void withheldPanels(const QString& directory) {
    // A genuine old layout with both tools visible, not an invented layout blob.
    datasetPanel(directory);
    class CustomerWindow : public MainWindow {
    public:
        using MainWindow::MainWindow;
        using MainWindow::createPopupMenu;
    };
    for(int restart=0;restart<2;++restart) {
        CustomerWindow window(directory);
        window.installPanels(new QWidget,new QWidget,new QWidget,new QWidget,nullptr,nullptr,new QWidget);
        window.show();events();
        check(window.layoutRestored(),"Customer workspace still restores normal geometry from an internal-tools layout");
        const auto absent=[&] {
            for(const auto* id:{"datasetStudioDock","networkTimingDock"})
                check(!window.panel(id)&&!window.findChild<QDockWidget*>(id),"Old visible dock entries cannot create withheld tools");
            for(const auto* id:{"openDatasetStudio","openNetworkTiming"})
                check(!window.findChild<QAction*>(id),"No menu/navigation launch action for a withheld tool");
            auto* popup=window.createPopupMenu();
            for(const auto* action:popup->actions())
                check(!action->text().contains("Dataset Studio")&&!action->text().contains("NetX"),"Context menu cannot reopen withheld tools");
            delete popup;
            for(const auto* action:window.findChildren<QAction*>())
                check(!action->text().contains("Dataset Studio")&&!action->text().contains("NetX"),"No hidden menu or toolbar entry for withheld tools");
        };
        absent();
        window.findChild<QAction*>("resetWorkspaceLayout")->trigger();events();absent();
        for(const auto* id:{"computerVisionDock","captureDock","videoDisplayDock","titanSlotsDock"})
            check(window.panel(id)&&!window.panel(id)->isHidden(),"Normal capture, script and controller panels remain available");
        window.close();
    }
}

void resourcePanel(const QString& directory) {
    MainWindow window(directory);
    window.installPanels(new QWidget, new QWidget, new QWidget, new QWidget,
                         new QWidget, new QWidget, new QWidget);
    window.show(); events();
    auto* resources = window.panel("resourceLibraryDock");
    auto* video = window.panel("videoDisplayDock");
    auto* cv = window.panel("computerVisionDock");
    auto* capture = window.panel("captureDock");
    auto* openResources = window.findChild<QAction*>("openResourceLibrary");
    auto* openLive = window.findChild<QAction*>("openLiveWorkspace");
    check(resources && !resources->isHidden() && window.panel("videoDisplayDock")->visibleRegion().isEmpty() == false,
          "Resources are available as a tab without covering the initial live workspace");
    check(openResources && openLive, "Resources and Live have discoverable navigation actions");
    int closed{};
    cv->onClosed = [&] { ++closed; };
    capture->onClosed = [&] { ++closed; };
    openResources->trigger(); events();
    check(window.tabifiedDockWidgets(video).contains(resources), "Open Resources share the center workspace with live video");
    check(!resources->isHidden() && resources->window() == &window && !resources->isFloating(),
          "Resources navigation opens the library inside the existing window");
    openLive->trigger(); events();
    check(!video->isHidden() && !cv->isHidden() && !capture->isHidden() && closed == 0,
          "Live navigation returns to video without closing running script or capture panels");
    openResources->trigger(); events();
    window.addDockWidget(Qt::LeftDockWidgetArea, resources); events();
    window.saveLayout(); window.close();

    MainWindow restored(directory);
    restored.installPanels(new QWidget, new QWidget, new QWidget, new QWidget,
                           new QWidget, new QWidget, new QWidget);
    restored.show(); events();
    auto* restoredResources = restored.panel("resourceLibraryDock");
    check(restoredResources && !restoredResources->isHidden() &&
          restored.dockWidgetArea(restoredResources) == Qt::LeftDockWidgetArea &&
          restoredResources->window() == &restored && !restoredResources->isFloating(),
          "Resource library placement and visibility survive restart in one window");
}

void maximizedRestore(const QString& directory, const QString& fixturePath) {
    // Captured from Apollo after resizing the complete workspace on Windows.
    // Registering only some docks before restoring this split tree previously
    // left stale Qt placeholders and crashed in installPanels.
    QSettings fixture(fixturePath, QSettings::IniFormat);
    check(QFile::exists(fixturePath) && fixture.contains("layout"), "The maximized workspace fixture is available");
    QSettings settings(directory + "/workspace.ini", QSettings::IniFormat);
    for (const auto* key : {"schemaVersion", "geometry", "layout"}) settings.setValue(key, fixture.value(key));
    settings.sync();
    MainWindow window(directory);
    install(window);
    // The offscreen test display can reject geometry captured on a larger
    // physical monitor. The split tree must still restore without stale docks.
    check(window.restoreState(fixture.value("layout").toByteArray(), 4),
          "The captured maximized split tree is valid after all docks exist");
    events();
    for (const auto* id : ids)
        check(window.panel(id)->window() == &window && !window.panel(id)->isHidden(),
              "Restored maximized panels stay open in one window");
    window.showMaximized(); events();
    const auto size = window.size();
    window.findChild<QAction*>("resetWorkspaceLayout")->trigger();
    events();
    check(window.isMaximized() && window.size() == size, "Reset preserves maximized window geometry");
}

void maximizedMigrationProportions(const QString& directory, const QString& fixturePath) {
    QSettings fixture(fixturePath, QSettings::IniFormat);
    QSettings settings(directory + "/workspace.ini", QSettings::IniFormat);
    for (const auto* key : {"schemaVersion", "geometry", "layout"}) settings.setValue(key, fixture.value(key));
    settings.sync();
    MainWindow window(directory);
    window.installPanels(new QWidget, new QWidget, new QWidget, new QWidget,
                         new QWidget, new QWidget, new QWidget);
    window.show();
    // Windows delivers native maximize/resize messages after the first Qt layout.
    // Exercise the actual event loop instead of testing only the initial geometry.
    const auto settle = [] {
        QEventLoop settling;
        QTimer::singleShot(300, &settling, &QEventLoop::quit);
        settling.exec();
    };
    settle();
    auto* scripts = window.panel("computerVisionDock");
    auto* video = window.panel("videoDisplayDock");
    auto* bridge = window.panel("titanBridgeDock");
    std::cout << "Maximized migration: window=" << window.width()
              << " scripts=" << scripts->width() << " video=" << video->width()
              << " titan=" << bridge->width() << '\n';
    check(window.isMaximized(), "The native schema-4 migration preserves maximized geometry");
    check(scripts->width() < window.width()/3 && bridge->width() < window.width()/3 &&
          video->width() > scripts->width() && video->width() > bridge->width(),
          "A maximized schema-4 migration keeps side controls compact and video largest");
    window.resizeDocks({window.panel("filesDock"), scripts, video, bridge}, {200, 430, window.width()-963, 318}, Qt::Horizontal);
    settle();
    check(scripts->width() >= 400, "The native workspace permits a wider custom script column");
    window.findChild<QAction*>("resetWorkspaceLayout")->trigger();
    settle();
    check(window.isMaximized() && scripts->width() < 320 && bridge->width() < 320 &&
          video->width() > window.width()/2,
          "Reset reapplies compact defaults after native maximization has settled");
    window.resizeDocks({window.panel("filesDock"), scripts, video, bridge}, {200, 430, window.width()-963, 318}, Qt::Horizontal);
    settle();
    const int savedScriptsWidth = scripts->width();
    const int savedTitanWidth = bridge->width();
    window.close();

    MainWindow restored(directory);
    restored.installPanels(new QWidget, new QWidget, new QWidget, new QWidget,
                           new QWidget, new QWidget, new QWidget);
    restored.show(); settle();
    check(restored.isMaximized() &&
          std::abs(restored.panel("computerVisionDock")->width()-savedScriptsWidth) <= 2 &&
          std::abs(restored.panel("titanBridgeDock")->width()-savedTitanWidth) <= 2,
          "A native schema-6 restart preserves customized column widths instead of applying defaults");
    restored.close();
}
}

int main(int argc, char** argv) {
    const bool nativeMigration = argc == 3 && QString::fromLocal8Bit(argv[2]) == "--native-migration";
    qputenv("QT_QPA_PLATFORM", nativeMigration ? "windows" : "offscreen");
    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    QTemporaryDir temporary;
    check(temporary.isValid(), "Workspace tests use an isolated temporary settings directory");
    if (nativeMigration) {
        maximizedMigrationProportions(temporary.path() + "/native-migration", QString::fromLocal8Bit(argv[1]));
        std::cout << "PASS: " << checks << " native Windows migration checks (no hardware or Python started)\n";
        return 0;
    }
    {
        MainWindow window(temporary.path()+"/transports");install(window);window.show();events();
        window.setRemotePlay(true);events();
        check(window.panel("titanSlotsDock")->isHidden()&&!window.findChild<QAction*>("openTitanSlots")->isVisible()&&
            !window.panel("titanSlotsDock")->panelAction()->isVisible(),"Remote Play hides memory slots and their actions");
        check(window.panel("titanBridgeDock")->windowTitle()=="Connection" &&
            window.findChild<QPushButton*>("connectionPs5")->isChecked() &&
            window.findChild<QPushButton*>("connectionRemote")->isChecked(),"Connection panel shows the selected console and method");
        window.findChild<QAction*>("resetWorkspaceLayout")->trigger();events();
        check(window.panel("titanSlotsDock")->isHidden(),"Reset layout cannot expose Titan slots in Remote Play");
        window.saveLayout();window.restoreLayout();window.setRemotePlay(true);events();
        check(window.panel("titanSlotsDock")->isHidden(),"Remote restart/restored layout keeps slots hidden");
        window.setRemotePlay(false);events();
        check(!window.panel("titanSlotsDock")->isHidden()&&window.findChild<QAction*>("openTitanSlots")->isVisible(),"Titan selection restores its slots");
        window.panel("titanSlotsDock")->hide();window.setRemotePlay(true);window.setRemotePlay(false);
        check(window.panel("titanSlotsDock")->isHidden(),"Switching preserves deliberately hidden Titan slots");window.close();
    }
    controllerRefresh(temporary.path() + "/controller");
    defaultsAndMovement(temporary.path() + "/defaults");
    datasetPanel(temporary.path()+"/dataset-panel");
    withheldPanels(temporary.path()+"/withheld-panels");
    resourcePanel(temporary.path()+"/resource-panel");
    guardedCloseAndTabs(temporary.path() + "/close");
    guardedReset(temporary.path() + "/reset");
    persistence(temporary.path() + "/persistence");
    legacyAndFloatingState(temporary.path() + "/migration");
    check(argc == 2, "A saved desktop layout is supplied for restart regression coverage");
    maximizedRestore(temporary.path() + "/maximized", QString::fromLocal8Bit(argv[1]));
    std::cout << "PASS: " << checks << " workspace layout checks (no hardware or Python started)\n";
}
