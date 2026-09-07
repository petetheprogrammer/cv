#include "main_window.h"
#include "branding.h"
#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QDockWidget>
#include <QJsonDocument>
#include <QJsonObject>
#include <QScreen>
#include <QThread>
#include <QTimer>

int main(int argc,char** argv) {
    QApplication app(argc,argv);
    app.setApplicationName(apollo::branding::name); app.setOrganizationName(apollo::branding::organization); app.setApplicationVersion(APOLLO_VERSION);
    app.setStyle("Fusion");
    app.setStyleSheet("QMainWindow,QWidget { background:#172031; color:#e5eaf2; } QMenuBar,QToolBar { background:#1e293d; spacing:8px; padding:4px; } QMenu::item:selected { background:#385278; } QDockWidget::title { background:#293750; padding:8px; font-weight:600; } QTableWidget,QPlainTextEdit { background:#141d2b; alternate-background-color:#1c293d; gridline-color:#2e3d54; border:1px solid #35435a; } QHeaderView::section { background:#263650; color:#c7d4e8; padding:7px; border:0; } QPushButton { background:#304764; padding:7px; border:1px solid #4b6383; border-radius:3px; } QPushButton:hover { background:#405d7f; } QProgressBar { border:1px solid #3e526e; border-radius:3px; text-align:center; background:#101a29; min-height:20px; } QProgressBar::chunk { background:#387eaa; } QStatusBar { background:#1e293d; }");
    QCommandLineParser parser; parser.addHelpOption(); parser.addVersionOption();
    parser.addOption({"smoke-test","Run desktop integration checks, save evidence, then exit.","directory"});
    parser.addOption({"verify-layout","Verify layout persistence in a fresh process.","directory"});
    parser.addOption({"settings-dir","Use a separate directory for layout and logs.","directory"}); parser.process(app);
    const auto smoke=parser.value("smoke-test");
    const auto verify=parser.value("verify-layout");
    apollo::app::MainWindow window(!verify.isEmpty()?verify+"/settings":smoke.isEmpty()?parser.value("settings-dir"):smoke+"/settings"); window.show();
    if(!verify.isEmpty()) {
        QTimer::singleShot(200,&window,[&]{
            const bool passed=window.layoutRestored()&&!window.findChild<QDockWidget*>("pluginCatalog")->isVisible()&&!window.lastSnapshot().outputEnabled;
            QFile file(verify+"/restart-results.json");
            bool written=file.open(QIODevice::WriteOnly)&&file.write(QJsonDocument(QJsonObject{{"layoutPersistedAcrossProcesses",passed},{"outputStoppedOnStartup",!window.lastSnapshot().outputEnabled}}).toJson())>0;
            window.close(); app.exit(passed&&written?0:1);
        });
    }
    if(!smoke.isEmpty()) {
        QDir().mkpath(smoke); window.findChild<QDockWidget*>("pluginCatalog")->show(); window.startSimulation();
        QTimer::singleShot(1600,&window,[&]{
            const auto before=window.metrics();
            QThread::msleep(350); // Deliberately block UI only: engine must keep ticking.
            const auto after=window.metrics(); window.refreshState();
            const auto live=window.lastSnapshot();
            const bool imageSaved=window.grab().save(smoke+"/apollo.png");
            auto* panel=window.findChild<QDockWidget*>("pluginCatalog");
            panel->setFloating(true); panel->move(-30000,-30000); window.saveLayout(); window.restoreLayout();
            const bool floatingRecovered=QGuiApplication::primaryScreen()->availableGeometry().intersects(panel->frameGeometry());
            panel->setFloating(false); panel->hide(); window.saveLayout(); panel->show(); window.restoreLayout();
            const bool restored=!panel->isVisible(); panel->show(); window.saveLayout();
            window.stopOutput();
            QTimer::singleShot(100,&window,[&,before,after,live,restored,imageSaved,floatingRecovered]{
                window.refreshState(); const auto stopped=window.lastSnapshot();
                QJsonObject result{{"version",APOLLO_VERSION},{"qt",qVersion()},{"acceptedBuiltins",window.acceptedPlugins()},
                    {"deviceRecords",window.deviceCount()},{"deviceEnumerationCompleted",window.devicesReady()},
                    {"framesDuring350msUiStall",static_cast<qint64>(after.frames-before.frames)},
                    {"droppedSnapshots",static_cast<qint64>(after.droppedSnapshots)},
                    {"liveInput",live.input.connected},{"liveSimulatedOutput",live.outputEnabled},
                    {"stopNeutral",stopped.output.neutral()&&!stopped.outputEnabled},{"layoutRoundTrip",restored},{"floatingPanelRecovered",floatingRecovered},{"screenshotSaved",imageSaved},
                    {"physicalOutputImplemented",false}};
                bool passed=window.acceptedPlugins()==2&&window.devicesReady()&&after.frames>before.frames+25&&after.droppedSnapshots>0&&live.input.connected&&live.outputEnabled&&stopped.output.neutral()&&!stopped.outputEnabled&&restored&&imageSaved&&floatingRecovered;
                result["passed"]=passed; QFile file(smoke+"/results.json");
                if(!file.open(QIODevice::WriteOnly)||file.write(QJsonDocument(result).toJson())<0) passed=false;
                window.findChild<QDockWidget*>("pluginCatalog")->hide(); window.close(); app.exit(passed?0:1);
            });
        });
    }
    return app.exec();
}
