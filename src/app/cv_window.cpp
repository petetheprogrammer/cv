#include "cv_window.h"
#include "aim_controls.h"
#include "fishing_controls.h"
#include "roblox_panel.h"
#include "swing_controls.h"
#include "value_controls.h"
#include "script_controls_style.h"
#include "cv/python_module.h"

#include <QCloseEvent>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QDialog>
#include <QDockWidget>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonArray>
#include <QPainter>
#include <QLabel>
#include <QLineEdit>
#include <QMimeData>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QScrollArea>
#include <QScreen>
#include <QSpinBox>
#include <QTabWidget>
#include <QUrl>
#include <QVBoxLayout>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <utility>

namespace apollo::app {
// JPEG decoding must not occupy the UI's frame budget. One pending JPEG and
// one decoded image are replaceable; neither side drains a queue of old work.
class CvPreviewDecoder final {
public:
    struct Decoded { QImage image; quint64 capturedMs{}; };
    explicit CvPreviewDecoder(std::function<void()> notify)
        : notify_(std::move(notify)), thread_([this] { run(); }) {}
    ~CvPreviewDecoder() {
        { const std::lock_guard lock(mutex_); stopping_=true; }
        wake_.notify_one(); thread_.join();
    }
    void submit(QByteArray jpeg, quint64 capturedMs) {
        { const std::lock_guard lock(mutex_); pending_=Encoded{std::move(jpeg),capturedMs}; }
        wake_.notify_one();
    }
    std::optional<Decoded> take() {
        const std::lock_guard lock(mutex_);
        auto result=std::move(decoded_); decoded_.reset(); return result;
    }
    void reset() {
        const std::lock_guard lock(mutex_);
        ++generation_; pending_.reset(); decoded_.reset();
    }
private:
    struct Encoded { QByteArray jpeg; quint64 capturedMs{}; };
    void run() {
        std::unique_lock lock(mutex_);
        while (true) {
            wake_.wait(lock,[this] { return stopping_ || pending_.has_value(); });
            if (stopping_) return;
            auto input=std::move(*pending_); pending_.reset(); const auto generation=generation_;
            lock.unlock();
            QImage image;
            if (cv::WorkerHost::monotonicMs()<input.capturedMs+cv::WorkerHost::maximumFrameAgeMs)
                image=QImage::fromData(input.jpeg,"JPEG");
            lock.lock();
            if (!stopping_ && generation==generation_ && !image.isNull() &&
                cv::WorkerHost::monotonicMs()<input.capturedMs+cv::WorkerHost::maximumFrameAgeMs) {
                // One queued GUI wakeup is sufficient until take() drains
                // the slot, even when several newer images replace it.
                const bool wakeUi = !decoded_;
                decoded_=Decoded{std::move(image),input.capturedMs};
                if (wakeUi) notify_();
            }
        }
    }
    std::mutex mutex_;
    std::condition_variable wake_;
    std::optional<Encoded> pending_;
    std::optional<Decoded> decoded_;
    quint64 generation_{};
    bool stopping_{};
    const std::function<void()> notify_;
    std::thread thread_;
};

namespace {
// Only the idle state paints artwork. A live frame uses QLabel's normal pixmap path.
class CapturePreviewLabel final : public QLabel {
public:
    using QLabel::QLabel;

protected:
    void paintEvent(QPaintEvent* event) override {
        if (text().isEmpty()) {
            QLabel::paintEvent(event);
            return;
        }
        static const QPixmap horizon(":/branding/capture-horizon.jpg");
        if (horizon.isNull() || width() < 230 || height() < 120) {
            QLabel::paintEvent(event);
            return;
        }
        QPainter painter(this);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        QSize crop = size();
        crop.scale(horizon.size(), Qt::KeepAspectRatio);
        QRect source(QPoint(), crop);
        source.moveCenter(horizon.rect().center());
        painter.drawPixmap(rect(), horizon, source);

        const int inset = qBound(16, width() / 18, 44);
        const QRect caption = rect().adjusted(inset, 0, -inset, -inset);
        QLinearGradient shade(0, height() * 0.55, 0, height());
        shade.setColorAt(0, Qt::transparent);
        shade.setColorAt(1, QColor(10, 14, 21, 212));
        painter.fillRect(rect(), shade);
        auto captionFont = font();
        captionFont.setPixelSize(width() < 420 ? 14 : 18);
        captionFont.setWeight(QFont::DemiBold);
        painter.setFont(captionFont);
        painter.setPen(QColor("#f9fafb"));
        painter.drawText(caption, Qt::AlignBottom | Qt::AlignLeft | Qt::TextWordWrap, text());
    }
};

QIcon scriptIcon(const QString& file) {
    QPixmap tile(40, 40);
    tile.setDevicePixelRatio(2);
    tile.fill(Qt::transparent);
    QPainter pen(&tile);
    pen.setRenderHint(QPainter::Antialiasing);
    pen.setPen(Qt::NoPen);
    pen.setBrush(QColor("#243947"));
    pen.drawRoundedRect(QRectF(0, 0, 20, 20), 5, 5);
    pen.setBrush(Qt::NoBrush);
    pen.setPen(QPen(QColor("#a8d9f5"), 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    if (file == "aim_engine.py") {
        pen.drawEllipse(QPointF(10, 10), 5, 5);
        pen.drawLine(10, 3, 10, 7);
        pen.drawLine(10, 13, 10, 17);
        pen.drawLine(3, 10, 7, 10);
        pen.drawLine(13, 10, 17, 10);
    } else if (file == "green_meter.py") {
        const QRectF ball(4, 4, 12, 12);
        pen.drawEllipse(ball);
        pen.drawLine(4, 10, 16, 10);
        pen.drawLine(10, 4, 10, 16);
        pen.drawArc(QRectF(-2, 4, 10, 12), -65 * 16, 130 * 16);
        pen.drawArc(QRectF(12, 4, 10, 12), 115 * 16, 130 * 16);
    } else if (file == "roblox") {
        pen.drawEllipse(QPointF(10, 10), 6, 6);
        pen.drawLine(8, 8, 12, 12);
        pen.drawLine(8, 12, 12, 8);
    } else if (file == "mlb_auto_swing.py") {
        pen.drawEllipse(QPointF(10, 10), 6, 6);
        pen.drawArc(QRectF(-2, 4, 10, 12), -60 * 16, 120 * 16);
        pen.drawArc(QRectF(12, 4, 10, 12), 120 * 16, 120 * 16);
    }
    pen.end();
    return QIcon(tile);
}

QString scriptControlsTitle(const QString& path) {
    const auto file = cv::pythonSourceName(path).toLower();
    const QString name = file == "aim_engine.py" ? "Aim Engine" :
        file == "green_meter.py" ? "Auto Green" :
        file == "minecraft_fishing.py" ? "Auto Fishing" :
        file == "mlb_auto_swing.py" ? "Auto Swing" : QFileInfo(path).completeBaseName();
    return name.isEmpty() ? QString("Script controls") : name + " - Controls";
}

bool scriptDrop(const QMimeData* mime, QString& path) {
    const auto urls = mime->urls();
    if (urls.size() != 1 || !urls.front().isLocalFile()) return false;
    path = urls.front().toLocalFile();
    return cv::pythonModuleFile(path);
}
}

CvWindow::CvWindow(QString dataDirectory, QWidget* parent, std::function<cv::CaptureDevices()> sourceDiscovery,
                   std::function<cv::WorkerConfig()> captureRuntime)
    : QWidget(parent), host_(this), sourceDiscovery_(std::move(sourceDiscovery)), captureRuntime_(std::move(captureRuntime)) {
    setWindowTitle("Computer vision");
    setObjectName("cvWindow");
    setAttribute(Qt::WA_DeleteOnClose, false);
    setAcceptDrops(true);
    setMinimumSize(225, 240);
    QDir().mkpath(dataDirectory);
    settings_ = std::make_unique<QSettings>(QDir(dataDirectory).filePath("cv.ini"), QSettings::IniFormat);
    const QString panelStyle = R"(
        QWidget { color: #edf1f4; font-family: 'Segoe UI'; font-size: 12px; }
        QLabel { background: transparent; border: none; }
        QWidget#cvPreviewViewport { background: #172b38; }
        QWidget#cvVideoPanel { background: #11161b; }
        QLabel#cvMetrics, QLabel#cvSwingOutputStatus { color: #e0e4ea; }
        QLabel#cvPreview { background: #172b38; border: none; color: #c3d6e2; }
        QLabel#cvFeedback, QLabel#cvRuntime { color: #b2bec9; font-size: 11px; }
        QLineEdit, QComboBox, QPlainTextEdit, QSpinBox, QDoubleSpinBox { background: #161c22; border: 1px solid #3a454f; border-radius: 5px; padding: 5px; }
        QComboBox QAbstractItemView { background: #161c22; selection-background-color: #223b4c; }
        QPushButton { background: #303943; padding: 6px 9px; border: 1px solid transparent; border-radius: 6px; }
        QPushButton:hover { background: #223b4c; border-color: #596875; }
        QPushButton[scriptCard="true"] { text-align: left; padding: 7px 8px; background: #303943; border: 1px solid transparent; font-weight: 600; }
        QPushButton[scriptCard="true"]:hover { background: #223b4c; border-color: #596875; }
        QPushButton[scriptCard="true"]:checked { background: #2b465a; border-color: #73a9c9; color: #f9fafb; }
        QPushButton:focus, QPushButton[scriptCard="true"]:focus { border-color: #81c9f3; }
        QPushButton:disabled { color: #8896a2; background: #252b32; }
        QPushButton#cvChooseScript { background: transparent; color: #b2bec9; text-align: left; padding-left: 1px; }
        QPushButton#cvStart, QPushButton#cvStartCapture:enabled { background: #80c8f2; color: #122a37; font-weight: 700; padding: 8px 9px; }
        QPushButton#cvStop:enabled, QPushButton#cvStopCapture:enabled { color: #ffb299; background: #412b28; border-color: #955b4b; }
        QPushButton#cvStart:disabled { background: #252b32; color: #8b98a4; }
        QGroupBox { border: 1px solid #3a454f; border-radius: 3px; margin-top: 8px; padding-top: 8px; }
        QGroupBox::title { subcontrol-origin: margin; left: 8px; }
        QLabel[role="hint"] { color: #b2bec9; font-size: 11px; }
        QDialog, QTabWidget::pane { background: #191e24; }
        QTabWidget::pane { border: 1px solid #3a454f; border-radius: 4px; }
        QTabBar::tab { background: #191e24; padding: 7px 12px; border: none; }
        QTabBar::tab:selected { background: #20262d; border-bottom: 2px solid #81c9f3; }
        QSlider::groove:horizontal { height: 4px; background: #3a454f; border-radius: 2px; }
        QSlider::sub-page:horizontal { background: #81c9f3; border-radius: 2px; }
        QSlider::handle:horizontal { width: 16px; margin: -6px 0; background: #81c9f3; border-radius: 8px; }
        QToolButton { color: #81c9f3; border: none; padding: 5px 0; }
    )";
    setStyleSheet(panelStyle);
    auto* layout = new QVBoxLayout(this); layout->setContentsMargins(10, 10, 10, 10); layout->setSpacing(8);

    robloxPanel_ = new RobloxPanel(*settings_, this);
    const QList<QPair<QString,QString>> builtIns{
        {"Aim Engine","aim_engine.py"}, {"Auto Green","green_meter.py"}, {"Roblox","roblox"},
        {"Auto Swing","mlb_auto_swing.py"}};
    auto* scriptGrid = new QGridLayout; scriptGrid->setSpacing(6);
    for(int index=0; index<builtIns.size(); ++index) {
        const auto& [title,file]=builtIns.at(index);
        auto* button=new QPushButton(title);
        button->setProperty("scriptCard",true);
        button->setIcon(scriptIcon(file));
        button->setIconSize(QSize(18, 18));
        button->setMinimumHeight(34);
        scriptGrid->addWidget(button, index / 2, index % 2);
        if (file == "roblox") {
            button->setObjectName("cvRobloxAction");
            button->setToolTip("Open the Roblox Auto X Clicker.");
            connect(button, &QPushButton::clicked, robloxPanel_, [this] {
                if (robloxPanel_->isMinimized()) robloxPanel_->showNormal();
                else robloxPanel_->show();
                robloxPanel_->raise();
                robloxPanel_->activateWindow();
            });
            continue;
        }
        button->setObjectName("cvScript_"+QFileInfo(file).baseName());
        button->setProperty("scriptFile",file);
        button->setCheckable(true);
        button->setToolTip(file=="mlb_auto_swing.py"?"Open your licensed MLB settings. Requires sign-in, a valid key and this PC's registration.":
            "Equip "+title+". Capture stays live; controller output stays off until you enable it.");
        builtInScripts_.append(button);
        connect(button,&QPushButton::clicked,this,[this,file] {
            // This catalog action identifies a paid product, not an editable
            // filename. Opening its menu does not equip or start Python.
            if(file=="mlb_auto_swing.py"){requestSwingMenu();return;}
            const auto path=findResource("scripts/cv/"+file,"scripts/cv/"+file);
            if(path.isEmpty()) { localError_="This script is not installed. Reinstall the Apollo script bundle."; refreshStatus(); return; }
            selectScript(path); refreshStatus();
        });
    }
    layout->addLayout(scriptGrid);
    script_ = new QLineEdit; script_->setObjectName("cvScriptPath"); script_->setPlaceholderText("Choose or drop a .py script"); script_->setReadOnly(true);
    script_->setParent(this); script_->hide();
    choose_ = new QPushButton("Custom script..."); choose_->setObjectName("cvChooseScript");
    choose_->setToolTip("Choose your own Python script, or drop a .py file onto this panel."); layout->addWidget(choose_);
    selectedScript_=new QLabel; selectedScript_->setObjectName("cvSelectedScript"); selectedScript_->setWordWrap(true);
    selectedScript_->setProperty("role","hint"); layout->addWidget(selectedScript_);
    auto* controls = new QHBoxLayout;
    start_ = new QPushButton("Start vision"); start_->setObjectName("cvStart");
    stop_ = new QPushButton("Stop vision"); stop_->setObjectName("cvStop"); stop_->setEnabled(false);
    controls->addWidget(start_, 1); controls->addWidget(stop_); layout->addLayout(controls);
    const auto addStartupProgress=[this](QVBoxLayout* target,const QString& name) {
        auto* panel=new QWidget;panel->setObjectName(name);
        auto* contents=new QVBoxLayout(panel);contents->setContentsMargins(0,4,0,4);contents->setSpacing(6);
        auto* message=new QLabel;message->setObjectName("startupProgressMessage");message->setWordWrap(true);
        message->setTextFormat(Qt::PlainText);contents->addWidget(message);
        auto* bar=new QProgressBar;bar->setObjectName("startupProgressBar");bar->setRange(0,0);
        bar->setTextVisible(false);bar->setFixedHeight(6);bar->setAccessibleName("Script startup in progress");
        bar->setStyleSheet("QProgressBar { border: 0; border-radius: 3px; background: #252b32; } QProgressBar::chunk { background: #81c9f3; border-radius: 3px; }");
        contents->addWidget(bar);
        auto* cancel=new QPushButton("Cancel startup");cancel->setObjectName("cancelStartup");cancel->setAutoDefault(false);
        connect(cancel,&QPushButton::clicked,stop_,&QPushButton::click);contents->addWidget(cancel,0,Qt::AlignLeft);
        target->addWidget(panel);panel->hide();startupPanels_.append(panel);
    };
    addStartupProgress(layout,"cvStartupProgress");
    titanStartupNote_=new QLabel("Start connects Titan and equips slot 1. Its contents are replaced if a different receiver is needed.");
    titanStartupNote_->setObjectName("titanStartupNote");titanStartupNote_->setWordWrap(true);titanStartupNote_->setProperty("role","hint");layout->addWidget(titanStartupNote_);
    auto* settingsButton=new QPushButton("Open controls"); settingsButton->setObjectName("cvSettingsToggle"); layout->addWidget(settingsButton);
    settingsButton->setToolTip("Open this script's controls. They also open automatically when you start vision.");
    settingsDialog_=new QDialog(this); settingsDialog_->setObjectName("cvScriptSettingsWindow");
    settingsDialog_->setWindowTitle("Script controls"); settingsDialog_->setModal(false);
    settingsDialog_->setStyleSheet(scriptControlsStyle()); settingsDialog_->setMinimumSize(440,400);
    const auto available=settingsDialog_->screen()->availableGeometry().size();
    settingsDialog_->resize(qMin(520,available.width()-60),qMin(680,available.height()-80));
    auto* dialogLayout=new QVBoxLayout(settingsDialog_); dialogLayout->setContentsMargins(18,16,18,16); dialogLayout->setSpacing(14);
    addStartupProgress(dialogLayout,"settingsStartupProgress");
    auto* tabs=new QTabWidget; tabs->setObjectName("cvSettingsTabs"); dialogLayout->addWidget(tabs,1);
    auto* tuningContent=new QWidget; auto* tuningLayout=new QVBoxLayout(tuningContent); tuningLayout->setContentsMargins(16,18,16,16); tuningLayout->setSpacing(16);
    meterControls_ = new QWidget; meterControls_->setObjectName("cvMeterControls");
    auto* meterLayout = new QVBoxLayout(meterControls_); meterLayout->setContentsMargins(0, 0, 0, 0); meterLayout->setSpacing(16);
    meterLayout->addWidget(scriptHeading("TIMING", "Auto Green", "Tune the release to your shot meter. Changes apply to the next shot."));
    auto* processingGroup=new QGroupBox("Detection");auto* processingLayout=new QVBoxLayout(processingGroup);processingLayout->setSpacing(10);meterLayout->addWidget(processingGroup);
    auto* processingRow = new QHBoxLayout;
    auto* targetRow=new QHBoxLayout;
    meterTarget_=new ValueComboBox;meterTarget_->setObjectName("cvMeterTarget");meterTarget_->setAccessibleName("Meter detection style");
    meterTarget_->addItem("Outlined bar","bar_top");meterTarget_->addItem("Visible green zone","green_cap");meterTarget_->addItem("Green entry (legacy)","green_entry");
    meterTarget_->setToolTip("Visible green zone requires the green cap and bright white fill. Stop vision before changing detection style.");
    targetRow->addWidget(new QLabel("Meter style"));targetRow->addStretch();targetRow->addWidget(meterTarget_);processingLayout->addLayout(targetRow);
    meterBackend_ = new ValueComboBox; meterBackend_->setObjectName("cvMeterBackend");
    meterBackend_->setAccessibleName("Meter processing");
    meterBackend_->addItem("Auto (recommended)", "auto");
    meterBackend_->addItem("CPU", "cpu"); meterBackend_->addItem("CUDA", "cuda");
    meterBackend_->setPlaceholderText("Choose processing");
    processingRow->addWidget(new QLabel("Processing")); processingRow->addStretch(); processingRow->addWidget(meterBackend_);
    processingLayout->addLayout(processingRow);
    auto* processingHint = new QLabel("CUDA can speed up full-frame search; small tracking regions may stay on CPU. Stop vision to change processing. See the Script log in Advanced for the backend in use.");
    processingHint->setWordWrap(true); processingHint->setProperty("role", "hint"); processingLayout->addWidget(processingHint);
    auto* timingGroup=new QGroupBox("Release timing");auto* timingLayout=new QVBoxLayout(timingGroup);timingLayout->setSpacing(10);meterLayout->addWidget(timingGroup);
    auto* timingRow = new QHBoxLayout;
    auto* releaseRow=new QHBoxLayout;
    meterReleasePercent_=new ValueSpinBox;meterReleasePercent_->setObjectName("cvMeterReleasePercent");
    meterReleasePercent_->setRange(10,100);meterReleasePercent_->setSuffix("%");meterReleasePercent_->setKeyboardTracking(false);
    meterReleasePercent_->setValue(settings_->value("meterReleasePercent",100).toInt());
    meterReleasePercent_->setAccessibleName("Meter release point percent");
    meterReleasePercent_->setToolTip("100% targets the top. Lower values target earlier fill. Calibrate for your jump shot and capture setup; changes apply to the next shot.");
    releaseRow->addWidget(new QLabel("Release point"));releaseRow->addStretch();releaseRow->addWidget(meterReleasePercent_);timingLayout->addLayout(releaseRow);
    meterDelay_ = new ValueSpinBox; meterDelay_->setObjectName("cvMeterDelay");
    meterDelay_->setRange(-350, 250); meterDelay_->setSuffix(" ms"); meterDelay_->setKeyboardTracking(false);
    meterDelay_->setValue(settings_->value("meterDelayMs", 0).toInt()); meterDelay_->setMaximumWidth(115);
    meterDelay_->setAccessibleName("Shot release timing offset");
    meterDelay_->setToolTip("Negative earlier; positive later. Changes apply to the next shot.");
    timingRow->addWidget(new QLabel("Timing")); timingRow->addStretch(); timingRow->addWidget(meterDelay_); timingLayout->addLayout(timingRow);
    auto* meterSlider=new ValueSlider(Qt::Horizontal); meterSlider->setObjectName("cvMeterDelaySlider");
    meterSlider->setRange(meterDelay_->minimum(),meterDelay_->maximum()); meterSlider->setValue(meterDelay_->value());
    meterSlider->setAccessibleName("Shot release timing offset"); meterSlider->setMinimumHeight(26);timingLayout->addWidget(meterSlider);
    connect(meterSlider,&QSlider::valueChanged,meterDelay_,&QSpinBox::setValue);
    connect(meterDelay_,&QSpinBox::valueChanged,meterSlider,&QSlider::setValue);
    auto* meterHint=new QLabel("Negative releases earlier; positive releases later. Changes apply to the next shot.");
    meterHint->setWordWrap(true); meterHint->setProperty("role","hint"); timingLayout->addWidget(meterHint);
    feedbackEnabled_ = new QCheckBox("Auto-release Square / X"); feedbackEnabled_->setObjectName("cvTitanFeedbackEnabled");
    feedbackEnabled_->setProperty("role","output");
    feedbackEnabled_->setChecked(false); feedbackEnabled_->setEnabled(false);
    meterLayout->addWidget(feedbackEnabled_); tuningLayout->addWidget(meterControls_);
    aimControls_=new AimControls(*settings_);
    tuningLayout->addWidget(aimControls_);
    fishingControls_=new FishingControls(*settings_);
    tuningLayout->addWidget(fishingControls_);
    fishingControls_->onSettingsChanged=[this]{applyLiveFishingSettings();};
    swingControls_=new SwingControls(*settings_);
    swingSettingsDialog_=new QDialog(this);
    swingSettingsDialog_->setObjectName("cvSwingSettingsWindow");
    swingSettingsDialog_->setWindowTitle("Apollo | MLB Auto Swing");
    swingSettingsDialog_->setModal(false);swingSettingsDialog_->resize(810,590);
    swingSettingsDialog_->setMinimumSize(660,440);
    swingSettingsDialog_->setStyleSheet(scriptControlsStyle());
    auto* swingLayout=new QVBoxLayout(swingSettingsDialog_);
    swingLayout->setContentsMargins(18,18,18,16);swingLayout->setSpacing(14);
    auto* swingHeading=new QLabel("MLB THE SHOW");swingHeading->setProperty("role","eyebrow");
    swingLayout->addWidget(swingHeading);
    auto* swingTitle=new QLabel("Auto Swing");swingTitle->setProperty("role","heading");swingLayout->addWidget(swingTitle);
    auto* accessNote=new QLabel("Start MLB vision, check the live detection and your saved timing, then enable Auto Swing when ready.");
    accessNote->setObjectName("swingMenuAccessStatus");accessNote->setWordWrap(true);accessNote->setProperty("role","hint");
    swingModeTabs_=new QTabWidget(swingSettingsDialog_);swingModeTabs_->setObjectName("swingModeTabs");
    auto* batting=new QWidget;auto* battingLayout=new QVBoxLayout(batting);battingLayout->setContentsMargins(0,8,0,0);
    battingLayout->addWidget(accessNote);
    addStartupProgress(battingLayout,"swingStartupProgress");
    battingLayout->addWidget(swingControls_,1);
    swingModeTabs_->addTab(batting,"Batting");swingLayout->addWidget(swingModeTabs_,1);
    connect(swingModeTabs_,&QTabWidget::currentChanged,this,[this](int index){if(onPitchingMode_)onPitchingMode_(index==1 && swingSettingsDialog_->isVisible());});
    auto* swingDone=new QPushButton("Done");swingDone->setObjectName("swingMenuDone");
    swingDone->setAutoDefault(false);auto* swingFooter=new QHBoxLayout;
    auto* startMlb=new QPushButton("Start MLB vision");startMlb->setObjectName("swingStartVision");startMlb->setAutoDefault(false);
    connect(startMlb,&QPushButton::clicked,this,&CvWindow::startSwingVision);
    swingFooter->addWidget(startMlb);swingFooter->addStretch();battingLayout->addLayout(swingFooter);swingLayout->addWidget(swingDone,0,Qt::AlignRight);
    connect(swingDone,&QPushButton::clicked,swingSettingsDialog_,&QDialog::close);
    connect(swingSettingsDialog_,&QDialog::finished,this,[this]{
        settings_->setValue("swingMenuGeometry",swingSettingsDialog_->saveGeometry());
        swingModeTabs_->setCurrentIndex(0);if(onPitchingMode_)onPitchingMode_(false);
    });
    swingSettingsDialog_->restoreGeometry(settings_->value("swingMenuGeometry").toByteArray());
    swingControls_->onSettingsChanged=[this]{applyLiveSwingSettings(); updatePreview();};
    genericSettingsNote_=new QLabel("This script has no custom tuning controls. Use the Advanced tab for its JSON settings.");
    genericSettingsNote_->setWordWrap(true); tuningLayout->addWidget(genericSettingsNote_); tuningLayout->addStretch();
    aimScroll_=new QScrollArea; aimScroll_->setObjectName("aimSettingsArea");
    aimScroll_->setWidget(tuningContent); aimScroll_->setWidgetResizable(true); aimScroll_->setFrameShape(QFrame::NoFrame);
    aimScroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff); tabs->addTab(aimScroll_,"Controls");
    aimSettingsTimer_.setSingleShot(true); aimSettingsTimer_.setInterval(60);
    connect(&aimSettingsTimer_,&QTimer::timeout,this,&CvWindow::applyLiveAimSettings);
    aimControls_->onSettingsChanged=[this] {
        if(!isAimScript() || !host_.status().visionRunning || host_.status().visionPending || host_.state()!=cv::WorkerState::Running || closing_) return;
        aimSettingsTimer_.start();
    };
    status_ = new QLabel; status_->setObjectName("cvStatus"); status_->setWordWrap(true); layout->addWidget(status_);
    feedback_ = new QLabel; feedback_->setObjectName("cvFeedback"); feedback_->setWordWrap(true); layout->addWidget(feedback_);
    advanced_ = new QGroupBox("Raw script settings");
    advancedScroll_ = new QScrollArea; advancedScroll_->setObjectName("cvSettingsArea");
    advancedScroll_->setWidget(advanced_); advancedScroll_->setWidgetResizable(true); advancedScroll_->setFrameShape(QFrame::NoFrame);
    advancedScroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff); tabs->addTab(advancedScroll_,"Advanced");
    auto* settingsLayout = new QVBoxLayout(advanced_);
    runtime_ = new QLabel("Python 3.11+ | Apollo API"); runtime_->setObjectName("cvRuntime"); runtime_->setWordWrap(true); settingsLayout->addWidget(runtime_);
    auto* rawHint=new QLabel("JSON settings apply when vision starts. Stop vision before editing them."); rawHint->setWordWrap(true); settingsLayout->addWidget(rawHint);
    scriptSettings_ = new QPlainTextEdit; scriptSettings_->setObjectName("cvScriptSettings"); scriptSettings_->setPlaceholderText("Script settings as a JSON object, for example {}.");
    scriptSettings_->setPlainText(settings_->value("scriptSettings", "{}").toString()); scriptSettings_->setMinimumHeight(160); settingsLayout->addWidget(scriptSettings_);
    auto* note = new QLabel("Only start local scripts you trust. Scripts can access your files and network."); note->setWordWrap(true); settingsLayout->addWidget(note);
    auto* examples = new QPushButton("Open examples"); settingsLayout->addWidget(examples);
    settingsLayout->addWidget(new QLabel("Script log"));
    diagnostics_ = new QPlainTextEdit; diagnostics_->setObjectName("cvDiagnostics"); diagnostics_->setReadOnly(true); diagnostics_->setMinimumHeight(120); diagnostics_->document()->setMaximumBlockCount(40); settingsLayout->addWidget(diagnostics_);
    auto* liveHint=new QLabel("Tuning applies automatically. Stop vision to change the model or raw settings."); liveHint->setWordWrap(true); liveHint->setProperty("role","hint"); dialogLayout->addWidget(liveHint);
    auto* dialogButtons=new QHBoxLayout;
    settingsStart_=new QPushButton("Start vision"); settingsStart_->setObjectName("cvSettingsStart");
    settingsStop_=new QPushButton("Stop vision"); settingsStop_->setObjectName("cvSettingsStop");
    auto* done=new QPushButton("Done"); done->setObjectName("cvSettingsDone");
    for (auto* button:{settingsStart_,settingsStop_,done}) button->setAutoDefault(false);
    dialogButtons->addWidget(settingsStart_); dialogButtons->addWidget(settingsStop_); dialogButtons->addStretch(); dialogButtons->addWidget(done); dialogLayout->addLayout(dialogButtons);
    connect(settingsStart_,&QPushButton::clicked,start_,&QPushButton::click);
    connect(settingsStop_,&QPushButton::clicked,stop_,&QPushButton::click);
    connect(done,&QPushButton::clicked,settingsDialog_,&QDialog::close);
    // The compact window gets a fresh default once; later user resizing persists.
    connect(settingsDialog_,&QDialog::finished,this,[this] {
        settings_->setValue("scriptSettingsGeometry",settingsDialog_->saveGeometry());
        settings_->setValue("scriptControlsLayoutVersion",1);
    });
    if(settings_->value("scriptControlsLayoutVersion").toInt() == 1)
        settingsDialog_->restoreGeometry(settings_->value("scriptSettingsGeometry").toByteArray());
    connect(settingsButton,&QPushButton::clicked,this,[this] {
        showScriptSettings();
    });
    for (auto* button:settingsDialog_->findChildren<QPushButton*>()) button->setAutoDefault(false);
    layout->addStretch(1);

    capturePanel_ = new QWidget(this); capturePanel_->setObjectName("cvCapturePanel"); capturePanel_->setMinimumWidth(225); capturePanel_->setStyleSheet(panelStyle);
    auto* captureLayout = new QVBoxLayout(capturePanel_); captureLayout->setContentsMargins(10, 10, 10, 10); captureLayout->setSpacing(8);
    auto* sourceHeading=new QHBoxLayout; sourceHeading->addWidget(new QLabel("Capture source")); sourceHeading->addStretch();
    refresh_ = new QPushButton("Refresh"); refresh_->setObjectName("cvRefreshSources"); refresh_->setToolTip("Find capture sources");
    sourceHeading->addWidget(refresh_); captureLayout->addLayout(sourceHeading);
    sources_ = new ValueComboBox; sources_->setObjectName("cvCaptureSource"); sources_->setMinimumContentsLength(8); sources_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon); sources_->setAccessibleName("Capture source");
    captureLayout->addWidget(sources_);
    auto* modeRow=new QHBoxLayout; auto* resolutionColumn=new QVBoxLayout; auto* fpsColumn=new QVBoxLayout;
    resolutionColumn->addWidget(new QLabel("Resolution")); fpsColumn->addWidget(new QLabel("Frame rate"));
    resolution_ = new ValueComboBox; resolution_->setObjectName("cvResolution");
    resolution_->addItem("1080p",QSize(1920,1080));
    resolution_->addItem("720p",QSize(1280,720));
    resolution_->addItem("480p",QSize(640,480));
    const QSize savedSize(settings_->value("width",1920).toInt(),settings_->value("height",1080).toInt());
    const auto savedResolution=resolution_->findData(savedSize);
    resolution_->setCurrentIndex(savedResolution>=0?savedResolution:0);
    resolution_->setAccessibleName("Capture resolution"); resolution_->setMinimumHeight(30);
    resolution_->setToolTip("Lower resolutions reduce frame size and detail. 480p uses a 4:3 frame. Changing this briefly reopens capture automatically.");
    resolutionColumn->addWidget(resolution_);
    fps_ = new ValueComboBox; fps_->setObjectName("cvFps"); fps_->setMinimumHeight(30);
    for(const int rate:{15,30,60,120}) fps_->addItem(QString("%1 FPS").arg(rate),rate);
    const auto savedFps=fps_->findData(settings_->value("fps",60).toInt());
    fps_->setCurrentIndex(savedFps>=0?savedFps:fps_->findData(60));
    fps_->setToolTip("Requested capture and preview rate. Available rates depend on the card and source. Changing this briefly reopens capture automatically.");
    fpsColumn->addWidget(fps_); modeRow->addLayout(resolutionColumn,1); modeRow->addLayout(fpsColumn,1); captureLayout->addLayout(modeRow);
    fps_->setAccessibleName("Capture frame rate");
    captureModeTimer_.setSingleShot(true); captureModeTimer_.setInterval(300);
    connect(resolution_,&QComboBox::currentIndexChanged,this,&CvWindow::changeCaptureMode);
    connect(fps_,&QComboBox::currentIndexChanged,this,&CvWindow::changeCaptureMode);
    connect(&captureModeTimer_,&QTimer::timeout,this,&CvWindow::advanceCaptureRestart);
    startCapture_ = new QPushButton("Start capture"); startCapture_->setObjectName("cvStartCapture");
    stopCapture_ = new QPushButton("Stop capture"); stopCapture_->setObjectName("cvStopCapture");
    auto* captureButtons=new QHBoxLayout; captureButtons->addWidget(startCapture_,1); captureButtons->addWidget(stopCapture_); captureLayout->addLayout(captureButtons);
    captureLayout->addStretch(1);
    layout->addWidget(capturePanel_);

    videoPanel_ = new QWidget(this); videoPanel_->setObjectName("cvVideoPanel"); videoPanel_->setMinimumSize(280, 185); videoPanel_->setStyleSheet(panelStyle);
    auto* videoLayout = new QVBoxLayout(videoPanel_); videoLayout->setContentsMargins(0, 0, 0, 0); videoLayout->setSpacing(4);
    swingOutputBar_ = new QWidget; swingOutputBar_->setObjectName("cvSwingOutputBar");
    auto* swingOutputLayout = new QHBoxLayout(swingOutputBar_); swingOutputLayout->setContentsMargins(8,4,8,4);
    swingOutputStatus_ = new QLabel; swingOutputStatus_->setObjectName("cvSwingOutputStatus");
    swingOutputStatus_->setTextFormat(Qt::PlainText); swingOutputStatus_->setWordWrap(true);
    swingOutputToggle_ = new QPushButton; swingOutputToggle_->setObjectName("cvSwingOutputToggle");
    swingOutputToggle_->setToolTip("Enable or stop automatic swing and PCI output. Controller shortcut: hold R2 / RT and press D-pad Left; release D-pad Left before toggling again. Ball detection continues.");
    swingOutputLayout->addWidget(swingOutputStatus_,1); swingOutputLayout->addWidget(swingOutputToggle_);
    videoLayout->addWidget(swingOutputBar_);
    connect(swingOutputToggle_, &QPushButton::clicked, this, [this] {
        swingControls_->setOutputEnabled(!swingControls_->enabled());
        refreshStatus();
    });
    previewViewport_=new QWidget; previewViewport_->setObjectName("cvPreviewViewport");
    previewViewport_->setMinimumSize(240,135); previewViewport_->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);
    previewViewport_->installEventFilter(this); videoLayout->addWidget(previewViewport_,1);
    preview_ = new CapturePreviewLabel("Choose a source and click Start capture.",previewViewport_); preview_->setObjectName("cvPreview"); preview_->setAlignment(Qt::AlignCenter);
    preview_->setMinimumSize(1,1); preview_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored); preview_->setWordWrap(true);
    auto* previewToolbar=new QHBoxLayout; previewToolbar->setContentsMargins(8,2,8,5);
    metrics_ = new QLabel; metrics_->setObjectName("cvMetrics"); metrics_->setWordWrap(true); previewToolbar->addWidget(metrics_,1);
    previewMode_=new ValueComboBox; previewMode_->setObjectName("cvPreviewMode"); previewMode_->setAccessibleName("Preview sizing");
    previewMode_->addItem("Fit",false); previewMode_->addItem("Fill",true);
    previewMode_->setCurrentIndex(settings_->value("previewFill",false).toBool()?1:0);
    previewMode_->setToolTip("Fit shows the entire frame. Fill crops only the displayed edges; detection still uses the complete capture frame.");
    previewToolbar->addWidget(previewMode_); videoLayout->addLayout(previewToolbar);
    connect(previewMode_,&QComboBox::currentIndexChanged,this,[this] {
        settings_->setValue("previewFill",previewMode_->currentData().toBool()); settings_->sync(); updatePreview();
    });
    metrics_->setToolTip("FPS target is the requested capture setting, not a measured display rate. Processing measures the Python callback and result validation. It excludes capture, preview encoding and display. Result age starts when the capture driver returns a frame; it is not HDMI or console latency.");
    layout->addWidget(videoPanel_, 1);
    const auto savedScript=settings_->value("scriptPath").toString();
    const auto resolvedScript=cv::pythonModulePath(savedScript);
    script_->setText(resolvedScript.isEmpty()?savedScript:resolvedScript);
    script_->setToolTip(script_->text());
    requestedDevicePath_ = settings_->value("devicePath").toString(); requestedDeviceName_ = settings_->value("deviceName").toString();
    requestedDeviceIndex_ = settings_->value("deviceIndex", -1).toInt();
    connect(choose_, &QPushButton::clicked, this, [this] {
        const auto path = QFileDialog::getOpenFileName(this, "Choose Apollo Python script", script_->text(), "Apollo Python scripts (*.py)");
        if (!path.isEmpty()) selectScript(path);
    });
    connect(refresh_, &QPushButton::clicked, this, [this] { refreshSources(); });
    connect(startCapture_, &QPushButton::clicked, this, [this] { refreshSources(true); });
    connect(stopCapture_, &QPushButton::clicked, this, [this] {
        cancelVisionStart();
        pendingScript_.clear(); pendingModel_.clear(); resumeVisionAfterScript_=false; cancelCaptureRestart(); startAfterDiscovery_ = false;
        aimControls_->disarm(); fishingControls_->disarm(); swingControls_->disarm(); feedbackEnabled_->setChecked(false); host_.stop(); refreshStatus();
    });
    connect(start_, &QPushButton::clicked, this, [this] {
        showScriptSettings(true);
        requestVisionStart(script_->text());
    });
    connect(stop_, &QPushButton::clicked, this, [this] {
        cancelVisionStart();
        resumeVisionAfterCapture_=false;
        pendingScript_.clear(); pendingModel_.clear(); resumeVisionAfterScript_=false;
        aimControls_->disarm(); fishingControls_->disarm(); swingControls_->disarm(); feedbackEnabled_->setChecked(false);
        if(host_.status().visionPending) {
            // An unload is already the requested end state. A pending load
            // cannot accept another vision command, so stop its worker instead.
            if(!host_.configuration().scriptPath.isEmpty())host_.stop();
        } else host_.setVision({});
    });
    meterSettingsTimer_.setSingleShot(true); meterSettingsTimer_.setInterval(100);
    connect(&meterSettingsTimer_, &QTimer::timeout, this, &CvWindow::applyLiveMeterSettings);
    connect(meterDelay_, qOverload<int>(&QSpinBox::valueChanged), this, [this](int value) {
        settings_->setValue(remotePlay_?"remotePlay/meterDelayMs":"meterDelayMs", value); settings_->sync();
        if (host_.status().visionRunning && !host_.status().visionPending && host_.state()==cv::WorkerState::Running && isMeterScript()) meterSettingsTimer_.start();
    });
    connect(meterReleasePercent_,qOverload<int>(&QSpinBox::valueChanged),this,[this](int value){
        settings_->setValue(remotePlay_?"remotePlay/meterReleasePercent":"meterReleasePercent",value);settings_->sync();
        if(host_.status().visionRunning&&!host_.status().visionPending&&host_.state()==cv::WorkerState::Running&&isMeterScript())meterSettingsTimer_.start();
    });
    connect(scriptSettings_, &QPlainTextEdit::textChanged, this, [this] { syncMeterBackend(); refreshStatus(); });
    connect(meterTarget_,&QComboBox::currentIndexChanged,this,[this](int index){
        const auto status=host_.status();
        if(index<0||!isMeterScript()||!meterTarget_->isEnabled()||status.visionRunning||status.visionPending){syncMeterBackend();return;}
        auto document=QJsonDocument::fromJson(scriptSettings_->toPlainText().trimmed().isEmpty()?QByteArray("{}"):scriptSettings_->toPlainText().toUtf8());
        if(!document.isObject()){syncMeterBackend();return;}
        auto value=document.object();const auto target=meterTarget_->itemData(index).toString();value.insert("target",target);
        if(target=="green_cap"){value.insert("meter_backend","cpu");value.remove("meter_model");}
        scriptSettings_->setPlainText(QString::fromUtf8(QJsonDocument(value).toJson(QJsonDocument::Compact)));
    });
    connect(meterBackend_, &QComboBox::currentIndexChanged, this, [this](int index) {
        const auto status=host_.status();
        if (index<0 || !isMeterScript() || !meterBackend_->isEnabled() || status.visionRunning || status.visionPending) {
            syncMeterBackend(); return;
        }
        const auto text=scriptSettings_->toPlainText().trimmed();
        QJsonParseError error;
        const auto document=QJsonDocument::fromJson((text.isEmpty()?QString("{}"):text).toUtf8(),&error);
        if (error.error!=QJsonParseError::NoError || !document.isObject()) { syncMeterBackend(); return; }
        // Raw settings are the single source of truth; preserve every other key.
        auto value=document.object(); value.insert("meter_backend",meterBackend_->currentData().toString());
        const auto updated=QString::fromUtf8(QJsonDocument(value).toJson(QJsonDocument::Indented)).trimmed();
        scriptSettings_->setPlainText(updated);
        settings_->setValue("scriptSettings",updated); settings_->sync();
    });
    connect(script_, &QLineEdit::textChanged, this, [this] {
        script_->setToolTip(script_->text());
        feedbackEnabled_->setChecked(false); feedbackStatus_.clear(); refreshStatus();
    });
    connect(feedbackEnabled_, &QCheckBox::toggled, this, [this](bool enabled) {
        if (enabled && !titanFeedbackEnabled()) {
            // Disabled/programmatic toggles cannot bypass the live/native gates.
            const QSignalBlocker blocker(feedbackEnabled_);
            feedbackEnabled_->setChecked(false);
            updateFeedbackLabel();
            return;
        }
        feedbackStatus_.clear();
        if (onFeedbackEnabledChanged) onFeedbackEnabledChanged(enabled);
        updateFeedbackLabel();
    });
    connect(examples, &QPushButton::clicked, this, [this] {
        const auto path = findResource("scripts/cv", "scripts/cv");
        if (!path.isEmpty()) QDesktopServices::openUrl(QUrl::fromLocalFile(path));
    });
    previewDecoder_=std::make_unique<CvPreviewDecoder>([this] {
        QMetaObject::invokeMethod(this, &CvWindow::presentPreview, Qt::QueuedConnection);
    });
    host_.onStatusChanged = [this] {
        if(preparingVision_ && host_.state()!=cv::WorkerState::Running)cancelVisionStart();
        if(host_.state()==cv::WorkerState::Fault) cancelCaptureRestart();
        if (host_.state()!=cv::WorkerState::Running && !pitchingPreview_) {
            previewDecoder_->reset(); previewRequestedSequence_=0;
        }
        advanceScriptSwitch(); refreshStatus();
    };
    host_.onFrame = [this](const cv::FrameResult& frame) {
        // Feedback must not wait for JPEG decoding or display scaling.
        if (onFrame && !captureRestartConfig_ && pendingScript_.isEmpty()) onFrame(frame);
        if (host_.state()!=cv::WorkerState::Running || closing_) return;
        if(resumeVisionAfterCapture_ && !captureRestartConfig_) {
            resumeVisionAfterCapture_=false;
            startVision();
        }
        submitPreview(frame);
    };
    visionStartTimer_.setInterval(100);
    connect(&visionStartTimer_, &QTimer::timeout, this, &CvWindow::advanceVisionStart);
    timer_.setInterval(100);
    connect(&timer_, &QTimer::timeout, this, [this] { pollDiscovery(); advanceCaptureRestart(); advanceScriptSwitch(); refreshStatus(); }); timer_.start();
    syncMeterBackend(); refreshStatus(); refreshSources();
}

CvWindow::~CvWindow() {
    host_.onFrame = {}; host_.onStatusChanged = {};
    previewDecoder_.reset();
}

bool CvWindow::eventFilter(QObject* object, QEvent* event) {
    if (object == previewViewport_) {
        if (event->type() == QEvent::Resize) updatePreview();
        if (event->type() == QEvent::Hide && previewDecoder_ && !pitchingPreview_) {
            previewDecoder_->reset();
            previewRequestedSequence_ = 0;
            if (!previewImage_.isNull()) {
                previewImage_ = {};
                previewCapturedMs_ = 0;
                preview_->setText("No live preview.");
            }
        }
        if (event->type() == QEvent::Show && previewDecoder_ && !closing_) {
            if (!pitchingPreview_) submitPreview(host_.latest());
            updatePreview();
        }
    }
    return QWidget::eventFilter(object, event);
}

void CvWindow::followPreviewDock(QDockWidget* dock) {
    host_.setPreviewEnabled(dock->isVisible());
    connect(dock, &QDockWidget::visibilityChanged, &host_, &cv::WorkerHost::setPreviewEnabled);
}

void CvWindow::submitPreview(const cv::FrameResult& frame) {
    if (frame.previewJpeg.isEmpty() || frame.previewSequence == previewRequestedSequence_ ||
        !previewViewport_->isVisible()) return;
    previewRequestedSequence_ = frame.previewSequence;
    previewDecoder_->submit(frame.previewJpeg, frame.previewCapturedMs);
}

void CvWindow::presentPreview() {
    auto decoded = previewDecoder_->take();
    if (!decoded || closing_ || (!pitchingPreview_ && !host_.status().fresh) ||
        cv::WorkerHost::monotonicMs() >= decoded->capturedMs + cv::WorkerHost::maximumFrameAgeMs) return;
    previewImage_ = std::move(decoded->image);
    previewCapturedMs_ = decoded->capturedMs;
    updatePreview();
}

QString CvWindow::findResource(const QString& installed, const QString& source) const {
    const auto deployed = QDir(QCoreApplication::applicationDirPath()).filePath(installed);
    if (QFileInfo::exists(deployed)) return QFileInfo(deployed).absoluteFilePath();
    if(const auto module=cv::pythonModulePath(deployed);!module.isEmpty())return module;
    QDir directory(QCoreApplication::applicationDirPath());
    for (int i = 0; i < 5; ++i) {
        const auto path = directory.filePath(source);
        if (QFileInfo::exists(path)) return QFileInfo(path).absoluteFilePath();
        if(const auto module=cv::pythonModulePath(path);!module.isEmpty())return module;
        if (!directory.cdUp()) break;
    }
    return {};
}

QString CvWindow::findPython() const {
    const auto portable=QCoreApplication::applicationDirPath()+"/python-runtime/python.exe";
    if(QFileInfo::exists(portable))return portable;
    return findResource("python-runtime/Scripts/python.exe", ".deps/ApolloPython/Scripts/python.exe");
}

QString CvWindow::selectedScriptPath() const { return script_->text(); }
QString CvWindow::paidProduct() const {return isSwingScript()?"auto-swing":isAimScript()?"aim-engine":isMeterScript()?"auto-green":QString{};}
void CvWindow::completeProductMenuRequest(const QString& product){if(product==paidProduct())showScriptSettings();}
void CvWindow::lockProductMenu(const QString& product){
    if(product=="auto-swing"){lockSwingMenu();return;}
    if(product!=paidProduct())return;
    settingsDialog_->hide();aimControls_->disarm();feedbackEnabled_->setChecked(false);
}

void CvWindow::selectScript(const QString& path, bool keepSwingMenuOpen) {
    const QFileInfo info(path);
    if (!cv::pythonModuleFile(path)) return;
    swingMenuRequested_=false;
    if(!keepSwingMenuOpen){swingModeTabs_->setCurrentIndex(0);if(onPitchingMode_)onPitchingMode_(false);swingSettingsDialog_->hide();}
    if(pendingScript_.isEmpty() && info.absoluteFilePath()==QFileInfo(script_->text()).absoluteFilePath()) return;
    cancelVisionStart();
    closing_=false;
    pendingModel_.clear(); resumeVisionAfterScript_=false;
    pendingScript_=info.absoluteFilePath(); resumeVisionAfterCapture_=false;
    meterSettingsTimer_.stop(); aimSettingsTimer_.stop();
    aimControls_->disarm(); fishingControls_->disarm(); swingControls_->disarm(); feedbackEnabled_->setChecked(false);
    advanceScriptSwitch(); refreshStatus();
}

void CvWindow::advanceScriptSwitch() {
    if(pendingScript_.isEmpty() || closing_) return;
    const auto status=host_.status();
    if(status.state==cv::WorkerState::Fault) {
        // A failed worker must not trap model/script selection. Clear the
        // failed session and finish the queued selection after it exits;
        // a fault never automatically restarts capture or controller output.
        resumeVisionAfterScript_=false;
        host_.stop();
        return;
    }
    if(status.state==cv::WorkerState::Starting || status.state==cv::WorkerState::Stopping || status.visionPending) return;
    if(status.state==cv::WorkerState::Running && status.visionRunning) {
        if(!host_.setVision({})) {
            pendingScript_.clear(); pendingModel_.clear(); resumeVisionAfterScript_=false;
            localError_="Could not stop the current script. Stop vision and try again.";
        }
        return;
    }
    // A library model change reloads vision after the worker unloads the old
    // script. Normal script selection still waits for Start vision.
    const auto path=std::exchange(pendingScript_,{});
    const auto model=std::exchange(pendingModel_,{});
    const bool resume=std::exchange(resumeVisionAfterScript_,false);
    applyScriptSelection(path);
    if(!model.isEmpty()) {
        if(QFileInfo(script_->text()).absoluteFilePath()!=QFileInfo(path).absoluteFilePath())return;
        // The host has acknowledged unloading. The controller refresh timer
        // may still have the controls marked running until its next tick.
        if(isSwingScript())swingControls_->setAvailability(false,false,{});
        else if(isAimScript())aimControls_->setAvailability(false,false,{});
        const bool selected=isSwingScript()?swingControls_->selectModel(model):isAimScript()&&aimControls_->selectModel(model);
        if(!selected) {localError_="Could not select the new model. Capture is still available; check its export and try again.";return;}
        settings_->sync();
    }
    if(resume&&host_.state()==cv::WorkerState::Running)startVision();
}

void CvWindow::applyScriptSelection(const QString& path) {
    const QFileInfo info(path);
    if(!cv::pythonModuleFile(path)) { localError_="The selected script is no longer available."; return; }
    localError_.clear();
    script_->setText(info.absoluteFilePath()); settings_->setValue("scriptPath", info.absoluteFilePath());
    settings_->sync();
    settingsDialog_->setWindowTitle(scriptControlsTitle(info.absoluteFilePath()));
    settingsDialog_->findChild<QTabWidget*>("cvSettingsTabs")->setCurrentWidget(isAimScript() || isMeterScript() || isFishingScript() || isSwingScript() ? aimScroll_ : advancedScroll_);
    refreshStatus();
}

void CvWindow::refreshSources(bool startAfterDiscovery) {
    if (discovery_.valid() || host_.state() == cv::WorkerState::Running || host_.state() == cv::WorkerState::Starting || host_.state() == cv::WorkerState::Stopping) return;
    closing_ = false;
    if (sources_->currentIndex() >= 0 && sources_->currentData(Qt::UserRole).toInt() >= 0) {
        requestedDevicePath_ = sources_->currentData(Qt::UserRole + 1).toString();
        requestedDeviceName_ = sources_->currentData(Qt::UserRole + 2).toString();
        requestedDeviceIndex_ = sources_->currentData(Qt::UserRole).toInt();
    }
    startAfterDiscovery_ = startAfterDiscovery;
    localError_.clear();
    discovery_ = std::async(std::launch::async, sourceDiscovery_);
    refreshStatus();
}

void CvWindow::pollDiscovery() {
    if (!discovery_.valid() || discovery_.wait_for(std::chrono::milliseconds(0)) != std::future_status::ready) return;
    const auto result = discovery_.get();
    sources_->clear(); int selected = -1;
    for (const auto& device : result.devices) {
        const auto row = sources_->count();
        sources_->addItem(QString("%1 (%2)").arg(device.name).arg(device.index), device.index);
        sources_->setItemData(row, device.devicePath, Qt::UserRole + 1);
        sources_->setItemData(row, device.name, Qt::UserRole + 2);
        if ((!requestedDevicePath_.isEmpty() && device.devicePath == requestedDevicePath_) ||
            (requestedDevicePath_.isEmpty() && device.index == requestedDeviceIndex_ && device.name == requestedDeviceName_)) selected = row;
    }
    if (selected >= 0) sources_->setCurrentIndex(selected);
    if (sources_->count() == 0) sources_->addItem(result.error.isEmpty() ? "No capture sources found" : result.error, -1);
    if (startAfterDiscovery_ && !closing_) {
        startAfterDiscovery_ = false;
        if (selected < 0) { cancelCaptureRestart(); failVisionStart("The selected source changed or was disconnected. Choose a source again."); return; }
        startWorker();
    }
}

cv::WorkerConfig CvWindow::pitchingCaptureRuntime() const {
    cv::WorkerConfig config;config.pythonExecutable=findPython();
    config.workerPath=findResource("python/apollo_cv/pitch_preview.py","python/apollo_cv/pitch_preview.py");
    const auto size=resolution_->currentData().toSize();config.width=size.width();config.height=size.height();
    config.fps=fps_->currentData().toInt();
    const auto selectedPath=sources_->currentData(Qt::UserRole+1).toString();
    const auto selectedName=sources_->currentData(Qt::UserRole+2).toString();
    const auto devices=cv::enumerateCaptureDevices();int matches=0;
    for(const auto& device:devices.devices)if(device.name==selectedName&&(!selectedPath.isEmpty()?device.devicePath==selectedPath:device.index==sources_->currentData().toInt())){config.deviceIndex=device.index;++matches;}
    if(matches!=1)config.deviceIndex=-1;
    return config;
}
QString CvWindow::pitchingCaptureName() const {return sources_->currentData(Qt::UserRole+2).toString();}

void CvWindow::startWorker() {
    if(captureStartBlockReason){const auto reason=captureStartBlockReason();if(!reason.isEmpty()){failVisionStart(reason);return;}}
    meterSettingsTimer_.stop();
    aimSettingsTimer_.stop();
    aimControls_->disarm();
    fishingControls_->disarm();
    swingControls_->disarm();
    feedbackEnabled_->setChecked(false); feedbackStatus_.clear();
    cv::WorkerConfig config;
    config.pythonExecutable = findPython(); config.workerPath = findResource("cv/worker.py", "tools/cv/worker.py");
    config.apiPath = findResource("python", "python");
    if(captureRuntime_)config=captureRuntime_();
    config.scriptPath.clear();config.settings={}; // Capture first, never preload a script outside authorization/setup.
    if(captureRestartConfig_) {
        // Retain the same runtime/API; reload vision only after fresh capture.
        config=std::move(*captureRestartConfig_); captureRestartConfig_.reset();
        config.scriptPath.clear(); config.settings={};
    }
    config.deviceIndex = sources_->currentData().toInt();
    const auto size=resolution_->currentData().toSize();
    config.width = size.width(); config.height = size.height(); config.fps = fps_->currentData().toInt();
    settings_->setValue("width", config.width); settings_->setValue("height", config.height); settings_->setValue("fps", config.fps);
    settings_->setValue("deviceIndex", config.deviceIndex); settings_->setValue("devicePath", sources_->currentData(Qt::UserRole + 1));
    settings_->setValue("deviceName", sources_->currentData(Qt::UserRole + 2)); settings_->sync();
    previewImage_ = {}; previewCapturedMs_ = 0; preview_->clear(); preview_->setText("Opening the live capture source...");
    if(!host_.start(config)) {cancelCaptureRestart();failVisionStart("Could not start capture. "+host_.status().detail);}
    refreshStatus();
}

bool CvWindow::selectDetectionModel(const QString& path) {
    return selectModelForScript(path,false);
}

bool CvWindow::selectSwingModel(const QString& path) {
    return selectModelForScript(path,true);
}

void CvWindow::useManagedModels(){aimControls_->useManagedModels();swingControls_->useManagedModels();}
bool CvWindow::installManagedModel(const QString& product,const QString& path,const QJsonObject& calibrations){
    if(host_.status().visionRunning||host_.status().visionPending||!pendingScript_.isEmpty())return false;
    if(product=="auto-swing"&&isSwingScript())return swingControls_->selectManagedModel(path,calibrations);
    if(product=="aim-engine"&&isAimScript())return aimControls_->settings()["aim_model"].toString()==path||aimControls_->selectModel(path);
    if(product=="auto-green"&&isMeterScript()){
        auto value=QJsonDocument::fromJson(scriptSettings_->toPlainText().toUtf8()).object();value.insert("meter_model",path);
        scriptSettings_->setPlainText(QString::fromUtf8(QJsonDocument(value).toJson(QJsonDocument::Compact)));return true;
    }
    return false;
}

bool CvWindow::selectModelForScript(const QString& path,bool swing) {
    const auto status=host_.status();
    if(status.visionPending||!pendingScript_.isEmpty()||captureRestartConfig_||resumeVisionAfterCapture_||
       status.state==cv::WorkerState::Starting||status.state==cv::WorkerState::Stopping)return false;
    const auto resource=swing?QString("scripts/cv/mlb_auto_swing.py"):QString("scripts/cv/aim_engine.py");
    const auto script=findResource(resource,resource);
    if(script.isEmpty() || (swing?(!swingControls_->acceptsModel(path)||swingControls_->editBox()!=0):!aimControls_->acceptsModel(path)))return false;
    if(status.visionRunning&&visionStartBlockReason&&!visionStartBlockReason().isEmpty())return false;
    // Validate first so an incompatible model cannot interrupt a working feed.
    cancelVisionStart();
    closing_=false;pendingScript_=script;pendingModel_=QFileInfo(path).absoluteFilePath();resumeVisionAfterScript_=status.visionRunning;
    meterSettingsTimer_.stop();aimSettingsTimer_.stop();localError_.clear();
    aimControls_->disarm();fishingControls_->disarm();swingControls_->disarm();feedbackEnabled_->setChecked(false);
    advanceScriptSwitch();refreshStatus();return true;
}

void CvWindow::cancelCaptureRestart() {
    captureModeTimer_.stop(); captureRestartConfig_.reset(); resumeVisionAfterCapture_=false;
    startAfterDiscovery_=false;
}

void CvWindow::changeCaptureMode() {
    if(closing_) return;
    cancelVisionStart();
    const auto size=resolution_->currentData().toSize();
    settings_->setValue("width",size.width()); settings_->setValue("height",size.height());
    settings_->setValue("fps",fps_->currentData().toInt()); settings_->sync();
    const auto state=host_.state();
    if(!captureRestartConfig_ && state!=cv::WorkerState::Running && state!=cv::WorkerState::Starting) return;
    if(!captureRestartConfig_) {
        captureRestartConfig_=host_.configuration();
        resumeVisionAfterCapture_=resumeVisionAfterCapture_ || !captureRestartConfig_->scriptPath.isEmpty();
    }
    aimControls_->disarm(); fishingControls_->disarm(); swingControls_->disarm(); feedbackEnabled_->setChecked(false);
    localError_.clear(); captureModeTimer_.start(); refreshStatus();
}

void CvWindow::advanceCaptureRestart() {
    if(closing_ || !captureRestartConfig_ || captureModeTimer_.isActive() || discovery_.valid()) return;
    const auto state=host_.state();
    if(state==cv::WorkerState::Running || state==cv::WorkerState::Starting) host_.stop();
    else if(state==cv::WorkerState::Stopped) refreshSources(true);
    else if(state==cv::WorkerState::Fault) cancelCaptureRestart();
}

void CvWindow::setPitchingControls(QWidget* controls,std::function<void(bool)> mode){
    onPitchingMode_=std::move(mode);if(controls)swingModeTabs_->addTab(controls,"Assisted Pitching");
}
void CvWindow::showPitchingControls(){requestPitchingTab_=true;requestSwingMenu();}
void CvWindow::requestSwingMenu() {
    swingMenuRequested_=true;
    if(swingMenuAccessValid && swingMenuAccessValid()){completeSwingMenuRequest();return;}
    localError_="Auto Swing menu locked. Sign in and enter your license key in Account.";
    refreshStatus();if(onSwingMenuRequested)onSwingMenuRequested();
}
void CvWindow::completeSwingMenuRequest() {
    if(!swingMenuRequested_ || !swingMenuAccessValid || !swingMenuAccessValid())return;
    swingMenuRequested_=false;localError_.clear();settingsDialog_->hide();
    swingSettingsDialog_->showNormal();
    if(requestPitchingTab_){swingModeTabs_->setCurrentIndex(1);requestPitchingTab_=false;}
    if(onPitchingMode_)onPitchingMode_(swingModeTabs_->currentIndex()==1);
    swingSettingsDialog_->raise();swingSettingsDialog_->activateWindow();
}
void CvWindow::startSwingVision() {
    swingModeTabs_->setCurrentIndex(0);
    if(!swingMenuAccessValid || !swingMenuAccessValid()){requestSwingMenu();return;}
    const auto path=findResource("scripts/cv/mlb_auto_swing.py","scripts/cv/mlb_auto_swing.py");
    if(path.isEmpty()){swingControls_->setStatus("Auto Swing detection files are missing. Reinstall this build.");return;}
    requestVisionStart(path);
}
void CvWindow::lockSwingMenu() {
    swingModeTabs_->setCurrentIndex(0);if(onPitchingMode_)onPitchingMode_(false);
    swingSettingsDialog_->hide();swingControls_->lockMenu();
}
void CvWindow::showScriptSettings(bool selectDefaultTab) {
    if(isSwingScript()){requestSwingMenu();return;}
    const auto product=paidProduct();
    if(!product.isEmpty()&&productMenuAccessValid&&!productMenuAccessValid(product)){
        if(onProductMenuRequested)onProductMenuRequested(product);return;
    }
    settingsDialog_->setWindowTitle(scriptControlsTitle(script_->text()));
    if(selectDefaultTab) settingsDialog_->findChild<QTabWidget*>("cvSettingsTabs")->setCurrentWidget(
        isAimScript() || isMeterScript() || isFishingScript() || isSwingScript() ? aimScroll_ : advancedScroll_);
    if(settingsDialog_->isMinimized()) settingsDialog_->showNormal();
    else settingsDialog_->show();
    settingsDialog_->raise(); settingsDialog_->activateWindow();
}

void CvWindow::cancelVisionStart() {
    aimReadyUntilMs_=0;
    visionStartTimer_.stop();
    const bool wasPreparing=preparingVision_;
    requestedVisionScript_.clear();
    if(requestedCapture_)startAfterDiscovery_=false;
    requestedCapture_=false;
    preparingVision_=false; visionPreparationDetail_.clear();
    if(wasPreparing && onCancelVisionStart)onCancelVisionStart();
}
void CvWindow::failVisionStart(const QString& detail) {
    cancelVisionStart();localError_=detail;
    if(swingSettingsDialog_->isVisible())swingControls_->setStatus(detail);
    refreshStatus();
}
void CvWindow::requestVisionStart(const QString& path) {
    const auto target=QFileInfo(path).absoluteFilePath();
    if((!requestedVisionScript_.isEmpty() && requestedVisionScript_==target) ||
       (preparingVision_ && target==QFileInfo(script_->text()).absoluteFilePath()))return;
    if(target==QFileInfo(script_->text()).absoluteFilePath() && host_.status().visionRunning)return;
    if(!cv::pythonModuleFile(target)){failVisionStart("The selected script is missing. Choose a script or repair Apollo.");return;}
    if (robloxPanel_->running()) robloxPanel_->disarm("Vision startup stopped the clicker.");
    // Product switching may synchronously revoke/stop the previous execution.
    // Finish that operation before creating the new explicit startup intent.
    if(selectVisionProduct)selectVisionProduct(target);
    cancelVisionStart();closing_=false;localError_.clear();
    if(onBeginVisionStart)onBeginVisionStart();
    resumeVisionAfterCapture_=false;resumeVisionAfterScript_=false;
    aimControls_->disarm();fishingControls_->disarm();swingControls_->disarm();feedbackEnabled_->setChecked(false);
    startupPercent_=0;
    requestedVisionScript_=target;visionRequestedAt_=cv::WorkerHost::monotonicMs();
    visionStartTimer_.start();advanceVisionRequest();
}
void CvWindow::advanceVisionRequest() {
    if(requestedVisionScript_.isEmpty())return;
    if(closing_){cancelVisionStart();return;}
    if(cv::WorkerHost::monotonicMs()-visionRequestedAt_>30000){
        failVisionStart("Startup timed out while checking access or opening capture. Check the status, then retry Start vision.");return;
    }
    if(visionStartBlockReason){const auto error=visionStartBlockReason();if(!error.isEmpty()){failVisionStart(error);return;}}
    VisionPreparation access;
    const auto authorizedPath=requestedVisionScript_;
    if(authorizeVisionStart)access=authorizeVisionStart(requestedVisionScript_);
    else if(host_.authorizeScript){const auto error=host_.authorizeScript(requestedVisionScript_);if(!error.isEmpty())access={VisionPreparation::Failed,error};}
    if(requestedVisionScript_!=authorizedPath)return; // Revocation or a reentrant Stop wins.
    if(access.state==VisionPreparation::Failed){failVisionStart(access.detail);return;}
    if(access.state==VisionPreparation::Pending){visionPreparationDetail_=access.detail;refreshStatus();return;}
    // Authorize the requested product before replacing another selected script.
    if(QFileInfo(script_->text()).absoluteFilePath()!=requestedVisionScript_ && pendingScript_.isEmpty()){
        const auto target=std::exchange(requestedVisionScript_,{});
        const auto started=visionRequestedAt_;
        selectScript(target,true);
        requestedVisionScript_=target;visionRequestedAt_=started;visionStartTimer_.start();
    }
    startupPercent_=20;
    if(!pendingScript_.isEmpty() || host_.status().visionPending){visionPreparationDetail_="Equipping the selected script...";refreshStatus();return;}
    const auto state=host_.state();
    if(state==cv::WorkerState::Fault){
        if(requestedCapture_){failVisionStart("Capture failed. "+host_.status().detail);return;}
        visionPreparationDetail_="Releasing the previous capture session...";host_.stop();refreshStatus();return;
    }
    if(state==cv::WorkerState::Stopped){
        if(discovery_.valid()){visionPreparationDetail_="Finding capture sources...";refreshStatus();return;}
        if(requestedCapture_){failVisionStart("Capture stopped during startup. Check the source and retry Start vision.");return;}
        if(sources_->currentIndex()<0 || sources_->currentData().toInt()<0){failVisionStart("Choose an available capture source, then press Start vision.");return;}
        requestedCapture_=true;visionPreparationDetail_="Checking the selected capture source...";
        refreshSources(true);return;
    }
    if(state!=cv::WorkerState::Running || !host_.status().fresh){
        visionPreparationDetail_="Opening capture and waiting for a fresh frame...";refreshStatus();return;
    }
    requestedVisionScript_.clear();requestedCapture_=false;visionStartTimer_.stop();visionPreparationDetail_.clear();
    startVision();
}
QString CvWindow::visionStartError() const {
    if(visionStartBlockReason) {
        const auto reason=visionStartBlockReason();
        if(!reason.isEmpty())return reason;
    }
    if(host_.authorizeScript && !script_->text().isEmpty())return host_.authorizeScript(script_->text());
    return {};
}
void CvWindow::advanceVisionStart() {
    if(!requestedVisionScript_.isEmpty()){advanceVisionRequest();return;}
    if(!preparingVision_)return;
    if(closing_ || host_.state()!=cv::WorkerState::Running || !pendingScript_.isEmpty()) {cancelVisionStart();return;}
    const auto reason=visionStartError();
    if(!reason.isEmpty()) {cancelVisionStart();localError_=reason;refreshStatus();return;}
    const auto result=prepareVisionStart?prepareVisionStart(script_->text()):VisionPreparation{};
    visionPreparationDetail_=result.detail;
    startupPercent_=result.startupPercent;
    if(result.state==VisionPreparation::Pending) {refreshStatus();return;}
    visionStartTimer_.stop(); preparingVision_=false; visionPreparationDetail_.clear();
    if(result.state==VisionPreparation::Failed) {if(onCancelVisionStart)onCancelVisionStart();failVisionStart(result.detail);return;}
    startVision(true);
}
void CvWindow::startVision(bool prepared) {
    if(preparingVision_ || !pendingScript_.isEmpty() || host_.state()!=cv::WorkerState::Running ||
       host_.status().visionRunning || host_.status().visionPending) return;
    const auto reason=visionStartError();
    if(!reason.isEmpty()){localError_=reason;refreshStatus();return;}
    // Model preparation can change model/calibration settings. Assemble the
    // worker configuration after it completes, not before the asynchronous wait.
    if(!prepared && prepareVisionStart) {
        preparingVision_=true;
        const auto result=prepareVisionStart(script_->text());
        if(result.state==VisionPreparation::Pending) {
            startupPercent_=result.startupPercent;
            visionPreparationDetail_=result.detail; visionStartTimer_.start(); refreshStatus(); return;
        }
        preparingVision_=false;
        if(result.state==VisionPreparation::Failed) {localError_=result.detail;refreshStatus();return;}
    }
    aimControls_->disarm(); fishingControls_->disarm(); swingControls_->disarm(); feedbackEnabled_->setChecked(false); localError_.clear();
    QJsonParseError error;
    const auto text=scriptSettings_->toPlainText().trimmed();
    const auto document=QJsonDocument::fromJson((text.isEmpty()?QString("{}"):text).toUtf8(),&error);
    if(error.error!=QJsonParseError::NoError || !document.isObject()) {
        settingsDialog_->findChild<QTabWidget*>("cvSettingsTabs")->setCurrentWidget(advancedScroll_);
        showScriptSettings();
        localError_="Script settings must be a JSON object: "+error.errorString();
        refreshStatus(); return;
    }
    auto settings=document.object();
    if(isMeterScript()){settings.insert("delay_ms",meterDelay_->value());settings.insert("release_percent",meterReleasePercent_->value());}
    if(isAimScript()) {
        const auto aim=aimControls_->settings();
        for(auto i=aim.begin();i!=aim.end();++i) settings.insert(i.key(),i.value());
    }
    if(isFishingScript()) {
        const auto fishing=fishingControls_->settings();
        for(auto i=fishing.begin();i!=fishing.end();++i) settings.insert(i.key(),i.value());
    }
    if(isSwingScript()) {
        const auto swing=swingControls_->settings();
        for(auto i=swing.begin();i!=swing.end();++i) settings.insert(i.key(),i.value());
    }
    settings_->setValue("scriptPath",script_->text()); settings_->setValue("scriptSettings",text); settings_->sync();
    if(onPaidSettings)onPaidSettings(script_->text(),settings);
    if(!host_.setVision(script_->text(),settings)) localError_="Could not start vision. Check the script and capture source.";
    refreshStatus();
}

int CvWindow::meterTimingMs() const {return meterDelay_->value();}
bool CvWindow::applyNetworkMeterTimingMs(int timingMs) {
    const auto status=host_.status();
    if(!isMeterScript()||closing_||!pendingScript_.isEmpty()||host_.state()!=cv::WorkerState::Running||
       !status.visionRunning||status.visionPending||!status.fresh||timingMs< -350||timingMs>250)return false;
    // Use the normal setting signal and licensed planner's next-cycle update.
    // This never arms output, changes the release point or subtracts frame age.
    meterDelay_->setValue(timingMs);return meterDelay_->value()==timingMs;
}
void CvWindow::setRemotePlay(bool remote) {
    if(remotePlay_==remote) return;
    feedbackEnabled_->setChecked(false);meterSettingsTimer_.stop();remotePlay_=remote;
    swingControls_->setRemotePlay(remote);
    aimControls_->setRemotePlay(remote);
    const QSignalBlocker timingChange(meterDelay_);
    const QSignalBlocker pointChange(meterReleasePercent_);
    meterDelay_->setValue(settings_->value(remote?"remotePlay/meterDelayMs":"meterDelayMs",0).toInt());
    meterReleasePercent_->setValue(settings_->value(remote?"remotePlay/meterReleasePercent":"meterReleasePercent",100).toInt());
}
QString CvWindow::meterCalibrationContext() const {
    if(!isMeterScript())return {};
    const QFileInfo scriptInfo(script_->text());
    // Calibration belongs to this script revision, capture source/mode and raw
    // detector settings. Timing itself is the measured dependent variable.
    return QString::fromUtf8(QJsonDocument(QJsonObject{{"script",scriptInfo.absoluteFilePath()},
        {"modified",scriptInfo.lastModified().toMSecsSinceEpoch()},
        {"source",sources_->currentData(Qt::UserRole+1).toString()},{"source_name",sources_->currentText()},
        {"resolution",QString("%1p (%2 x %3)").arg(resolution_->currentData().toSize().height())
            .arg(resolution_->currentData().toSize().width()).arg(resolution_->currentData().toSize().height())},{"fps",fps_->currentText()},
        {"settings",scriptSettings_->toPlainText()},{"backend",meterBackend_->currentText()},
        {"release_percent",meterReleasePercent_->value()},
        {"transport",remotePlay_?"remote-play":"titan"}}).toJson(QJsonDocument::Compact));
}
void CvWindow::applyLiveMeterSettings() {
    if (host_.state()!=cv::WorkerState::Running || !host_.status().visionRunning || host_.status().visionPending || !isMeterScript() || closing_) return;
    QJsonParseError error;
    const auto text=scriptSettings_->toPlainText().trimmed();
    const auto document=QJsonDocument::fromJson((text.isEmpty()?QString("{}"):text).toUtf8(),&error);
    if (error.error!=QJsonParseError::NoError || !document.isObject()) {
        localError_="Script settings must be a JSON object: "+error.errorString(); refreshStatus(); return;
    }
    auto settings=document.object(); settings.insert("delay_ms",meterDelay_->value());settings.insert("release_percent",meterReleasePercent_->value()); localError_.clear();
    if(onPaidSettings)onPaidSettings(script_->text(),settings);
    if (!host_.updateSettings(settings)) localError_=host_.status().settingsError;
    refreshStatus();
}

void CvWindow::applyLiveAimSettings() {
    const auto status=host_.status();
    if (!isAimScript() || !status.visionRunning || status.visionPending || status.state!=cv::WorkerState::Running || closing_) return;
    auto value=QJsonDocument::fromJson(scriptSettings_->toPlainText().toUtf8()).object();
    const auto aim=aimControls_->settings();
    for(auto i=aim.begin();i!=aim.end();++i) value.insert(i.key(),i.value());
    if(onPaidSettings)onPaidSettings(script_->text(),value);
    if(!host_.updateSettings(value)) aimControls_->setStatus(host_.status().settingsError);
}

void CvWindow::applyLiveFishingSettings() {
    const auto status=host_.status();
    if(!isFishingScript() || !status.visionRunning || status.visionPending || status.state!=cv::WorkerState::Running || closing_)return;
    auto value=QJsonDocument::fromJson(scriptSettings_->toPlainText().toUtf8()).object();
    const auto fishing=fishingControls_->settings();
    for(auto i=fishing.begin();i!=fishing.end();++i)value.insert(i.key(),i.value());
    if(!host_.updateSettings(value)) {
        fishingControls_->disarm();
        fishingControls_->setStatus(host_.status().settingsError);
    }
}

void CvWindow::applyLiveSwingSettings() {
    const auto status=host_.status();
    if(!isSwingScript() || !status.visionRunning || status.visionPending || status.state!=cv::WorkerState::Running || closing_)return;
    auto value=QJsonDocument::fromJson(scriptSettings_->toPlainText().toUtf8()).object();
    const auto swing=swingControls_->settings();
    for(auto i=swing.begin();i!=swing.end();++i)value.insert(i.key(),i.value());
    if(nativeSwingZone_.size()==4)value.insert("swing_detect_zone",nativeSwingZone_);
    if(!host_.updateSettings(value)) {
        swingControls_->disarm();
        swingControls_->setStatus(host_.status().settingsError);
    }
}

void CvWindow::setNativeSwingZone(const QJsonArray& box) {
    if(nativeSwingZone_==box)return;
    nativeSwingZone_=box;
    applyLiveSwingSettings();
}

void CvWindow::syncMeterBackend() {
    const auto text=scriptSettings_->toPlainText().trimmed();
    QJsonParseError error;
    const auto document=QJsonDocument::fromJson((text.isEmpty()?QString("{}"):text).toUtf8(),&error);
    meterSettingsValid_=error.error==QJsonParseError::NoError && document.isObject();
    const auto value=meterSettingsValid_ ? document.object().value("meter_backend").toString(
        document.object().contains("meter_backend") ? QString{} : QString("auto")) : QString{};
    const QSignalBlocker blocker(meterBackend_);
    const QSignalBlocker targetBlocker(meterTarget_);
    meterBackend_->setCurrentIndex(meterBackend_->findData(value));
    meterTarget_->setCurrentIndex(meterTarget_->findData(meterSettingsValid_?document.object().value("target").toString("bar_top"):QString{}));
    meterBackend_->setToolTip(meterSettingsValid_ ? "Stop vision to change processing. Auto chooses the backend for your PC."
        : "Correct the JSON in Advanced before changing processing.");
}

void CvWindow::refreshStatus() {
    const auto status = host_.status();
    const bool changingMode=captureRestartConfig_.has_value() || resumeVisionAfterCapture_;
    const bool changingScript=!pendingScript_.isEmpty();
    const auto selectedFile=QFileInfo(changingScript?pendingScript_:script_->text()).fileName();
    bool builtInSelected=false;
    for(auto* button:builtInScripts_) {
        const bool selected=selectedFile.compare(button->property("scriptFile").toString(),Qt::CaseInsensitive)==0;
        button->setChecked(selected); button->setEnabled(!closing_);
        builtInSelected|=selected;
    }
    selectedScript_->setVisible(!builtInSelected);
    titanStartupNote_->setVisible(builtInSelected&&!remotePlay_);
    selectedScript_->setText(selectedFile.isEmpty()?"Select a script above.":selectedFile);
    selectedScript_->setToolTip(script_->text());
    aimControls_->setVisible(isAimScript());
    aimControls_->setGameSelectionLocked(status.visionRunning||status.visionPending||preparingVision()||changingMode||changingScript||closing_,
        preparingVision()&&!status.visionRunning&&!status.visionPending&&!changingMode&&!changingScript&&!closing_);
    fishingControls_->setVisible(isFishingScript());
    // Separate modeless product menu; periodic refresh must not reopen it.
    if(swingSettingsDialog_->isVisible() && (!swingMenuAccessValid || !swingMenuAccessValid()))lockSwingMenu();
    genericSettingsNote_->setVisible(!isAimScript() && !isMeterScript() && !isFishingScript() && !isSwingScript());
    if(changingMode || changingScript || !isSwingScript() || !status.visionRunning || status.visionPending || status.state!=cv::WorkerState::Running || !status.fresh || closing_) swingControls_->disarm();
    if(changingMode || changingScript || !isFishingScript() || !status.visionRunning || status.visionPending || status.state!=cv::WorkerState::Running || !status.fresh || closing_) {
        if(fishingControls_->enabled())fishingControls_->disarm("Fishing stopped: capture or vision session is unavailable. Enable again after recovery.");
        else fishingControls_->disarm();
    }
    if(changingMode || changingScript || !isAimScript() || !status.visionRunning || status.visionPending || status.state!=cv::WorkerState::Running || !status.fresh || closing_) aimControls_->disarm();
    swingOutputBar_->setVisible(isSwingScript());
    swingOutputToggle_->setText(swingControls_->enabled()?"Stop Auto Swing":"Enable Auto Swing");
    swingOutputToggle_->setEnabled(swingControls_->enabled() || swingControls_->outputAvailable());
    swingOutputStatus_->setText((swingControls_->enabled()?QString("Auto Swing ON | "):QString("Auto Swing OFF | ")) + swingControls_->statusText());
    const bool active = status.state == cv::WorkerState::Starting || status.state == cv::WorkerState::Running || status.state == cv::WorkerState::Stopping;
    const bool discovering = discovery_.valid();
    const bool meterScript = isMeterScript();
    meterControls_->setVisible(meterScript);
    meterBackend_->setEnabled(meterSettingsValid_ && !changingMode && !closing_ && !discovering && !status.visionRunning &&
        !status.visionPending && status.state!=cv::WorkerState::Starting && status.state!=cv::WorkerState::Stopping);
    meterDelay_->setEnabled(!discovering && status.state!=cv::WorkerState::Starting && status.state!=cv::WorkerState::Stopping);
    meterReleasePercent_->setEnabled(meterDelay_->isEnabled()&&meterTarget_->currentData().toString()!="green_entry");
    meterTarget_->setEnabled(meterBackend_->isEnabled());
    if (status.state!=cv::WorkerState::Running) meterSettingsTimer_.stop();
    if (status.state!=cv::WorkerState::Running || !status.visionRunning || status.visionPending) aimSettingsTimer_.stop();
    const bool canTransmit = !changingMode && !changingScript && status.visionRunning && !status.visionPending && meterScript && feedbackAvailable_ && status.state == cv::WorkerState::Running && status.fresh && !closing_;
    if (!canTransmit && feedbackEnabled_->isChecked()) feedbackEnabled_->setChecked(false);
    feedbackEnabled_->setEnabled(canTransmit);
    feedbackEnabled_->setToolTip(!feedbackAvailable_ && !feedbackUnavailableReason_.isEmpty()
        ? feedbackUnavailableReason_ : !status.fresh ? "Start vision and wait for live frames to enable auto-release."
        : "Release a held Square / X using the detected meter. Turns off when vision or the controller connection stops.");
    sources_->setEnabled(!changingMode && !active && !discovering); refresh_->setEnabled(!changingMode && !active && !discovering); choose_->setEnabled(!closing_);
    const bool modeEditable=!closing_ && !discovering && (status.state!=cv::WorkerState::Stopping || captureRestartConfig_);
    resolution_->setEnabled(modeEditable); fps_->setEnabled(modeEditable); scriptSettings_->setEnabled(!changingMode && !status.visionRunning && !status.visionPending);
    startCapture_->setEnabled(!changingMode && !active && !discovering && sources_->currentIndex()>=0 && sources_->currentData().toInt()>=0);
    stopCapture_->setEnabled(changingMode || startAfterDiscovery_ || (active && status.state!=cv::WorkerState::Stopping));
    startCapture_->setText(status.state==cv::WorkerState::Starting?"Starting capture...":"Start capture");
    const bool startingVision=preparingVision_ || !requestedVisionScript_.isEmpty();
    start_->setEnabled(!startingVision && !changingMode && !changingScript &&
        status.state!=cv::WorkerState::Stopping &&
        !status.visionRunning && !status.visionPending && cv::pythonModuleFile(script_->text()));
    start_->setText(startingVision?"Preparing vision...":status.visionPending?"Loading vision...":"Start vision");
    start_->setToolTip(remotePlay_?"Checks access, starts capture and prepares the selected Remote Play script. Enable output separately when ready.":"Checks access, starts capture, and equips the matching Titan receiver in slot 1. Existing slot 1 contents are replaced when necessary. Enable output separately when ready.");
    stop_->setEnabled(startingVision || resumeVisionAfterScript_ || resumeVisionAfterCapture_ || (status.state==cv::WorkerState::Running && (status.visionRunning || status.visionPending)));
    settingsStart_->setEnabled(start_->isEnabled()); settingsStart_->setText(start_->text());
    settingsStop_->setEnabled(stop_->isEnabled());
    auto* swingStart=swingSettingsDialog_->findChild<QPushButton*>("swingStartVision");
    swingStart->setEnabled(!startingVision && !status.visionPending && !(isSwingScript()&&status.visionRunning));
    swingStart->setText(startingVision?"Preparing MLB vision...":isSwingScript()&&status.visionRunning?"MLB vision running":"Start MLB vision");
    status_->setText(startingVision?visionPreparationDetail_:changingScript?"Equipping script...": changingMode ? "Changing capture mode..." : discovering ? "Finding capture sources..." : !localError_.isEmpty() ? localError_ :
        !status.visionError.isEmpty() ? "Capture continues. Vision: "+status.visionError : status.detail);
    if(swingSettingsDialog_->isVisible() && (startingVision || !localError_.isEmpty()))swingControls_->setStatus(startingVision?visionPreparationDetail_:localError_);
    VisionPreparation progress;
    if(!closing_) {
        if(!localError_.isEmpty())progress={VisionPreparation::Failed,localError_};
        else if(status.state==cv::WorkerState::Fault)progress={VisionPreparation::Failed,status.detail};
        else if(!status.visionError.isEmpty())progress={VisionPreparation::Failed,status.visionError};
        else if(startingVision)progress={VisionPreparation::Pending,visionPreparationDetail_.isEmpty()?QString("Preparing your script..."):visionPreparationDetail_};
        else if(changingScript)progress={VisionPreparation::Pending,"Equipping the selected script..."};
        else if(changingMode)progress={VisionPreparation::Pending,"Reopening capture with the selected settings..."};
        else if(status.visionPending&&!host_.configuration().scriptPath.isEmpty())progress={VisionPreparation::Pending,"Loading the vision model and script..."};
        else if(status.visionRunning&&status.state==cv::WorkerState::Running&&outputPreparation)progress=outputPreparation();
    }
    const bool waiting=progress.state==VisionPreparation::Pending;
    const auto progressText=progress.detail+(waiting?QString("\nPlease wait - Apollo is preparing your script. No action is needed."):QString{});
    const bool swingStarting=isSwingScript()||QFileInfo(requestedVisionScript_).completeBaseName()=="mlb_auto_swing";
    const bool aimStarting = requestedVisionScript_.isEmpty() ? isAimScript()
        : cv::pythonSourceName(requestedVisionScript_).compare("aim_engine.py", Qt::CaseInsensitive)==0;
    int percent = startupPercent_;
    if (!startingVision) {
        if (status.visionPending) percent = 80;
        else if (status.visionRunning) percent = waiting ? 95 : 100;
        else percent = 0;
    }
    const auto nowMs = cv::WorkerHost::monotonicMs();
    if (aimStarting && waiting) aimReadyUntilMs_ = nowMs + 1000;
    else if (!aimStarting || progress.state==VisionPreparation::Failed || !status.visionRunning || closing_)
        aimReadyUntilMs_ = 0;
    const bool showAimReady = !waiting && nowMs < aimReadyUntilMs_;
    const auto panelText = showAimReady ? QStringLiteral("Aim Engine ready.") : progressText;
    for(auto* panel:startupPanels_) {
        panel->setVisible((showAimReady || progress.state!=VisionPreparation::Ready) && (panel->objectName()!="swingStartupProgress"||swingStarting));
        auto* message=panel->findChild<QLabel*>("startupProgressMessage");
        const bool failed = progress.state == VisionPreparation::Failed;
        if (message->property("failed").toBool() != failed) {
            message->setProperty("failed", failed);
            message->setStyleSheet(failed ? QStringLiteral("color: #ffb299;") : QString{});
        }
        if(message->text()!=panelText)message->setText(panelText);
        auto* bar=panel->findChild<QProgressBar*>("startupProgressBar");bar->setVisible(waiting || showAimReady);
        bar->setRange(0, aimStarting ? 100 : 0);
        if (aimStarting) bar->setValue(percent);
        bar->setTextVisible(aimStarting);
        bar->setFixedHeight(aimStarting ? qMax(20, bar->fontMetrics().height()+4) : 6);
        bar->setAccessibleDescription(progress.detail);
        auto* cancel=panel->findChild<QPushButton*>("cancelStartup");cancel->setVisible(waiting&&stop_->isEnabled());
    }
    if(progress.state!=VisionPreparation::Ready) {
        status_->setText(progressText);
        if(isSwingScript()&&!swingControls_->enabled())swingOutputStatus_->setText("Auto Swing OFF | "+progressText);
    }
    const auto frame = host_.latest();
    QString metricsText;
    if (captureRestartConfig_) metricsText="Applying capture mode...";
    else if (frame.sequence) {
        if (!status.visionRunning) metricsText=QString("%1 x %2  |  %3 FPS target")
            .arg(frame.width).arg(frame.height).arg(fps_->currentData().toInt());
        else metricsText=QString("%1 x %2  |  %3 FPS target  |  Script %4 fps  |  Processing %5 ms  |  Result age %6 ms")
            .arg(frame.width).arg(frame.height).arg(fps_->currentData().toInt())
            .arg(status.resultHz, 0, 'f', 1).arg(frame.processingMs, 0, 'f', 1)
            .arg(cv::WorkerHost::monotonicMs() >= frame.capturedMs ? cv::WorkerHost::monotonicMs() - frame.capturedMs : 0);
    } else {
        metricsText=status.state==cv::WorkerState::Running ? "Waiting for a fresh capture frame..."
            : status.state==cv::WorkerState::Starting ? "Opening capture..." : "Capture is stopped.";
    }
    if(pitchingPreview_)metricsText="Assisted Pitching capture | Preview in Live view";
    if(metrics_->text()!=metricsText) metrics_->setText(metricsText);
    updateFeedbackLabel();
    // Pitching publishes display JPEGs at 4 FPS; allow display jitter without
    // changing the separate, much stricter controller observation deadlines.
    const auto previewAge=pitchingPreview_?1000:cv::WorkerHost::maximumFrameAgeMs;
    if (!previewImage_.isNull() && ((!pitchingPreview_ && !frame.sequence) || cv::WorkerHost::monotonicMs() >= previewCapturedMs_ + previewAge)) {
        previewImage_ = {}; previewCapturedMs_ = 0; preview_->clear(); preview_->setText("No live preview."); updatePreview();
    }
    runtime_->setText(status.pythonVersion.isEmpty() ? "Python 3.11+ | Apollo API" : QString("Python %1 | OpenCV %2 | Apollo API").arg(status.pythonVersion, status.opencvVersion));
    // The widget keeps just 40 blocks, so its text can differ permanently
    // from the worker's longer tail. Compare against the last input instead.
    if (lastDiagnostics_ != status.standardError) {
        lastDiagnostics_ = status.standardError;
        diagnostics_->setPlainText(lastDiagnostics_);
    }
}

bool CvWindow::isMeterScript() const {
    return cv::pythonSourceName(script_->text()).compare("green_meter.py", Qt::CaseInsensitive) == 0;
}
bool CvWindow::isAimScript() const {
    return cv::pythonSourceName(script_->text()).compare("aim_engine.py",Qt::CaseInsensitive)==0;
}

bool CvWindow::isFishingScript() const {
    return cv::pythonSourceName(script_->text()).compare("minecraft_fishing.py",Qt::CaseInsensitive)==0;
}

bool CvWindow::isSwingScript() const {
    return cv::pythonSourceName(script_->text()).compare("mlb_auto_swing.py",Qt::CaseInsensitive)==0;
}

bool CvWindow::titanFeedbackEnabled() const {
    const auto status = host_.status();
    return pendingScript_.isEmpty() && feedbackEnabled_ && feedbackEnabled_->isChecked() && isMeterScript() && feedbackAvailable_ &&
        status.visionRunning && !status.visionPending && status.state == cv::WorkerState::Running && status.fresh && !closing_;
}

void CvWindow::setTitanFeedbackAvailable(bool available, const QString& reason) {
    if (feedbackAvailable_ == available && feedbackUnavailableReason_ == reason) return;
    feedbackAvailable_ = available; feedbackUnavailableReason_ = reason;
    if (!available) feedbackStatus_.clear();
    refreshStatus();
}

void CvWindow::setTitanFeedbackStatus(const QString& text) {
    if (feedbackStatus_ == text) return;
    feedbackStatus_ = text;
    updateFeedbackLabel();
}

void CvWindow::setControllerInput(const cv::ControllerInput& input) {
    controllerInput_=input;
    // Host retains at most one pending input update. Calling this from the
    // existing UI refresh never waits for Python or opens a controller device.
    (void)host_.updateControllerInput(input);
}

bool CvWindow::hasCurrentControllerPress(const cv::FrameResult& frame) const {
    if (!frame.controller || !frame.controller->connected || !frame.controller->fresh || !frame.controller->squareHeld ||
        !controllerInput_.connected || !controllerInput_.squareHeld || !controllerInput_.pressGeneration || !controllerInput_.pressNs) return false;
    const auto now=cv::WorkerHost::monotonicNs();
    const auto fresh=[now](quint64 timestamp) {
        return now && timestamp && (timestamp<=now || timestamp-now<=1'000'000) &&
            (timestamp>now || now-timestamp<cv::WorkerHost::maximumControllerAgeNs);
    };
    return fresh(controllerInput_.receivedNs) && fresh(frame.controller->receivedNs) &&
        frame.controller->pressGeneration==controllerInput_.pressGeneration &&
        frame.controller->pressNs==controllerInput_.pressNs && frame.capturedNs>=controllerInput_.pressNs;
}

void CvWindow::updateFeedbackLabel() {
    QString text;
    if(isAimScript() || isFishingScript() || isSwingScript()) {
        feedback_->hide(); return;
    }
    feedback_->show();
    if (isMeterScript()) {
        if (!feedbackAvailable_ && !feedbackUnavailableReason_.isEmpty()) text = feedbackUnavailableReason_;
        else if (!feedbackStatus_.isEmpty()) text = feedbackStatus_;
        else if (titanFeedbackEnabled()) text = "Auto-release enabled. Waiting for the meter.";
        else text = "Auto-release is off.";
    } else {
        const auto frame = host_.latest();
        text = frame.sequence ? QString("Titan feedback: %1 bytes available locally; not transmitted.").arg(frame.feedback.size())
            : "Choose a script to begin.";
    }
    if (feedback_->text() != text) feedback_->setText(text);
}

void CvWindow::showPitchingPreview(const QByteArray& jpeg,quint64 capturedNs) {
    if(closing_ || jpeg.isEmpty() || jpeg.size()>=300000 || host_.state()==cv::WorkerState::Running)return;
    const auto nowNs=cv::WorkerHost::monotonicNs();
    if(!capturedNs || capturedNs>nowNs || nowNs-capturedNs>=cv::WorkerHost::maximumFrameAgeMs*1'000'000ULL)return;
    if(!pitchingPreview_){previewDecoder_->reset();pitchingPreview_=true;}
    // QPC and GetTickCount have different epochs on Windows. Preserve frame
    // age while converting into the existing decoder's millisecond clock.
    const auto nowMs=cv::WorkerHost::monotonicMs(),ageMs=(nowNs-capturedNs)/1'000'000ULL;
    previewDecoder_->submit(jpeg,nowMs-ageMs);
}

void CvWindow::clearPitchingPreview() {
    if(!pitchingPreview_)return;
    pitchingPreview_=false;previewDecoder_->reset();previewRequestedSequence_=0;
    previewImage_={};previewCapturedMs_=0;preview_->clear();preview_->setText("No live preview.");updatePreview();
}

void CvWindow::updatePreview() {
    if(!previewViewport_ || !preview_ || !previewMode_) return;
    const auto bounds=previewViewport_->rect();
    const bool fill=previewMode_->currentData().toBool();
    const auto frameSize=previewImage_.isNull()?resolution_->currentData().toSize():previewImage_.size();
    const auto fitted=(fill || previewImage_.isNull()) ? bounds.size() : frameSize.scaled(bounds.size(),Qt::KeepAspectRatio);
    const QRect geometry(QPoint(bounds.x()+(bounds.width()-fitted.width())/2,
        bounds.y()+(bounds.height()-fitted.height())/2),fitted);
    if(preview_->geometry()!=geometry) preview_->setGeometry(geometry);
    if (previewImage_.isNull() || !previewViewport_->isVisible()) return;
    const auto ratio = preview_->devicePixelRatioF();
    const auto target=preview_->size()*ratio;
    if(target.isEmpty()) return;
    // Calibration also works with capture alone and no trained model. Draw in
    // source coordinates before Fit/Fill so overlays follow the actual video.
    QImage source=previewImage_;
    if(isSwingScript() && !pitchingPreview_ && !host_.status().visionRunning) {
        source=previewImage_.copy();
        QPainter painter(&source);
        painter.setRenderHint(QPainter::Antialiasing);
        const auto swing=swingControls_->settings();
        const int editing=swing.value("swing_edit_box").toInt();
        auto box=[&](const QString& key,const QColor& color,const QString& title,int mode) {
            const auto values=swing.value(key).toArray();
            if(values.size()!=4)return;
            const QRectF rect(values[0].toDouble()*source.width(),values[1].toDouble()*source.height(),
                values[2].toDouble()*source.width(),values[3].toDouble()*source.height());
            painter.setPen(QPen(color,editing==mode?4:2));
            painter.drawRect(rect);
            painter.drawText(rect.topLeft()+QPointF(4,-8),title+(editing==mode?" - adjusting":""));
            if(mode==2) {
                painter.setPen(QPen(color,2,Qt::DashLine));
                painter.drawLine(rect.left(),rect.center().y(),rect.right(),rect.center().y());
            }
        };
        if(swing.value("swing_pitch_window").toBool())box("swing_pitch_box",QColor(255,200,65),"Pitch acquisition",1);
        box("swing_zone_box",QColor(70,220,235),"Strike zone",2);
        painter.end();
    }
    // Fit geometry is already aspect-correct. A second aspect fit after device
    // pixel rounding can shrink it again and leave thin padding at some sizes.
    auto image = QPixmap::fromImage(source).scaled(target,
        fill?Qt::KeepAspectRatioByExpanding:Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    if(fill) image=image.copy((image.width()-target.width())/2,(image.height()-target.height())/2,target.width(),target.height());
    image.setDevicePixelRatio(ratio);
    preview_->setPixmap(image);
}

void CvWindow::dragEnterEvent(QDragEnterEvent* event) {
    QString path;
    if (!closing_ && scriptDrop(event->mimeData(), path)) event->acceptProposedAction();
}
void CvWindow::dropEvent(QDropEvent* event) {
    QString path;
    if (scriptDrop(event->mimeData(), path)) { selectScript(path); event->acceptProposedAction(); }
}
void CvWindow::stopForAuthorizationLoss() {
    cancelVisionStart();
    pendingScript_.clear();pendingModel_.clear();resumeVisionAfterScript_=false;cancelCaptureRestart();
    aimControls_->disarm();fishingControls_->disarm();swingControls_->disarm();
    feedbackEnabled_->setChecked(false);meterSettingsTimer_.stop();aimSettingsTimer_.stop();
    // Stop the job even when its command pipe is full or a vision switch is pending.
    host_.stop();localError_="Paid script access ended. Sign in or renew access, then press Start vision.";
    refreshStatus();
}
void CvWindow::stopForClose(){
    robloxPanel_->hide();
    clearPitchingPreview();
    stopCaptureAndVision(true);
}
void CvWindow::stopForPitching(){
    robloxPanel_->disarm();
    stopCaptureAndVision(false);
}
void CvWindow::stopCaptureAndVision(bool closeMenus) {
    swingMenuRequested_=false;if(closeMenus)lockSwingMenu();
    cancelVisionStart();
    pendingScript_.clear();
    pendingModel_.clear();resumeVisionAfterScript_=false;
    cancelCaptureRestart();
    aimControls_->disarm();
    fishingControls_->disarm();
    swingControls_->disarm();
    meterSettingsTimer_.stop();
    aimSettingsTimer_.stop();
    settings_->setValue("scriptSettingsGeometry",settingsDialog_->saveGeometry());
    settings_->setValue("scriptControlsLayoutVersion",1);
    settingsDialog_->hide();
    closing_ = closeMenus; startAfterDiscovery_ = false; feedbackEnabled_->setChecked(false); feedbackStatus_.clear(); host_.stop();
}
void CvWindow::closeEvent(QCloseEvent* event) { stopForClose(); QWidget::closeEvent(event); }
void CvWindow::resizeEvent(QResizeEvent* event) { QWidget::resizeEvent(event); updatePreview(); }
}
