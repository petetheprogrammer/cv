#include "main_window.h"
#include "workspace_dock.h"
#include "branding.h"
#include "controller_labels.h"
#include "plugins/catalog.h"
#include <QApplication>
#include <QButtonGroup>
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
#include <QMessageBox>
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
constexpr int layoutSchema = 6;
constexpr auto unavailable = "\xE2\x80\x94";

QLabel* label(const QString& text, const char* role, QWidget* parent = nullptr) {
    auto* result = new QLabel(text, parent);
    result->setProperty("role", role);
    return result;
}

QString pressedControllerButtons(const core::ControllerState& state) {
    static const auto names = titanControlLabels().mid(0, 16);
    QStringList pressed;
    for (int i = 0; i < names.size(); ++i) {
        if (state.pressed(static_cast<core::Button>(i))) pressed << names[i];
    }
    return pressed.isEmpty() ? QStringLiteral("None pressed") : pressed.join("   ");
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
    QMainWindow { background: #15191e; }
    QDialog { background: #191e24; color: #edf1f4; }
    QDockWidget { background: #252b32; color: #edf1f4; font-size: 13px; font-weight: 600; }
    QDockWidget::title { background: #252b32; padding: 8px 11px; text-align: left; border-bottom: 1px solid #3a454f; }
    QMainWindow::separator { background: #13171b; width: 5px; height: 5px; }
    QMainWindow::separator:hover { background: #81c9f3; }
    QStatusBar { background: #191e24; color: #b2bec9; padding: 2px 10px; }
    QStatusBar::item { border: none; }
    QWidget { color: #edf1f4; font-family: 'Segoe UI'; font-size: 12px; }
    QWidget#workspace, QWidget#scriptBrowser, QWidget#titanConnectionPanel,
    QWidget#connectionDetails, QWidget#cvWindow, QWidget#cvCapturePanel,
    QWidget#titanSlotsWindow, QWidget#resourceLibrary { background: #20262d; }
    QScrollArea { background: #20262d; border: none; }
    QTreeView { background: #191e24; border: none; selection-background-color: #31566e; selection-color: #edf1f4; }
    QLineEdit, QComboBox, QSpinBox, QDoubleSpinBox { background: #161c22; border: 1px solid #3a454f; border-radius: 4px; padding: 5px; color: #edf1f4; selection-background-color: #31566e; selection-color: #edf1f4; }
    QComboBox QAbstractItemView { background: #161c22; color: #edf1f4; selection-background-color: #31566e; selection-color: #edf1f4; }
    QCheckBox { spacing: 8px; padding: 3px 0; }
    QLabel { background: transparent; border: none; }
    QLabel[role='brand'] { color: #81c9f3; font-size: 12px; font-weight: 700; letter-spacing: 3px; }
    QLabel[role='title'] { font-size: 28px; font-weight: 600; }
    QLabel[role='heading'] { font-size: 14px; font-weight: 600; }
    QLabel[role='section'] { font-size: 13px; font-weight: 600; }
    QLabel[role='muted'] { color: #b2bec9; }
    QLabel[role='hint'] { color: #b2bec9; font-size: 12px; }
    QLabel[role='caption'] { color: #b2bec9; font-size: 12px; }
    QLabel[role='axisLabel'] { color: #b2bec9; font-size: 12px; }
    QLabel[role='axisValue'] { font-family: 'Consolas'; font-size: 12px; color: #edf1f4; }
    QLabel#connectionStatus { color: #b2bec9; background: #223b4c; border-radius: 4px; padding: 3px 6px; font-size: 12px; }
    QLabel#connectionStatus[connected='true'] { color: #9bd8bb; background: #203831; }
    QFrame[role='card'] { background: #20262d; border: none; }
    QFrame[role='resourceCard'] { background: #20262d; border: 1px solid #3a454f; border-radius: 9px; }
    QFrame#inputDivider { background: #3a454f; border: none; max-width: 1px; }
    QPushButton { background: #303943; color: #edf1f4; padding: 6px 10px; border: 1px solid transparent; border-radius: 6px; font-weight: 600; }
    QPushButton:hover { background: #223b4c; border-color: #596875; }
    QPushButton:pressed { background: #293e4c; }
    QPushButton:focus { border: 1px solid #81c9f3; }
    QPushButton:disabled { color: #8b98a4; background: #252b32; border-color: #3a454f; }
    QPushButton:checked, QPushButton[selected='true'] { background: #2b465a; color: #ffffff; border-color: #73a9c9; }
    QPushButton[role='primary']:enabled { background: #80c8f2; color: #122a37; border-color: #80c8f2; }
    QPushButton[role='primary']:enabled:hover { background: #a1d8f9; }
    QPushButton#connectButton { background: #294656; color: #b5e1fb; border: 1px solid transparent; padding: 6px 10px; }
    QPushButton#connectButton:hover { color: #122a37; background: #a1d8f9; border-color: #a1d8f9; }
    QPushButton#connectButton:pressed { color: #122a37; background: #80c8f2; }
    QPushButton#connectButton:disabled { background: #252b32; color: #8b98a4; border-color: #3a454f; }
    QPushButton[role='quiet'] { color: #81c9f3; background: transparent; border: none; padding: 7px 2px; font-size: 12px; }
    QPushButton[role='quiet']:hover { color: #81c9f3; text-decoration: underline; }
    QMenuBar { background: #11161b; color: #e2e6ea; padding: 0px 8px; border: none; }
    QMenuBar::item { padding: 5px 9px; background: transparent; }
    QMenuBar::item:selected { background: #39424e; color: #ffffff; border-radius: 4px; }
    QMenu { background: #161c22; border: 1px solid #596875; padding: 5px; }
    QMenu::item { padding: 8px 26px 8px 16px; }
    QMenu::item:selected { background: #223b4c; border-radius: 4px; }
    QMenu::separator { height: 1px; background: #596875; margin: 5px; }
    QTabWidget::pane { border: 1px solid #3a454f; background: #20262d; border-radius: 4px; }
    QTabBar::tab { background: #191e24; color: #b2bec9; padding: 6px 12px; border: none; }
    QTabBar::tab:selected { background: #20262d; color: #edf1f4; border-bottom: 2px solid #81c9f3; }
    QPlainTextEdit, QTableWidget { background: #20262d; border: 1px solid #3a454f; border-radius: 4px; padding: 4px; color: #edf1f4; selection-background-color: #31566e; selection-color: #edf1f4; }
    QTableWidget { alternate-background-color: #252c34; border: none; }
    QPlainTextEdit { font-family: 'Consolas'; font-size: 12px; }
    QHeaderView::section { background: #191e24; color: #b2bec9; padding: 5px; border: none; }
    QTableWidget::item { padding: 4px; }
    QScrollBar:vertical { background: #191e24; width: 10px; margin: 0; }
    QScrollBar::handle:vertical { background: #596875; border-radius: 5px; min-height: 30px; }
    QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }
    QToolTip { background: #223b4c; color: #edf1f4; border: 1px solid #596875; padding: 6px; }
    QToolBar#workspaceNavigation { background: #11161b; border: none; padding: 6px 12px 9px; spacing: 3px; }
    QToolBar#workspaceNavigation QToolButton { color: #eff1f3; background: transparent; border: 1px solid transparent; border-radius: 4px; padding: 5px 12px; font-weight: 600; }
    QToolBar#workspaceNavigation QToolButton:hover { background: #384350; border-color: transparent; }
    QToolBar#workspaceNavigation QToolButton:focus { border-color: #80c8f2; }
    QLabel#workspaceBrand { color: #fafaf8; font-size: 22px; font-weight: 700; padding: 0 20px 1px 6px; }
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
        if (available_ == available && state_.sticks == state.sticks && state_.triggers == state.triggers) return;
        state_ = state; available_ = available; update();
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this); painter.setRenderHint(QPainter::Antialiasing);
        const qreal scale = std::min(width() / 200.0, height() / 116.0);
        painter.translate((width() - 200 * scale) / 2, (height() - 116 * scale) / 2); painter.scale(scale, scale);
        const QColor line(available_ ? "#6aa6c8" : "#536573"), active("#81c9f3");
        painter.setFont(QFont("Segoe UI", 8));
        for(int side = 0; side < 2; ++side) {
            const qreal x = side ? 151 : 49;
            painter.setPen(QColor("#b2bec9"));
            painter.drawText(QRectF(x - 38, 0, 76, 16), Qt::AlignCenter, side ? "R2 / RT" : "L2 / LT");
            painter.setPen(Qt::NoPen); painter.setBrush(QColor("#384753"));
            painter.drawRoundedRect(QRectF(x - 34, 18, 68, 5), 2, 2);
            if(available_) { painter.setBrush(active); painter.drawRoundedRect(QRectF(x - 34, 18, 68 * state_.triggers[side], 5), 2, 2); }
            const QPointF center(x, 66);
            painter.setBrush(QColor("#1a2c37")); painter.setPen(QPen(line, 1)); painter.drawEllipse(center, 33, 33);
            painter.setPen(QPen(QColor("#3a454f"), 1));
            painter.drawLine(center + QPointF(-32, 0), center + QPointF(32, 0));
            painter.drawLine(center + QPointF(0, -32), center + QPointF(0, 32));
            if(available_) {
                const QPointF dot = center + QPointF(state_.sticks[side * 2] * 27, state_.sticks[side * 2 + 1] * 27);
                painter.setPen(Qt::NoPen); painter.setBrush(active); painter.drawEllipse(dot, 3.5, 3.5);
            }
            painter.setPen(QColor("#b2bec9")); painter.drawText(QRectF(x - 36, 99, 72, 16), Qt::AlignCenter, side ? "Right stick" : "Left stick");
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
    tools->addAction("Xbox / Titan setup",this,[this] {
        QMessageBox::information(this,"Xbox through Titan Two - preview",
            "1. In Gtuner IV, set Titan's output protocol to USB Xbox Series X|S for a Series console, or USB Xbox One for Xbox One. Close Gtuner before connecting Apollo.\n\n"
            "2. Connect the console's official Xbox controller to Titan INPUT-B for authentication, Titan OUTPUT to the Xbox, and Titan PROG to this PC. Confirm normal controller input works on the console first.\n\n"
            "3. Select Titan Two as Apollo's connection and choose your capture card. Start vision connects Titan, prepares the matching receiver in slot 1 and selects it.\n\n"
            "4. In Auto Swing > General > Button labels, choose Xbox. Titan uses the same equipped calibration and saved timing for PlayStation and Xbox. Confirm timing with practice pitches, then adjust it if needed. A/X/B select the swing button; RT + D-pad Left toggles output; B stops it.\n\n"
            "Xbox hardware, console authentication and gameplay have not been verified on this build. This guide does not change Titan configuration. Xbox Remote Play is not implemented.");
    })->setObjectName("xboxTitanSetup");
    tools->setObjectName("workspaceTools");
    auto* navigation = addToolBar("Workspace"); navigation->setObjectName("workspaceNavigation");
    navigation->setMovable(false); navigation->setFloatable(false);
    auto* emblem = new QLabel(navigation);
    emblem->setPixmap(windowIcon().pixmap(28, 28));
    navigation->addWidget(emblem);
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
    filesDock_ = new WorkspaceDock("Files", "filesDock", this); filesDock_->setWidget(files); addDockWidget(Qt::LeftDockWidgetArea, filesDock_); panelsMenu_->addAction(filesDock_->panelAction());

    auto* center = new QWidget;
    center->setObjectName("workspace");
    center->setMinimumWidth(180);
    auto* layout = new QVBoxLayout(center);
    layout->setContentsMargins(7, 7, 7, 7);
    layout->setSpacing(6);

    auto* connectionCard = card("connectionCard");
    auto* connectionLayout = new QVBoxLayout(connectionCard);
    connectionLayout->setContentsMargins(10, 10, 10, 8);
    connectionLayout->setSpacing(8);
    auto* connectionHeading = new QHBoxLayout;
    connectionHeading->setSpacing(6);
    connectionHeading_=label("Console", "heading");connectionHeading_->setObjectName("connectionHeading");
    connectionHeading->addWidget(connectionHeading_);
    connectionHeading->addStretch();
    connectionStatus_ = label("Checking device", "caption");
    connectionStatus_->setWordWrap(true);
    connectionStatus_->setObjectName("connectionStatus");
    connectionHeading->addWidget(connectionStatus_);
    connectionLayout->addLayout(connectionHeading);
    const auto choiceRow=[&](const char* first,const char* firstId,const char* second,const char* secondId,
                             QPushButton*& firstButton,QPushButton*& secondButton) {
        auto* row=new QHBoxLayout;row->setSpacing(4);auto* group=new QButtonGroup(this);
        firstButton=new QPushButton(first);firstButton->setObjectName(firstId);
        secondButton=new QPushButton(second);secondButton->setObjectName(secondId);
        for(auto* button:{firstButton,secondButton}) {
            button->setCheckable(true);button->setMinimumHeight(32);button->setCursor(Qt::PointingHandCursor);
            group->addButton(button);row->addWidget(button,1);
        }
        firstButton->setChecked(true);connectionLayout->addLayout(row);
    };
    choiceRow("PS5","connectionPs5","Xbox","connectionXbox",ps5Button_,xboxButton_);
    connectionLayout->addWidget(label("Connection method","caption"));
    choiceRow("Titan Two","connectionTitan","Remote Play","connectionRemote",titanButton_,remoteButton_);
    const auto requestSelection=[this](bool xbox,bool remote) {
        // Keep the confirmed selection if the owner rejects a switch during
        // device maintenance. The root stops scripts before applying a choice.
        const bool unchanged=xbox==xboxConsole_ && remote==remotePlay_;
        setConnectionSelection(xboxConsole_,remotePlay_);
        if(!unchanged && !(xbox&&remote) && onConnectionSelectionRequested)
            onConnectionSelectionRequested(xbox,remote);
    };
    connect(ps5Button_,&QPushButton::clicked,this,[this,requestSelection]{requestSelection(false,remotePlay_);});
    connect(xboxButton_,&QPushButton::clicked,this,[requestSelection]{requestSelection(true,false);});
    connect(titanButton_,&QPushButton::clicked,this,[this,requestSelection]{requestSelection(xboxConsole_,false);});
    connect(remoteButton_,&QPushButton::clicked,this,[this,requestSelection]{requestSelection(xboxConsole_,true);});
    setupConnection_=new QPushButton("Setup");setupConnection_->setObjectName("chooseConnection");
    connect(setupConnection_,&QPushButton::clicked,this,[this]{if(onConnectionSetupRequested)onConnectionSetupRequested();});
    connectionHelp_=label("PROG to PC · OUTPUT to console", "hint");connectionHelp_->setWordWrap(true);connectionHelp_->setObjectName("connectionHelp");
    deviceIdentity_ = label("USB connection", "caption");
    deviceIdentity_->setObjectName("deviceIdentity");
    deviceIdentity_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    connectionDetail_ = label("Looking for your Titan Two.", "muted");
    connectionDetail_->setObjectName("connectionDetail");
    connectionDetail_->setWordWrap(true);
    connectButton_ = new QPushButton("Connect Titan");
    connectButton_->setMinimumHeight(32);
    connectButton_->setObjectName("connectButton");
    connectButton_->setMinimumWidth(100);
    connectButton_->setEnabled(false);
    connect(connectButton_, &QPushButton::clicked, this, [this] {
        if(sessionActive_) { if(onDisconnectRequested) onDisconnectRequested(); }
        else if(onConnectRequested) onConnectRequested();
    });
    auto* connectionActions=new QHBoxLayout;connectionActions->setSpacing(6);
    connectionActions->addWidget(connectButton_,2);connectionActions->addWidget(setupConnection_,1);
    connectionLayout->addLayout(connectionActions);
    connectionLayout->addWidget(connectionHelp_);
    connectionLayout->addWidget(deviceIdentity_);
    connectionLayout->addWidget(connectionDetail_);
    auto* details = new QPushButton("Connection details");
    details->setObjectName("connectionDetailsButton");
    details->setProperty("role", "quiet");
    details->setCursor(Qt::PointingHandCursor);
    connect(details, &QPushButton::clicked, this, [this] { showDetails(); });
    connectionLayout->addWidget(details, 0, Qt::AlignLeft);
    auto* bridgePanel = new QWidget; bridgePanel->setObjectName("titanConnectionPanel"); bridgePanel->setMinimumWidth(250);
    auto* bridgeLayout = new QVBoxLayout(bridgePanel); bridgeLayout->setContentsMargins(7, 7, 7, 7); bridgeLayout->addWidget(connectionCard);
    bridgeLayout->addStretch();
    bridgeLayout->setSizeConstraint(QLayout::SetMinimumSize);
    auto* bridgeScroll=new QScrollArea;bridgeScroll->setWidgetResizable(true);bridgeScroll->setFrameShape(QFrame::NoFrame);
    bridgeScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);bridgeScroll->setMinimumSize(250,100);bridgeScroll->setWidget(bridgePanel);
    bridgeDock_ = new WorkspaceDock("Connection", "titanBridgeDock", this); bridgeDock_->setWidget(bridgeScroll); addDockWidget(Qt::RightDockWidgetArea, bridgeDock_); panelsMenu_->addAction(bridgeDock_->panelAction());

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
    outputButtons_ = label({}, "caption");
    outputButtons_->setObjectName("controllerOutputButtons");
    outputButtons_->setTextFormat(Qt::PlainText);
    outputButtons_->setWordWrap(true);
    setControllerOutput({});
    inputLayout->addWidget(outputButtons_);
    layout->addWidget(inputCard, 1);
    inputCard->setMaximumHeight(280);
    layout->addStretch();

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
    cvScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff); cvScroll->setMinimumSize(250,240);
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
    // Nest the workspace beside Files before dividing its upper row. This keeps
    // Output beneath scripts, video and Titan while Files and Controller share
    // the left column, with Controller always visible below Files.
    // One outer dock area also lets Qt size all four columns reliably on Windows.
    addDockWidget(Qt::RightDockWidgetArea, filesDock_);
    splitDockWidget(filesDock_, cvDock_, Qt::Horizontal);
    splitDockWidget(cvDock_, detailsDock_, Qt::Vertical);
    splitDockWidget(cvDock_, videoDock_, Qt::Horizontal);
    splitDockWidget(videoDock_, bridgeDock_, Qt::Horizontal);
    splitDockWidget(cvDock_, captureDock_, Qt::Vertical);
    splitDockWidget(bridgeDock_, slotsDock_, Qt::Vertical);
    splitDockWidget(filesDock_, monitorDock_, Qt::Vertical);
    for(auto* dock : {filesDock_, cvDock_, captureDock_, videoDock_, bridgeDock_, slotsDock_, detailsDock_, monitorDock_}) dock->show();
    cvDock_->raise(); slotsDock_->raise(); videoDock_->raise();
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
        panelsMenu_->addAction(resourcesDock_->panelAction());resourcesDock_->show();
    }
    videoDock_->raise();
    defaultDockState_ = saveState(layoutSchema);
    onComputerVisionRequested = [this] { showPanel("computerVisionDock"); showPanel("captureDock"); showPanel("videoDisplayDock"); };
    onTitanSlotsRequested = [this] { showPanel("titanBridgeDock"); showPanel("titanSlotsDock"); };
    restoreLayout();
    titanSlotsVisible_=settings_->value("titanSlotsVisible",!slotsDock_->isHidden()).toBool();
    applyTransportVisibility();
    // Apply default proportions after Qt knows the window size. A schema-6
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
    resizeDocks({filesDock_, cvDock_, videoDock_, bridgeDock_},
                {200, 270, std::max(450, width()-768), 280}, Qt::Horizontal);
    resizeDocks({detailsDock_}, {125}, Qt::Vertical);
    resizeDocks({filesDock_, monitorDock_}, {460, 340}, Qt::Vertical);
    resizeDocks({cvDock_, captureDock_}, {350, 270}, Qt::Vertical);
    resizeDocks({bridgeDock_}, {230}, Qt::Vertical);
    defaultPanelSizingPending_ = false;
}

void MainWindow::resizeEvent(QResizeEvent* event) {
    QMainWindow::resizeEvent(event);
    if(defaultPanelSizingPending_) QTimer::singleShot(0, this, &MainWindow::sizeDefaultPanels);
}

void MainWindow::showPanel(const QString& id) {
    if(remotePlay_&&id=="titanSlotsDock")return;
    if(auto* dock = panel(id)) { dock->show(); dock->raise(); dock->setFocus(); }
}

QMenu* MainWindow::createPopupMenu() {
    auto* menu = new QMenu(this);
    for(auto* dock : {monitorDock_, cvDock_, slotsDock_, detailsDock_, filesDock_, bridgeDock_, videoDock_, captureDock_, datasetDock_, networkDock_, resourcesDock_})
        if(dock&&!(remotePlay_&&dock==slotsDock_)) menu->addAction(dock->panelAction());
    return menu;
}

void MainWindow::setSessionActive(bool active) {
    sessionActive_ = active;
    const auto text = active ? QStringLiteral("Disconnect") :
        remotePlay_ ? QStringLiteral("Connect PS5") : QStringLiteral("Connect Titan");
    if (connectButton_->text() != text) connectButton_->setText(text);
    connectButton_->setEnabled(active || canConnect_);
}
void MainWindow::setRemotePlay(bool remote) {
    setConnectionSelection(remote?false:xboxConsole_,remote);
}
void MainWindow::setConnectionSelection(bool xbox,bool remote) {
    if(xbox)remote=false; // Xbox Remote Play has no implementation.
    if(remote&&!remotePlay_&&slotsDock_)titanSlotsVisible_=!slotsDock_->isHidden();
    const bool restoreTitan=!remote&&remotePlay_;
    xboxConsole_=xbox;remotePlay_=remote;setSessionActive(sessionActive_);
    ps5Button_->setChecked(!xbox);xboxButton_->setChecked(xbox);
    titanButton_->setChecked(!remote);remoteButton_->setChecked(remote);remoteButton_->setEnabled(!xbox);
    remoteButton_->setToolTip(xbox?"Xbox Remote Play is not available yet. Use Titan Two.":"Connect your PS5 directly over the local network.");
    setupConnection_->setToolTip(remote?"Pair your PS5 or manage a saved Remote Play connection.":"View Titan wiring, output protocol and script setup.");
    connectionHelp_->setText(remote?"DualSense USB to PC · PS5 on your local network. Pair once in setup, then reconnect here.":xbox?
        "PROG to PC · OUTPUT to Xbox. Select the Xbox output protocol in Gtuner. Remote Play is currently PS5 only.":
        "PROG to PC · OUTPUT to PS5. Starting a script prepares its receiver in slot 1.");
    if(auto* tree=findChild<QTreeView*>("scriptFiles"))tree->setToolTip(remote?"Double-click a Python script. Apollo uses its Remote Play receiver automatically.":"Starting a supported script connects Titan and prepares its receiver in slot 1.");
    applyTransportVisibility();
    if(restoreTitan&&slotsDock_)slotsDock_->setVisible(titanSlotsVisible_);
    setWindowTitle(remote?"Apollo · PS5 Remote Play preview":"Apollo");
}
void MainWindow::applyTransportVisibility() {
    if(slotsDock_){slotsDock_->panelAction()->setVisible(!remotePlay_);slotsDock_->panelAction()->setEnabled(!remotePlay_);if(remotePlay_)slotsDock_->hide();}
    for(const auto* name:{"openTitanSlots","xboxTitanSetup"})if(auto* action=findChild<QAction*>(name)){action->setVisible(!remotePlay_);action->setEnabled(!remotePlay_);}
}
void MainWindow::setBridgeStatus(const QString& title, const QString& detail, bool connected, bool canConnect) {
    const bool changed = connected != bridgeConnected_;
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
    // Do not overwrite a specific waiting reason on every disconnected tick.
    const bool lostData = !connected && (controllerDataAvailable_ || outputMask_ || !outputSource_.isEmpty());
    if (lostData || (changed && !controllerDataAvailable_)) clearControllerState();
}

void MainWindow::setDeviceIdentity(const QString& identity) {
    deviceIdentity_->setText(identity.isEmpty() ? "USB connection" : identity);
}

void MainWindow::setControllerState(const core::ControllerState& state, const QString& source) {
    if(!state.connected || !core::validState(state)) {
        clearControllerState();
        return;
    }
    // Sequence and time still advance when every visible control is steady.
    const bool unchanged = controllerDataAvailable_ && inputSource_ == source &&
        controllerState_.buttons == state.buttons && controllerState_.sticks == state.sticks &&
        controllerState_.triggers == state.triggers;
    controllerState_ = state;
    if (unchanged) return;
    controllerDataAvailable_ = true;
    inputSource_ = source;
    refreshInputDisplay();
}

void MainWindow::setControllerOutput(const core::ControllerState& state, const QString& source) {
    const auto mask = state.connected && core::validState(state) ? std::optional{state.buttons} : std::nullopt;
    if (mask == outputMask_ && source == outputSource_ && !outputButtons_->text().isEmpty()) return;
    outputMask_ = mask;
    outputSource_ = source;
    const auto buttons = mask ? pressedControllerButtons(state) : QString(unavailable);
    auto text = QStringLiteral("Output buttons  ") + buttons;
    if (!source.isEmpty()) text += QStringLiteral("  ·  ") + source;
    outputButtons_->setText(text);
    outputButtons_->setAccessibleName(text);
}

void MainWindow::clearControllerState(const QString& reason) {
    setControllerOutput({});
    if (!controllerDataAvailable_ && !reason.isEmpty() && inputSource_ == reason) return;
    controllerState_ = {};
    controllerDataAvailable_ = false;
    inputSource_ = reason;
    refreshInputDisplay();
}

void MainWindow::refreshInputDisplay() {
    static const QStringList axisNames = {"Left stick X", "Left stick Y", "Right stick X", "Right stick Y", "Left trigger", "Right trigger"};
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
        footer_->setText(!inputSource_.isEmpty() ? inputSource_ :
            !bridgeConnected_ ? "Waiting for a hardware connection" :
            remotePlay_ ? "PS5 connected. Waiting for controller state." : "Titan connected. Waiting for controller state.");
        return;
    }
    inputStatus_->setText("Live hardware input");
    buttons_->setText("Buttons  " + pressedControllerButtons(controllerState_));
    if(buttons_->accessibleName()!=buttons_->text()) buttons_->setAccessibleName(buttons_->text());
    footer_->setText(inputSource_.isEmpty() ? "Receiving controller reports from Titan Two" : inputSource_);
}

bool MainWindow::diagnosticsVisible() const {
    return diagnostics_->isVisible();
}

void MainWindow::setDiagnostics(const QString& detail) {
    if (lastDiagnostics_ == detail) return;
    lastDiagnostics_ = detail;
    diagnostics_->setPlainText(detail);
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
    if(slotsDock_&&!remotePlay_)titanSlotsVisible_=!slotsDock_->isHidden();
    settings_->setValue("titanSlotsVisible",titanSlotsVisible_);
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
    if(savedSchema != layoutSchema && savedSchema != 2 && savedSchema != 3 && savedSchema != 4 && savedSchema != 5) return;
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
    for(auto* dock : {datasetDock_, networkDock_}) if(dock) dock->hide();
    for(auto* dock : {filesDock_, bridgeDock_, cvDock_, captureDock_, videoDock_, slotsDock_, monitorDock_, detailsDock_, resourcesDock_}) if(dock) dock->show();
    if(cvDock_) cvDock_->raise();
    if(slotsDock_) slotsDock_->raise();
    if(videoDock_) videoDock_->raise();
    applyTransportVisibility();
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
