#include "main_window.h"
#include "workspace_dock.h"
#include "branding.h"
#include "plugins/catalog.h"
#include <QApplication>
#include <QCloseEvent>
#include <QDateTime>
#include <QDockWidget>
#include <QDir>
#include <QFrame>
#include <QFileDialog>
#include <QFileSystemModel>
#include <QFileInfo>
#include <QLineEdit>
#include <QTreeView>
#include <QTimer>
#include <QGridLayout>
#include <QHeaderView>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QMenuBar>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QPolygonF>
#include <QPushButton>
#include <QResizeEvent>
#include <QScreen>
#include <QScrollArea>
#include <QStatusBar>
#include <QStandardPaths>
#include <QStyle>
#include <QTableWidget>
#include <QTabWidget>
#include <QToolBar>
#include <QToolButton>
#include <QVBoxLayout>

namespace apollo::app {
namespace {
constexpr int layoutSchema = 5;
constexpr auto unavailable = "\xE2\x80\x94";

QLabel* label(const QString& text, const char* role, QWidget* parent = nullptr) {
    auto* result = new QLabel(text, parent);
    result->setProperty("role", role);
    return result;
}

QFrame* card(const char* name) {
    auto* frame = new QFrame;
    frame->setObjectName(name);
    frame->setProperty("role", "card");
    return frame;
}

QTableWidget* table(const QStringList& headers) {
    auto* result = new QTableWidget(0, headers.size());
    result->setHorizontalHeaderLabels(headers);
    result->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    result->horizontalHeader()->setStretchLastSection(true);
    result->verticalHeader()->hide();
    result->setEditTriggers(QAbstractItemView::NoEditTriggers);
    result->setSelectionBehavior(QAbstractItemView::SelectRows);
    result->setShowGrid(false);
    return result;
}

const char* theme = R"(
    QMainWindow, QDialog { background: #161b24; color: #edf2fa; }
    QDockWidget { background: #161b24; color: #aabbd1; font-weight: 600; }
    QDockWidget::title { background: #1d2430; padding: 8px 12px; text-align: left; border-bottom: 1px solid #303b4b; }
    QMainWindow::separator { background: #161b24; width: 6px; height: 6px; }
    QMainWindow::separator:hover { background: #789cd0; }
    QStatusBar { background: #161b24; color: #92a3bb; padding: 3px 12px; }
    QStatusBar::item { border: none; }
    QWidget { color: #edf2fa; font-family: 'Segoe UI'; font-size: 12px; }
    QWidget#workspace, QWidget#scriptBrowser, QWidget#titanConnectionPanel,
    QWidget#connectionDetails, QWidget#cvWindow, QWidget#cvCapturePanel,
    QWidget#titanSlotsWindow, QWidget#resourceLibrary { background: #1d2430; }
    QScrollArea { background: #1d2430; border: none; }
    QTreeView { background: #1b222d; border: none; selection-background-color: #354c70; }
    QLineEdit, QComboBox, QSpinBox, QDoubleSpinBox { background: #161d28; border: 1px solid #364459; border-radius: 6px; padding: 6px; color: #edf2fa; selection-background-color: #3e6396; }
    QComboBox QAbstractItemView { background: #222c3b; color: #edf2fa; selection-background-color: #3e6396; }
    QCheckBox { spacing: 8px; padding: 3px 0; }
    QLabel { background: transparent; border: none; }
    QLabel[role='brand'] { color: #a9c7ff; font-size: 12px; font-weight: 700; letter-spacing: 3px; }
    QLabel[role='title'] { font-size: 28px; font-weight: 600; }
    QLabel[role='heading'] { font-size: 14px; font-weight: 600; }
    QLabel[role='section'] { font-size: 13px; font-weight: 600; }
    QLabel[role='muted'] { color: #a0a7b2; }
    QLabel[role='hint'] { color: #94a6be; font-size: 12px; }
    QLabel[role='caption'] { color: #a0a7b2; font-size: 12px; }
    QLabel[role='axisLabel'] { color: #a0a7b2; font-size: 12px; }
    QLabel[role='axisValue'] { font-family: 'Consolas'; font-size: 12px; color: #d9e5f7; }
    QLabel#connectionStatus { color: #becadd; background: #2b3443; border-radius: 12px; padding: 5px 11px; font-size: 12px; }
    QLabel#connectionStatus[connected='true'] { color: #a5e3c0; background: #213d34; }
    QFrame[role='card'], QFrame[role='resourceCard'] { background: #222c3a; border: 1px solid #364459; border-radius: 10px; }
    QFrame#inputDivider { background: #41444c; border: none; max-width: 1px; }
    QPushButton { background: #2a3648; color: #e0e9f6; padding: 7px 11px; border: 1px solid #3e4e65; border-radius: 7px; font-weight: 600; }
    QPushButton:hover { background: #33445d; border-color: #667e9e; }
    QPushButton:pressed { background: #1c2a3e; }
    QPushButton:focus { border: 1px solid #b4d0ff; }
    QPushButton:disabled { color: #7b899c; background: #232d3a; border-color: #303b4b; }
    QPushButton:checked, QPushButton[selected='true'] { background: #304c74; color: #d7e7ff; border-color: #83b1f5; }
    QPushButton[role='primary'] { background: #89b4ff; color: #111d30; border-color: #89b4ff; }
    QPushButton[role='primary']:hover { background: #b0ceff; }
    QPushButton#connectButton { background: #b1ccff; color: #172235; border: 1px solid #b1ccff; padding: 6px 10px; }
    QPushButton#connectButton:hover { background: #c9dcff; border-color: #c9dcff; }
    QPushButton#connectButton:pressed { background: #92b7f6; }
    QPushButton#connectButton:disabled { background: #29384d; color: #8d9fb8; border-color: #3a4c67; }
    QPushButton[role='quiet'] { color: #a9c7ff; background: transparent; border: none; padding: 7px 2px; font-size: 12px; }
    QPushButton[role='quiet']:hover { color: #d5e4ff; text-decoration: underline; }
    QMenuBar { background: #161b24; color: #a0a7b2; padding: 0px 8px; border: none; }
    QMenuBar::item { padding: 5px 9px; background: transparent; }
    QMenuBar::item:selected { background: #3a3d45; color: #edf2fa; border-radius: 4px; }
    QMenu { background: #303238; border: 1px solid #4b4f58; padding: 5px; }
    QMenu::item { padding: 8px 26px 8px 16px; }
    QMenu::item:selected { background: #33445d; border-radius: 4px; }
    QMenu::separator { height: 1px; background: #4b4f58; margin: 5px; }
    QTabWidget::pane { border: 1px solid #303d50; background: #1d2430; border-radius: 7px; }
    QTabBar::tab { background: #161b24; color: #94a6be; padding: 8px 14px; border: none; }
    QTabBar::tab:selected { background: #25344a; color: #b1ccff; border-bottom: 2px solid #89b4ff; }
    QPlainTextEdit, QTableWidget { background: #19212d; border: 1px solid #334156; border-radius: 7px; padding: 4px; color: #bccbdd; selection-background-color: #334c72; }
    QPlainTextEdit { font-family: 'Consolas'; font-size: 12px; }
    QHeaderView::section { background: #222c3a; color: #a0b2cb; padding: 7px; border: none; }
    QTableWidget::item { padding: 4px; }
    QScrollBar:vertical { background: #25272b; width: 10px; margin: 0; }
    QScrollBar::handle:vertical { background: #4b4f58; border-radius: 5px; min-height: 30px; }
    QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }
    QToolTip { background: #3a3d45; color: #edf2fa; border: 1px solid #52627b; padding: 6px; }
    QToolBar#workspaceNavigation { background: #161b24; border: none; border-bottom: 1px solid #303b4b; padding: 8px 12px; spacing: 8px; }
    QToolBar#workspaceNavigation QToolButton { color: #c4d4ec; background: transparent; border: 1px solid transparent; border-radius: 7px; padding: 8px 15px; font-weight: 600; }
    QToolBar#workspaceNavigation QToolButton:hover { background: #29374c; border-color: #526887; }
    QLabel#workspaceBrand { color: #e6efff; font-size: 18px; font-weight: 700; padding: 0 22px 0 2px; }
)";
}

class ControllerPreview final : public QWidget {
public:
    explicit ControllerPreview(QWidget* parent = nullptr) : QWidget(parent) {
        setMinimumSize(170, 104); setMaximumHeight(116);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setAccessibleName("Live stick and trigger monitor");
    }
    void setState(const core::ControllerState& state, bool available) {
        state_ = state; available_ = available; update();
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this); painter.setRenderHint(QPainter::Antialiasing);
        const qreal scale = std::min(width() / 200.0, height() / 116.0);
        painter.translate((width() - 200 * scale) / 2, (height() - 116 * scale) / 2); painter.scale(scale, scale);
        const QColor line(available_ ? "#767d89" : "#52565f"), active("#9cbaff");
        painter.setFont(QFont("Segoe UI", 8));
        for(int side = 0; side < 2; ++side) {
            const qreal x = side ? 151 : 49;
            painter.setPen(QColor("#a0a7b2"));
            painter.drawText(QRectF(x - 38, 0, 76, 16), Qt::AlignCenter, side ? "R2" : "L2");
            painter.setPen(Qt::NoPen); painter.setBrush(QColor("#222429"));
            painter.drawRoundedRect(QRectF(x - 34, 18, 68, 5), 2, 2);
            if(available_) { painter.setBrush(active); painter.drawRoundedRect(QRectF(x - 34, 18, 68 * state_.triggers[side], 5), 2, 2); }
            const QPointF center(x, 66);
            painter.setBrush(QColor("#282a30")); painter.setPen(QPen(line, 1)); painter.drawEllipse(center, 33, 33);
            painter.setPen(QPen(QColor("#444850"), 1));
            painter.drawLine(center + QPointF(-32, 0), center + QPointF(32, 0));
            painter.drawLine(center + QPointF(0, -32), center + QPointF(0, 32));
            if(available_) {
                const QPointF dot = center + QPointF(state_.sticks[side * 2] * 27, state_.sticks[side * 2 + 1] * 27);
                painter.setPen(Qt::NoPen); painter.setBrush(active); painter.drawEllipse(dot, 3.5, 3.5);
            }
            painter.setPen(QColor("#a0a7b2")); painter.drawText(QRectF(x - 36, 99, 72, 16), Qt::AlignCenter, side ? "Right stick" : "Left stick");
        }
    }
private:
    core::ControllerState state_{};
    bool available_{};
};

MainWindow::MainWindow(QString directory) {
    setWindowTitle(QString("%1 | Titan Two").arg(branding::name));
    setObjectName("apolloWindow");
    setStyleSheet(theme);
    resize(1600, 900);
    setMinimumSize(1180, 700);
    setDockOptions(AllowNestedDocks | AllowTabbedDocks | GroupedDragging);
    setTabPosition(Qt::AllDockWidgetAreas, QTabWidget::North);
    if(directory.isEmpty()) directory = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    QDir().mkpath(directory);
    settings_ = std::make_unique<QSettings>(directory + "/" + branding::settingsFile, QSettings::IniFormat);
    logFile_.setFileName(directory + "/session.jsonl");
    if(logFile_.size() > 1024 * 1024) {
        QFile::remove(directory + "/session.previous.jsonl");
        logFile_.rename(directory + "/session.previous.jsonl");
        logFile_.setFileName(directory + "/session.jsonl");
    }
    const bool logAvailable = logFile_.open(QIODevice::WriteOnly | QIODevice::Append);
    auto* file = menuBar()->addMenu("Apollo");
    file->addAction("Reset layout", this, [this] { resetLayout(); })->setObjectName("resetWorkspaceLayout");
    file->addAction("Check for updates…", this, [this] { if(onUpdatesRequested)onUpdatesRequested(); })->setObjectName("checkForUpdates");
    file->addSeparator();
    file->addAction("Exit", this, &QWidget::close);
    panelsMenu_ = menuBar()->addMenu("View");
    auto* detailsMenu = panelsMenu_->addMenu("Details");
    detailsMenu->addAction("Connection details", this, [this] { showDetails(0); });
    detailsMenu->addAction("Plugin catalog", this, [this] { showDetails(1); });
    detailsMenu->addAction("Event log", this, [this] { showDetails(2); });
    detailsMenu->addAction("Refresh devices", this, [this] { if(onRefreshRequested) onRefreshRequested(); });
    panelsMenu_->addSeparator();
    auto* tools = menuBar()->addMenu("Tools");
    tools->addAction("Computer Vision", this, [this] { if(onComputerVisionRequested) onComputerVisionRequested(); })->setObjectName("openComputerVision");
    tools->addAction("Titan memory slots", this, [this] { if(onTitanSlotsRequested) onTitanSlotsRequested(); })->setObjectName("openTitanSlots");
    tools->setObjectName("workspaceTools");
    auto* navigation = addToolBar("Workspace"); navigation->setObjectName("workspaceNavigation");
    navigation->setMovable(false); navigation->setFloatable(false);
    auto* brand = new QLabel("Apollo"); brand->setObjectName("workspaceBrand"); navigation->addWidget(brand);
    navigation->addAction("Live view",this,[this]{if(onComputerVisionRequested)onComputerVisionRequested();})->setObjectName("openLiveWorkspace");
    auto* resourcesAction=navigation->addAction("Resources",this,[this]{showPanel("resourceLibraryDock");});
    resourcesAction->setObjectName("openResourceLibrary"); tools->addAction(resourcesAction);
    auto* spacer=new QWidget;spacer->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Preferred);navigation->addWidget(spacer)->setObjectName("navigationSpacer");
    auto* panels=new QToolButton;panels->setText("Panels");panels->setPopupMode(QToolButton::InstantPopup);panels->setMenu(panelsMenu_);navigation->addWidget(panels);

    auto* files = new QWidget; files->setObjectName("scriptBrowser"); files->setMinimumWidth(180);
    auto* filesLayout = new QVBoxLayout(files); filesLayout->setContentsMargins(8, 8, 8, 8); filesLayout->setSpacing(6);
    auto* folderRow = new QHBoxLayout;
    auto* folderPath = new QLineEdit; folderPath->setObjectName("scriptFolder"); folderPath->setReadOnly(true); folderPath->setMinimumWidth(0); folderPath->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    auto* browseFolder = new QPushButton("..."); browseFolder->setObjectName("browseScriptFolder"); browseFolder->setToolTip("Choose script folder"); browseFolder->setFixedWidth(28);
    folderRow->addWidget(folderPath, 1); folderRow->addWidget(browseFolder); filesLayout->addLayout(folderRow);
    auto* fileModel = new QFileSystemModel(this); fileModel->setReadOnly(true); fileModel->setFilter(QDir::AllDirs | QDir::Files | QDir::NoDotAndDotDot);
    fileModel->setNameFilters({"*.py", "*.gpc", "*.gph"}); fileModel->setNameFilterDisables(false);
    auto* fileTree = new QTreeView; fileTree->setObjectName("scriptFiles"); fileTree->setModel(fileModel); fileTree->setHeaderHidden(true); fileTree->setIndentation(14); fileTree->setAnimated(false);
    fileTree->setDragEnabled(true); fileTree->setDragDropMode(QAbstractItemView::DragOnly); fileTree->setSelectionMode(QAbstractItemView::SingleSelection);
    for(int column=1;column<4;++column) fileTree->hideColumn(column);
    fileTree->setToolTip("Double-click a Python script to select it. Drag a GPC script onto a Titan memory slot."); filesLayout->addWidget(fileTree, 1);
    const auto setFolder = [this, folderPath, fileTree, fileModel](const QString& path) {
        const auto root = QFileInfo(path).absoluteFilePath(); fileModel->setRootPath(root); fileTree->setRootIndex(fileModel->index(root));
        folderPath->setText(QDir::toNativeSeparators(root)); folderPath->setToolTip(root); folderPath->setCursorPosition(folderPath->text().size()); settings_->setValue("scriptFolder", root);
    };
    QString initialFolder = settings_->value("scriptFolder").toString();
    if(!QFileInfo(initialFolder).isDir()) initialFolder = QCoreApplication::applicationDirPath() + "/scripts";
    if(!QFileInfo(initialFolder).isDir()) initialFolder = QDir::currentPath() + "/scripts";
    if(!QFileInfo(initialFolder).isDir()) initialFolder = QDir::homePath();
    setFolder(initialFolder);
    connect(browseFolder, &QPushButton::clicked, this, [this, folderPath, setFolder] {
        const auto path = QFileDialog::getExistingDirectory(this, "Choose script folder", folderPath->text()); if(!path.isEmpty()) setFolder(path);
    });
    connect(fileTree, &QTreeView::doubleClicked, this, [this, fileModel](const QModelIndex& index) {
        const auto file = fileModel->fileInfo(index); if(!file.isFile()) return;
        if(file.suffix().compare("py", Qt::CaseInsensitive)==0) {
            showPanel("computerVisionDock"); if(onPythonScriptSelected) onPythonScriptSelected(file.absoluteFilePath());
        } else if(file.suffix().compare("gpc", Qt::CaseInsensitive)==0) showPanel("titanSlotsDock");
    });
    filesDock_ = new WorkspaceDock("Custom files", "filesDock", this); filesDock_->setWidget(files); addDockWidget(Qt::LeftDockWidgetArea, filesDock_); panelsMenu_->addAction(filesDock_->panelAction());

    auto* center = new QWidget;
    center->setObjectName("workspace");
    center->setMinimumWidth(180); center->setMaximumHeight(252);
    auto* layout = new QVBoxLayout(center);
    layout->setContentsMargins(7, 7, 7, 7);
    layout->setSpacing(6);

    auto* connectionCard = card("connectionCard");
    auto* connectionLayout = new QVBoxLayout(connectionCard);
    connectionLayout->setContentsMargins(10, 10, 10, 8);
    connectionLayout->setSpacing(8);
    auto* connectionHeading = new QHBoxLayout;
    connectionHeading->setSpacing(12);
    connectionHeading->addWidget(label("Titan Two", "heading"));
    connectionHeading->addStretch();
    connectionStatus_ = label("Checking device", "caption");
    connectionStatus_->setObjectName("connectionStatus");
    connectionHeading->addWidget(connectionStatus_);
    connectionLayout->addLayout(connectionHeading);
    deviceIdentity_ = label("USB connection", "caption");
    deviceIdentity_->setObjectName("deviceIdentity");
    deviceIdentity_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    connectionLayout->addWidget(deviceIdentity_);
    auto* connectionBody = new QVBoxLayout;
    connectionBody->setSpacing(8);
    connectionDetail_ = label("Looking for your Titan Two.", "muted");
    connectionDetail_->setObjectName("connectionDetail");
    connectionDetail_->setWordWrap(true);
    connectionBody->addWidget(connectionDetail_, 1);
    connectButton_ = new QPushButton("Connect Titan");
    connectButton_->setObjectName("connectButton");
    connectButton_->setMinimumWidth(160);
    connectButton_->setEnabled(false);
    connect(connectButton_, &QPushButton::clicked, this, [this] {
        if(sessionActive_) { if(onDisconnectRequested) onDisconnectRequested(); }
        else if(onConnectRequested) onConnectRequested();
    });
    connectionBody->addWidget(connectButton_, 0, Qt::AlignLeft);
    connectionLayout->addLayout(connectionBody);
    auto* details = new QPushButton("Connection details");
    details->setObjectName("connectionDetailsButton");
    details->setProperty("role", "quiet");
    details->setCursor(Qt::PointingHandCursor);
    connect(details, &QPushButton::clicked, this, [this] { showDetails(); });
    connectionLayout->addWidget(details, 0, Qt::AlignLeft);
    auto* bridgePanel = new QWidget; bridgePanel->setObjectName("titanConnectionPanel"); bridgePanel->setMinimumWidth(250);
    auto* bridgeLayout = new QVBoxLayout(bridgePanel); bridgeLayout->setContentsMargins(7, 7, 7, 7); bridgeLayout->addWidget(connectionCard); bridgeLayout->addStretch();
    bridgeDock_ = new WorkspaceDock("Titan connection", "titanBridgeDock", this); bridgeDock_->setWidget(bridgePanel); addDockWidget(Qt::RightDockWidgetArea, bridgeDock_); panelsMenu_->addAction(bridgeDock_->panelAction());

    auto* inputCard = card("controllerCard");
    auto* inputLayout = new QVBoxLayout(inputCard);
    inputLayout->setContentsMargins(6, 6, 6, 6);
    inputLayout->setSpacing(3);
    auto* inputHeading = new QHBoxLayout;
    inputHeading->addStretch();
    inputStatus_ = label("No live data", "caption");
    inputStatus_->setObjectName("inputStatus");
    inputHeading->addWidget(inputStatus_);
    inputLayout->addLayout(inputHeading);
    auto* inputBody = new QVBoxLayout;
    inputBody->setSpacing(4);
    controllerPreview_ = new ControllerPreview;
    controllerPreview_->setObjectName("controllerPreview");
    inputBody->addWidget(controllerPreview_, 1);
    auto* readings = new QVBoxLayout;
    readings->setSpacing(3);
    auto* axisGrid = new QGridLayout;
    axisGrid->setHorizontalSpacing(5);
    axisGrid->setVerticalSpacing(2);
    const QStringList names = {"L stick", "R stick", "Triggers"};
    for(int group = 0; group < 3; ++group) {
        axisGrid->addWidget(label(names[group], "axisLabel"), 0, group);
        for(int index = 0; index < 2; ++index) {
            const int valueIndex = group * 2 + index;
            auto* value = label(unavailable, "axisValue");
            value->setObjectName(QString("axis%1").arg(valueIndex));
            value->setMinimumWidth(36);
            const QString axisName = group == 2 ? (index == 0 ? "L" : "R") : (index == 0 ? "X" : "Y");
            value->setAccessibleName(names[group] + " " + axisName);
            axes_[valueIndex] = value;
            auto* readout = new QHBoxLayout;
            readout->setSpacing(3);
            readout->addWidget(label(axisName, "caption"));
            readout->addWidget(value, 1);
            axisGrid->addLayout(readout, index + 1, group);
        }
    }
    readings->addLayout(axisGrid);
    inputBody->addLayout(readings);
    inputLayout->addLayout(inputBody, 1);
    buttons_ = label("Buttons  " + QString(unavailable), "caption");
    buttons_->setObjectName("controllerButtons");
    buttons_->setWordWrap(true);
    inputLayout->addWidget(buttons_);
    layout->addWidget(inputCard, 1);

    footer_ = label("Waiting for a hardware connection", "caption");
    footer_->setObjectName("workspaceFooter");
    footer_->setWordWrap(true);
    statusBar()->addWidget(footer_, 1);
    statusBar()->addPermanentWidget(label(QString("Apollo %1").arg(APOLLO_VERSION), "caption"));
    monitorDock_ = new WorkspaceDock("Controller", "titanMonitorDock", this);
    monitorDock_->setWidget(center); addDockWidget(Qt::LeftDockWidgetArea, monitorDock_); splitDockWidget(filesDock_, monitorDock_, Qt::Vertical);
    panelsMenu_->addAction(monitorDock_->panelAction());

    auto* detailsPanel = new QWidget;
    detailsPanel->setObjectName("connectionDetails");
    detailsPanel->setMinimumSize(320, 100);
    auto* detailsLayout = new QVBoxLayout(detailsPanel);
    detailsLayout->setContentsMargins(7, 5, 7, 5);
    detailsLayout->setSpacing(4);
    detailsTabs_ = new QTabWidget;
    diagnostics_ = new QPlainTextEdit;
    diagnostics_->setObjectName("bridgeDiagnostics");
    diagnostics_->setReadOnly(true);
    diagnostics_->setPlaceholderText("Connection information will appear after device discovery.");
    detailsTabs_->addTab(diagnostics_, "Connection");
    pluginTable_ = table({"Plugin", "Category", "State"});
    pluginTable_->setObjectName("pluginCatalog");
    detailsTabs_->addTab(pluginTable_, "Plugins");
    logPanel_ = new QPlainTextEdit;
    logPanel_->setObjectName("eventLog");
    logPanel_->setReadOnly(true);
    logPanel_->setMaximumBlockCount(400);
    detailsTabs_->addTab(logPanel_, "Event log"); detailsTabs_->setCurrentWidget(logPanel_);
    detailsLayout->addWidget(detailsTabs_, 1);
    detailsDock_ = new WorkspaceDock("Output", "detailsDock", this);
    detailsDock_->setWidget(detailsPanel); addDockWidget(Qt::BottomDockWidgetArea, detailsDock_);
    panelsMenu_->addAction(detailsDock_->panelAction());

    discoverPlugins();
    defaultDockState_ = saveState(layoutSchema);
    // Restore only after installPanels has registered every dock. Restoring a
    // saved split tree here and replacing it while docks are still missing
    // leaves stale Qt layout placeholders during subsequent split operations.
    refreshInputDisplay();
    appendEvent("application.started", "Titan workspace ready. Waiting for hardware discovery.");
    if(!logAvailable) appendEvent("log.unavailable", "Disk log unavailable; events remain visible in this window.");
}

MainWindow::~MainWindow() = default;

WorkspaceDock* MainWindow::panel(const QString& id) const {
    for(auto* dock : {monitorDock_, cvDock_, slotsDock_, detailsDock_, filesDock_, bridgeDock_, videoDock_, captureDock_, datasetDock_, networkDock_, resourcesDock_})
        if(dock && dock->objectName() == id) return dock;
    return nullptr;
}

void MainWindow::installPanels(QWidget* computerVision, QWidget* titanSlots, QWidget* video, QWidget* capture, QWidget* datasetStudio, QWidget* networkTiming, QWidget* resourceLibrary) {
    if(cvDock_ || slotsDock_ || !computerVision || !titanSlots) return;
    cvDock_ = new WorkspaceDock("Scripts", "computerVisionDock", this);
    auto* cvScroll = new QScrollArea; cvScroll->setObjectName("cvPanelScroll");
    cvScroll->setFrameShape(QFrame::NoFrame); cvScroll->setWidgetResizable(true);
    cvScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff); cvScroll->setMinimumSize(260,240);
    if(computerVision->layout()) computerVision->layout()->setSizeConstraint(QLayout::SetMinimumSize);
    cvScroll->setWidget(computerVision); cvDock_->setWidget(cvScroll);
    captureDock_ = new WorkspaceDock("Capture", "captureDock", this); captureDock_->setWidget(capture ? capture : new QWidget);
    videoDock_ = new WorkspaceDock("Live view", "videoDisplayDock", this); videoDock_->setWidget(video ? video : new QWidget);
    slotsDock_ = new WorkspaceDock("Memory slots", "titanSlotsDock", this);
    auto* slotsScroll = new QScrollArea; slotsScroll->setFrameShape(QFrame::NoFrame); slotsScroll->setWidgetResizable(true);
    slotsScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff); slotsScroll->setMinimumSize(250, 260);
    if(titanSlots->layout()) titanSlots->layout()->setSizeConstraint(QLayout::SetMinimumSize);
    slotsScroll->setWidget(titanSlots); slotsDock_->setWidget(slotsScroll);
    for(auto* dock : {cvDock_, captureDock_}) { addDockWidget(Qt::RightDockWidgetArea, dock); panelsMenu_->addAction(dock->panelAction()); }
    for(auto* dock : {videoDock_, slotsDock_}) { addDockWidget(Qt::RightDockWidgetArea, dock); panelsMenu_->addAction(dock->panelAction()); }
    // A compact control column on each side gives the preview the full height.
    // Secondary tools remain dockable but do not take permanent screen space.
    splitDockWidget(cvDock_, videoDock_, Qt::Horizontal);
    splitDockWidget(videoDock_, bridgeDock_, Qt::Horizontal);
    splitDockWidget(cvDock_, captureDock_, Qt::Vertical);
    splitDockWidget(bridgeDock_, slotsDock_, Qt::Vertical);
    tabifyDockWidget(cvDock_,filesDock_);
    tabifyDockWidget(slotsDock_,monitorDock_);
    setCorner(Qt::BottomLeftCorner, Qt::LeftDockWidgetArea);
    setCorner(Qt::BottomRightCorner, Qt::RightDockWidgetArea);
    for(auto* dock : {cvDock_, captureDock_, videoDock_, bridgeDock_, slotsDock_}) dock->show();
    for(auto* dock : {filesDock_,monitorDock_,detailsDock_}) dock->hide();
    cvDock_->raise();slotsDock_->raise();
    if(datasetStudio) {
        auto* navigation=findChild<QToolBar*>("workspaceNavigation");
        auto* action=new QAction("Dataset Studio",this);action->setObjectName("openDatasetStudio");
        connect(action,&QAction::triggered,this,[this]{showPanel("datasetStudioDock");});
        navigation->insertAction(findChild<QAction*>("navigationSpacer"),action);
        datasetDock_=new WorkspaceDock("Dataset Studio","datasetStudioDock",this);
        auto* scroll=new QScrollArea;scroll->setFrameShape(QFrame::NoFrame);scroll->setWidgetResizable(true);scroll->setMinimumSize(330,240);
        scroll->setWidget(datasetStudio);datasetDock_->setWidget(scroll);
        addDockWidget(Qt::RightDockWidgetArea,datasetDock_);tabifyDockWidget(videoDock_,datasetDock_);
        panelsMenu_->addAction(datasetDock_->panelAction());datasetDock_->hide();
    }
    if(networkTiming) {
        findChild<QMenu*>("workspaceTools")->addAction("NetX network timing",this,[this]{showPanel("networkTimingDock");})->setObjectName("openNetworkTiming");
        networkDock_=new WorkspaceDock("NetX network timing","networkTimingDock",this);
        auto* scroll=new QScrollArea;scroll->setWidgetResizable(true);scroll->setFrameShape(QFrame::NoFrame);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);scroll->setWidget(networkTiming);networkDock_->setWidget(scroll);
        addDockWidget(Qt::RightDockWidgetArea,networkDock_);tabifyDockWidget(videoDock_,networkDock_);
        panelsMenu_->addAction(networkDock_->panelAction());networkDock_->hide();
    }
    if(resourceLibrary) {
        resourcesDock_=new WorkspaceDock("Resources","resourceLibraryDock",this);
        resourcesDock_->setWidget(resourceLibrary);
        addDockWidget(Qt::RightDockWidgetArea,resourcesDock_);tabifyDockWidget(videoDock_,resourcesDock_);
        panelsMenu_->addAction(resourcesDock_->panelAction());resourcesDock_->hide();
    }
    defaultDockState_ = saveState(layoutSchema);
    onComputerVisionRequested = [this] { showPanel("computerVisionDock"); showPanel("captureDock"); showPanel("videoDisplayDock"); };
    onTitanSlotsRequested = [this] { showPanel("titanBridgeDock"); showPanel("titanSlotsDock"); };
    restoreLayout();
    // Apply default proportions after Qt knows the window size. A schema-5
    // arrangement is user controlled and is never resized on subsequent starts.
    QTimer::singleShot(0, this, &MainWindow::sizeDefaultPanels);
}

void MainWindow::sizeDefaultPanels() {
    if(!defaultPanelSizingPending_ || !videoDock_) return;
    if(!isVisible()) return;
    // restoreGeometry marks the window maximized before Windows supplies its
    // final size. Do not consume the pending sizing pass at the restored normal
    // width; resizeEvent will schedule it again after the native maximize.
    if(isMaximized() && screen() && width() + 32 < screen()->availableGeometry().width()) return;
    // All three default columns share one horizontal split. With no central
    // widget, separate left/right outer dock areas otherwise split the window
    // equally on Windows regardless of the requested script-column width.
    resizeDocks({cvDock_, videoDock_, bridgeDock_}, {286, std::max(500, width()-584), 286}, Qt::Horizontal);
    resizeDocks({cvDock_, captureDock_}, {430, 270}, Qt::Vertical);
    resizeDocks({bridgeDock_}, {220}, Qt::Vertical);
    defaultPanelSizingPending_ = false;
}

void MainWindow::resizeEvent(QResizeEvent* event) {
    QMainWindow::resizeEvent(event);
    if(defaultPanelSizingPending_) QTimer::singleShot(0, this, &MainWindow::sizeDefaultPanels);
}

void MainWindow::showPanel(const QString& id) {
    if(auto* dock = panel(id)) { dock->show(); dock->raise(); dock->setFocus(); }
}

QMenu* MainWindow::createPopupMenu() {
    auto* menu = new QMenu(this);
    for(auto* dock : {monitorDock_, cvDock_, slotsDock_, detailsDock_, filesDock_, bridgeDock_, videoDock_, captureDock_, datasetDock_, networkDock_, resourcesDock_})
        if(dock) menu->addAction(dock->panelAction());
    return menu;
}

void MainWindow::setSessionActive(bool active) {
    sessionActive_ = active;
    connectButton_->setText(active ? "Disconnect" : "Connect Titan");
    connectButton_->setEnabled(active || canConnect_);
}

void MainWindow::setBridgeStatus(const QString& title, const QString& detail, bool connected, bool canConnect) {
    bridgeConnected_ = connected;
    canConnect_ = canConnect;
    connectionStatus_->setText(title);
    if(connectionStatus_->property("connected").toBool() != connected) {
        connectionStatus_->setProperty("connected", connected);
        connectionStatus_->style()->unpolish(connectionStatus_);
        connectionStatus_->style()->polish(connectionStatus_);
    }
    connectionDetail_->setText(detail);
    connectButton_->setEnabled(sessionActive_ || canConnect_);
    if(!connected) clearControllerState();
    else if(!controllerDataAvailable_) footer_->setText("Titan connected. Waiting for controller state.");
}

void MainWindow::setDeviceIdentity(const QString& identity) {
    deviceIdentity_->setText(identity.isEmpty() ? "USB connection" : identity);
}

void MainWindow::setControllerState(const core::ControllerState& state, const QString& source) {
    if(!state.connected || !core::validState(state)) {
        clearControllerState();
        return;
    }
    controllerState_ = state;
    controllerDataAvailable_ = true;
    inputSource_ = source;
    refreshInputDisplay();
}

void MainWindow::clearControllerState(const QString& reason) {
    controllerState_ = {};
    controllerDataAvailable_ = false;
    inputSource_ = reason;
    refreshInputDisplay();
}

void MainWindow::refreshInputDisplay() {
    const QStringList axisNames = {"Left stick X", "Left stick Y", "Right stick X", "Right stick Y", "Left trigger", "Right trigger"};
    for(std::size_t i = 0; i < axes_.size(); ++i) {
        const float value = i < 4 ? controllerState_.sticks[i] : controllerState_.triggers[i - 4];
        axes_[i]->setText(controllerDataAvailable_ ? QString::number(value, 'f', 2) : QString(unavailable));
        const auto accessibleValue = axisNames[static_cast<int>(i)] + ": " + axes_[i]->text();
        if(axes_[i]->accessibleName() != accessibleValue) axes_[i]->setAccessibleName(accessibleValue);
    }
    controllerPreview_->setState(controllerState_, controllerDataAvailable_);
    if(!controllerDataAvailable_) {
        inputStatus_->setText("No live data");
        buttons_->setText("Buttons  " + QString(unavailable));
        if(buttons_->accessibleName()!=buttons_->text()) buttons_->setAccessibleName(buttons_->text());
        footer_->setText(!inputSource_.isEmpty() ? inputSource_ : bridgeConnected_
            ? "Titan connected. Waiting for controller state." : "Waiting for a hardware connection");
        return;
    }
    inputStatus_->setText("Live hardware input");
    const QStringList names = {"Cross", "Circle", "Square", "Triangle", "L1", "R1",
        "Create / Share", "Options", "L3", "R3", "Up", "Down", "Left", "Right", "PS", "Touchpad"};
    QStringList pressed;
    for(int i = 0; i < names.size(); ++i) if(controllerState_.pressed(static_cast<core::Button>(i))) pressed << names[i];
    buttons_->setText("Buttons  " + (pressed.isEmpty() ? "None pressed" : pressed.join("   ")));
    if(buttons_->accessibleName()!=buttons_->text()) buttons_->setAccessibleName(buttons_->text());
    footer_->setText(inputSource_.isEmpty() ? "Receiving controller reports from Titan Two" : inputSource_);
}

void MainWindow::setDiagnostics(const QString& detail) {
    if(diagnostics_->toPlainText() != detail) diagnostics_->setPlainText(detail);
}

void MainWindow::showDetails(int tab) {
    detailsTabs_->setCurrentIndex(tab);
    showPanel("detailsDock");
}

void MainWindow::discoverPlugins() {
    pluginTable_->setRowCount(0);
    acceptedPlugins_ = 0;
    for(const auto& entry : plugins::discover(QCoreApplication::applicationDirPath() + "/plugins")) {
        const bool builtin = entry.valid && entry.manifest.runtime == "builtin";
        if(builtin) ++acceptedPlugins_;
        const QString state = !entry.valid ? "Rejected" : builtin ? "Development only" : "Execution unavailable";
        const int row = pluginTable_->rowCount();
        pluginTable_->insertRow(row);
        const QStringList values = {entry.manifest.displayName.isEmpty() ? "Invalid manifest" : entry.manifest.displayName, entry.manifest.category, state};
        for(int c = 0; c < values.size(); ++c) {
            auto* item = new QTableWidgetItem(values[c]);
            item->setToolTip(entry.valid ? entry.manifest.id + "\nAPI " + entry.manifest.apiVersion : entry.error);
            pluginTable_->setItem(row, c, item);
        }
        if(!entry.valid) appendEvent("plugin.rejected", entry.error);
    }
}

void MainWindow::saveLayout() {
    if(networkDock_) settings_->setValue("networkDockRegistered",true);
    if(datasetDock_) settings_->setValue("datasetDockRegistered",true);
    settings_->setValue("schemaVersion", layoutSchema);
    settings_->setValue("geometry", saveGeometry());
    settings_->setValue("layout", saveState(layoutSchema));
    settings_->sync();
}

void MainWindow::restoreLayout() {
    layoutRestored_ = false;
    const int savedSchema = settings_->value("schemaVersion").toInt();
    if(savedSchema != layoutSchema && savedSchema != 2 && savedSchema != 3 && savedSchema != 4) return;
    if(savedSchema != layoutSchema) {
        settings_->setValue("schemaBeforeRefresh",savedSchema);
        settings_->setValue("geometryBeforeRefresh",settings_->value("geometry"));
        settings_->setValue("layoutBeforeRefresh",settings_->value("layout"));
        settings_->sync();
    }
    layoutRestored_ = restoreGeometry(settings_->value("geometry").toByteArray());
    if(savedSchema == layoutSchema) {
        const auto state = settings_->value("layout").toByteArray();
        if(!state.isEmpty()) {
            if(restoreState(state, layoutSchema)) defaultPanelSizingPending_ = false;
            else restoreState(defaultDockState_, layoutSchema);
        }
        // Imported or edited settings cannot leave a panel in a separate window.
        for(auto* dock : {monitorDock_, cvDock_, slotsDock_, detailsDock_, filesDock_, bridgeDock_, videoDock_, captureDock_, datasetDock_, networkDock_, resourcesDock_})
            if(dock && dock->isFloating()) dock->setFloating(false);
    }
    bool reachable = false;
    const QRect titleArea(frameGeometry().topLeft(), QSize(frameGeometry().width(), 32));
    for(auto* screen : QGuiApplication::screens()) {
        const auto overlap = screen->availableGeometry().intersected(titleArea);
        if(overlap.width() >= 80 && overlap.height() >= 16) reachable = true;
    }
    if(!reachable && QGuiApplication::primaryScreen()) move(QGuiApplication::primaryScreen()->availableGeometry().topLeft() + QPoint(40, 40));
}

void MainWindow::resetLayout() {
    // Check every guard before closing anything; do not partially reset a
    // workspace while the Titan programmer still owns the device.
    for(auto* dock : {cvDock_, slotsDock_, detailsDock_})
        if(dock && dock->canClose && !dock->canClose()) { dock->show(); dock->raise(); return; }
    defaultDockLayout();
    if(!isMaximized() && !isFullScreen()) {
        resize(1600, 900);
        if(auto* screen = QGuiApplication::primaryScreen()) move(screen->availableGeometry().center() - rect().center());
    }
    QTimer::singleShot(0, this, &MainWindow::saveLayout);
}

void MainWindow::defaultDockLayout() {
    for(auto* dock : {cvDock_, slotsDock_, detailsDock_, networkDock_}) if(dock) dock->close();
    restoreState(defaultDockState_, layoutSchema);
    defaultPanelSizingPending_ = true;
    for(auto* dock : {monitorDock_, cvDock_, slotsDock_, detailsDock_, filesDock_, bridgeDock_, videoDock_, captureDock_, datasetDock_, networkDock_, resourcesDock_})
        if(dock && dock->isFloating()) dock->setFloating(false);
    for(auto* dock : {filesDock_, monitorDock_, detailsDock_, datasetDock_, networkDock_, resourcesDock_}) if(dock) dock->hide();
    for(auto* dock : {bridgeDock_, cvDock_, captureDock_, videoDock_, slotsDock_}) if(dock) dock->show();
    if(cvDock_) cvDock_->raise();
    if(slotsDock_) slotsDock_->raise();
    if(videoDock_) videoDock_->raise();
    QTimer::singleShot(0, this, &MainWindow::sizeDefaultPanels);
}

void MainWindow::appendEvent(const QString& event, const QString& message) {
    const auto time = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    if(logPanel_) logPanel_->appendPlainText(time.mid(11, 12) + "  " + message);
    if(logFile_.isOpen()) {
        logFile_.write(QJsonDocument(QJsonObject{{"time", time}, {"event", event}, {"message", message}}).toJson(QJsonDocument::Compact) + "\n");
        logFile_.flush();
    }
}

void MainWindow::closeEvent(QCloseEvent* event) {
    if(canClose&&!canClose()) { event->ignore(); return; }
    if(onDisconnectRequested) onDisconnectRequested();
    saveLayout();
    QMainWindow::closeEvent(event);
}
}
