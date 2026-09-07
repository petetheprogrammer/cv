#include "main_window.h"
#include "branding.h"
#include "plugins/catalog.h"
#include <QApplication>
#include <QCloseEvent>
#include <QDateTime>
#include <QDir>
#include <QDockWidget>
#include <QFormLayout>
#include <QHeaderView>
#include <QJsonDocument>
#include <QMenuBar>
#include <QPushButton>
#include <QScreen>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTimer>
#include <QToolBar>
#include <QVBoxLayout>

namespace apollo::app {
namespace {
QTableWidget* table(QStringList headers) {
    auto* t = new QTableWidget(0,headers.size());
    t->setHorizontalHeaderLabels(headers);
    t->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    t->horizontalHeader()->setStretchLastSection(true);
    t->verticalHeader()->hide();
    t->setEditTriggers(QAbstractItemView::NoEditTriggers);
    t->setSelectionBehavior(QAbstractItemView::SelectRows);
    t->setAlternatingRowColors(true);
    return t;
}
void row(QTableWidget* t, const QStringList& values) {
    auto r=t->rowCount(); t->insertRow(r);
    for(int c=0;c<values.size();++c) t->setItem(r,c,new QTableWidgetItem(values[c]));
}
}
MainWindow::MainWindow(QString directory) {
    setWindowTitle(QString("%1 | %2").arg(branding::name,branding::tagline));
    resize(1280,820);
    setDockOptions(AllowNestedDocks | AllowTabbedDocks | AnimatedDocks);
    if(directory.isEmpty()) directory=QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    QDir().mkpath(directory);
    settings_=std::make_unique<QSettings>(directory+"/"+branding::settingsFile,QSettings::IniFormat);
    logFile_.setFileName(directory+"/session.jsonl");
    if(logFile_.size()>1024*1024) { QFile::remove(directory+"/session.previous.jsonl"); logFile_.rename(directory+"/session.previous.jsonl"); logFile_.setFileName(directory+"/session.jsonl"); }
    const bool logAvailable=logFile_.open(QIODevice::WriteOnly|QIODevice::Append);
    auto* workspace=menuBar()->addMenu("Workspace");
    workspace->addAction("Save layout",this,[this]{saveLayout();});
    workspace->addAction("Restore saved layout",this,[this]{restoreLayout();});
    workspace->addSeparator();
    workspace->addAction("Exit",this,&QWidget::close);
    auto* view=menuBar()->addMenu("Panels"); view->setObjectName("panelsMenu");
    auto* toolbar=addToolBar("Session"); toolbar->setObjectName("sessionToolbar"); toolbar->setMovable(false);
    toolbar->addAction("Start simulation",this,[this]{startSimulation();});
    toolbar->addAction("Disconnect simulation",this,[this]{disconnectSimulation();});
    toolbar->addSeparator();
    auto* stop = new QPushButton("STOP ALL OUTPUT");
    stop->setObjectName("stopAllOutput"); stop->setStyleSheet("QPushButton { background:#a52d3c; color:white; font-weight:700; padding:9px 16px; border-radius:4px; }");
    connect(stop,&QPushButton::clicked,this,[this]{stopOutput();}); toolbar->addWidget(stop);
    auto* shortcut=new QAction(this); shortcut->setShortcut(QKeySequence("Ctrl+Shift+Space"));
    connect(shortcut,&QAction::triggered,this,[this]{stopOutput();}); addAction(shortcut);

    auto* center=new QWidget; auto* layout=new QVBoxLayout(center); layout->setContentsMargins(24,24,24,24); layout->setSpacing(18);
    auto* title=new QLabel("Controller workspace"); title->setStyleSheet("font-size:25px;font-weight:600;"); layout->addWidget(title);
    auto* subtitle=new QLabel("Inspect a simulated signal through the independent processing engine."); subtitle->setWordWrap(true); layout->addWidget(subtitle);
    activity_=new QLabel("Camera OFF   |   Audio OFF   |   Network OFF   |   Physical output UNAVAILABLE");
    activity_->setWordWrap(true); activity_->setStyleSheet("color:#73d7b2; background:#17382f; padding:10px; border-radius:4px;"); layout->addWidget(activity_);
    auto* path=new QLabel("SIMULATED INPUT    →    PASSTHROUGH    →    SIMULATED OUTPUT");
    path->setWordWrap(true); path->setStyleSheet("padding:18px; background:#243047; border:1px solid #3b4b66; border-radius:6px; font-weight:600;"); layout->addWidget(path);
    status_=new QLabel; status_->setWordWrap(true); layout->addWidget(status_);
    auto* form=new QFormLayout;
    const QStringList names={"Left stick X","Left stick Y","Right stick X","Right stick Y","Left trigger","Right trigger"};
    for(std::size_t i=0;i<axes_.size();++i) { axes_[i]=new QProgressBar; axes_[i]->setRange(i<4 ? -1000 : 0,1000); axes_[i]->setFormat("0.000"); form->addRow(names[i],axes_[i]); }
    layout->addLayout(form); buttons_=new QLabel; sequence_=new QLabel; layout->addWidget(buttons_); layout->addWidget(sequence_); layout->addStretch();
    auto* note=new QLabel("The Titan Two is listed for discovery only. Physical routing is not implemented in this build."); note->setWordWrap(true); note->setStyleSheet("color:#a8b5c8;"); layout->addWidget(note);
    setCentralWidget(center);
    pluginTable_=table({"Plugin","Category","State"});
    auto* pluginDock=dock("Plugin catalog","pluginCatalog",pluginTable_,Qt::LeftDockWidgetArea); pluginDock->setMinimumWidth(280);
    deviceTable_=table({"Device","VID:PID","Status"});
    deviceTable_->setMinimumHeight(130);
    auto* devicesWidget=new QWidget; auto* dv=new QVBoxLayout(devicesWidget);
    auto* refresh=new QPushButton("Refresh devices (read only)"); connect(refresh,&QPushButton::clicked,this,[this]{refreshDevices();}); dv->addWidget(refresh); dv->addWidget(deviceTable_);
    dock("Connected devices","connectedDevices",devicesWidget,Qt::BottomDockWidgetArea);
    logPanel_=new QPlainTextEdit; logPanel_->setReadOnly(true); logPanel_->setMaximumBlockCount(400);
    auto* logs=dock("Event log","eventLog",logPanel_,Qt::BottomDockWidgetArea);
    performance_=new QLabel; performance_->setAlignment(Qt::AlignTop|Qt::AlignLeft); performance_->setWordWrap(true); performance_->setMinimumWidth(220); performance_->setMargin(12);
    auto* perf=dock("Runtime performance","runtimePerformance",performance_,Qt::RightDockWidgetArea);
    resizeDocks({pluginDock,perf},{290,245},Qt::Horizontal); resizeDocks({logs},{175},Qt::Vertical);
    statusBar()->showMessage("Simulation only • Ctrl+Shift+Space stops output");
    discoverPlugins(); restoreLayout();
    elapsed_.start();
    auto* timer=new QTimer(this); timer->setInterval(33); connect(timer,&QTimer::timeout,this,[this]{refreshState();consumeDevices();}); timer->start();
    auto* monitor=new QTimer(this); monitor->setInterval(5000); connect(monitor,&QTimer::timeout,this,[this]{refreshDevices();}); monitor->start();
    refreshState(); refreshDevices(); log("application.started","Independent desktop shell ready; physical output unavailable.");
    if(!logAvailable) log("log.unavailable","Disk log unavailable; events remain visible in this panel.");
}
MainWindow::~MainWindow() { runtime_.disconnectSimulation(); }
QDockWidget* MainWindow::dock(const QString& title,const QString& id,QWidget* content,Qt::DockWidgetArea area) {
    auto* d=new QDockWidget(title,this); d->setObjectName(id); d->setWidget(content); addDockWidget(area,d);
    auto* menu=findChild<QMenu*>("panelsMenu"); menu->addAction(d->toggleViewAction()); return d;
}
void MainWindow::startSimulation() {
    discoverPlugins();
    if(acceptedPlugins_!=2) { log("simulation.rejected","Both built-in manifests must validate before simulation can start."); return; }
    runtime_.startSimulation(); log("simulation.started","Built-in input and output running; no hardware reports are sent.");
    discoverPlugins(); refreshState();
}
void MainWindow::stopOutput() { runtime_.stopAllOutput(); log("output.stop_requested","Simulated output will be neutral on the next engine tick."); discoverPlugins(); refreshState(); }
void MainWindow::disconnectSimulation() { runtime_.disconnectSimulation(); log("simulation.disconnected","Input disconnected; simulated output disabled."); discoverPlugins(); refreshState(); }
void MainWindow::discoverPlugins() {
    pluginTable_->setRowCount(0); acceptedPlugins_=0;
    for(const auto& entry:plugins::discover(QCoreApplication::applicationDirPath()+"/plugins")) {
        const bool builtin=entry.valid&&entry.manifest.runtime=="builtin";
        if(builtin) ++acceptedPlugins_;
        QString state=entry.valid ? "Accepted · stopped" : "Rejected";
        if(entry.valid&&!builtin) state="Accepted · execution unavailable";
        if(builtin&&entry.manifest.category=="input"&&runtime_.simulationConnected()) state="Running · simulated";
        if(builtin&&entry.manifest.category=="output"&&runtime_.outputEnabled()) state="Running · simulated";
        row(pluginTable_,{entry.manifest.displayName.isEmpty()?"Invalid manifest":entry.manifest.displayName,entry.manifest.category,state});
        for(int c=0;c<3;++c) pluginTable_->item(pluginTable_->rowCount()-1,c)->setToolTip(entry.valid?entry.manifest.id+"\nAPI "+entry.manifest.apiVersion:entry.error);
        if(!entry.valid) log("plugin.rejected",entry.error);
    }
}
void MainWindow::refreshDevices() {
    if(deviceFuture_.valid()) return;
    deviceFuture_=std::async(std::launch::async,[]{return devices::discoverDevices();});
}
void MainWindow::consumeDevices() {
    if(!deviceFuture_.valid()||deviceFuture_.wait_for(std::chrono::seconds(0))!=std::future_status::ready) return;
    try {
        auto devices=deviceFuture_.get(); deviceTable_->setRowCount(0);
        const auto priority=[](const devices::DeviceInfo& d) {
            if(d.vendorId==0x2508&&d.productId==0x0032) return 0;
            if(d.className=="Camera"||d.className=="MEDIA") return 1;
            return 2;
        };
        std::stable_sort(devices.begin(),devices.end(),[&](const auto& a,const auto& b){return priority(a)<priority(b);});
        for(const auto& d:devices) {
            QString id=d.vendorId?QString("%1:%2").arg(d.vendorId,4,16,QChar('0')).arg(d.productId,4,16,QChar('0')).toUpper():"—";
            row(deviceTable_,{QString::fromStdString(d.name),id,QString::fromStdString(d.status)});
            const auto tip=QString::fromStdString(d.manufacturer+"\n"+d.driver+"\n"+d.hardwareId);
            deviceTable_->item(deviceTable_->rowCount()-1,0)->setToolTip(tip);
        }
        if(!devicesReady_) log("devices.enumerated",QString("%1 device records; discovery only.").arg(devices.size()));
        devicesReady_=true;
    } catch(const std::exception&) { log("devices.failed","Device enumeration failed; use Refresh devices to retry."); }
}
void MainWindow::refreshState() {
    while(runtime_.poll(snapshot_)) {}
    const auto& state=snapshot_.input;
    status_->setText(runtime_.outputEnabled()?"SIMULATION RUNNING — output remains inside Apollo":
        snapshot_.outputEnabled?"STOP REQUESTED — waiting for the next engine tick":
        "OUTPUT STOPPED — simulated output neutral; input monitoring may continue");
    for(std::size_t i=0;i<axes_.size();++i) { auto value=i<4?state.sticks[i]:state.triggers[i-4]; axes_[i]->setValue(static_cast<int>(value*1000)); axes_[i]->setFormat(QString::number(value,'f',3)); }
    buttons_->setText(QString("South button: %1   •   Input: %2").arg(state.pressed(core::Button::South)?"pressed":"released",state.connected?"simulated controller":"disconnected"));
    sequence_->setText(QString("Frame %1   •   Monotonic timestamp %2 ms").arg(state.sequence).arg(state.timestampNs/1000000));
    const auto m=runtime_.metrics(); const auto ms=elapsed_.elapsed();
    if(ms-previousMs_>=500||previousMs_==0) {
        double hz=(m.frames-previousFrames_)*1000.0/std::max<qint64>(1,ms-previousMs_);
        performance_->setText(QString("%1 Hz measured\n1,000 Hz target\n\n%2 µs last processing\n%3 µs maximum processing\n\n%4 engine ticks\n%5 dropped UI snapshots\n%6 missed deadlines\n%7 processing faults\n\nUI refresh: ~30 Hz\nSnapshot capacity: 256\nOverflow: drop newest\n\nCapture: inactive").arg(hz,0,'f',1).arg(snapshot_.processingNs/1000.0,0,'f',2).arg(m.maxProcessingNs/1000.0,0,'f',2).arg(m.frames).arg(m.droppedSnapshots).arg(m.deadlineMisses).arg(m.faults));
        previousMs_=ms; previousFrames_=m.frames;
    }
}
void MainWindow::saveLayout() { settings_->setValue("schemaVersion",1); settings_->setValue("geometry",saveGeometry()); settings_->setValue("layout",saveState(1)); settings_->sync(); log("layout.saved",settings_->status()==QSettings::NoError?"Window and panel positions saved.":"Layout could not be saved."); }
void MainWindow::restoreLayout() {
    if(settings_->value("schemaVersion").toInt()!=1) return;
    restoreGeometry(settings_->value("geometry").toByteArray());
    layoutRestored_=restoreState(settings_->value("layout").toByteArray(),1);
    bool visible=false; for(auto* screen:QGuiApplication::screens()) if(screen->availableGeometry().intersects(frameGeometry())) visible=true;
    if(!visible) move(QGuiApplication::primaryScreen()->availableGeometry().topLeft()+QPoint(40,40));
    for(auto* panel:findChildren<QDockWidget*>()) {
        if(!panel->isFloating()) continue;
        bool reachable=false;
        const QRect titleArea(panel->frameGeometry().topLeft(),QSize(panel->frameGeometry().width(),32));
        for(auto* screen:QGuiApplication::screens()) {
            const auto overlap=screen->availableGeometry().intersected(titleArea);
            if(overlap.width()>=80&&overlap.height()>=16) reachable=true;
        }
        if(!reachable) panel->move(QGuiApplication::primaryScreen()->availableGeometry().topLeft()+QPoint(60,60));
    }
}
void MainWindow::log(const QString& event,const QString& message) {
    const auto time=QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    if(logPanel_) logPanel_->appendPlainText(time.mid(11,12)+"  "+message);
    if(logFile_.isOpen()) { logFile_.write(QJsonDocument(QJsonObject{{"time",time},{"event",event},{"message",message}}).toJson(QJsonDocument::Compact)+"\n"); logFile_.flush(); }
}
void MainWindow::closeEvent(QCloseEvent* event) { runtime_.disconnectSimulation(); saveLayout(); QMainWindow::closeEvent(event); }
}
