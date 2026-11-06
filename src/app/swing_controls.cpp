#include "app/swing_controls.h"
#include "cv/model_path.h"
#include "app/value_controls.h"
#include "mlb/difficulty.h"
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QListWidget>
#include <QScrollArea>
#include <QStackedWidget>
#include <QPushButton>
#include <QSettings>
#include <QSaveFile>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <vector>

namespace apollo::app {
namespace {
constexpr int swingConfidencePercent = 4;
QLabel* label(const QString& text, const char* role = nullptr) {
    auto* result = new QLabel(text);
    result->setTextFormat(Qt::PlainText);
    result->setWordWrap(true);
    if (role) result->setProperty("role", role);
    return result;
}
double axis(float value) {
    if (!std::isfinite(value)) return 0;
    if (std::abs(value) <= .18f) return 0;
    const double bounded = std::clamp(double(value), -1.0, 1.0);
    const double magnitude = std::abs(bounded);
    return magnitude <= .18 ? 0.0 : std::copysign((magnitude - .18) / .82, bounded);
}
QJsonArray jsonBox(const std::array<double, 4>& box) {
    return {box[0], box[1], box[2], box[3]};
}
}

SwingControls::SwingControls(QSettings& store, QWidget* parent, const QString& bundleRoot) : QWidget(parent), store_(store),
    bundleRoot_(bundleRoot.isEmpty()?QCoreApplication::applicationDirPath():bundleRoot) {
    setObjectName("swingControls");
    if(store_.value("swing/camera").toString()=="strike-zone-2")cameraId_="strike-zone-2";
    // Confidence is equipped, not customer tuning. Replace legacy saved values
    // and always send the same threshold to detection and the licensed engine.
    store_.setValue("swing/confidence", swingConfidencePercent);
    if(store_.value("swing/console").toString()=="xbox")console_="xbox";
    // Keep the old registries intact. Resolve legacy conflicts using the console
    // selected at upgrade, even if the user changes button labels later.
    if(!store_.contains("swing/titan/legacyPreference"))
        store_.setValue("swing/titan/legacyPreference",console_);
    if(!store_.contains("swing/titan/button")) {
        const bool xbox=store_.value("swing/titan/legacyPreference").toString()=="xbox";
        store_.setValue("swing/titan/button",store_.value(xbox?"swing/xbox/button":"swing/button",
            store_.value(xbox?"swing/button":"swing/xbox/button",1)));
    }
    restoreBoxes();
    // Retain existing tuning without exposing range sliders in the controls.
    pciXRange_ = std::clamp(store_.value(cameraRoot()+"/pciXRange", pciXRange_).toInt(), 10, 150);
    pciYRange_ = std::clamp(store_.value(cameraRoot()+"/pciYRange", pciYRange_).toInt(), 10, 150);
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0,0,0,0);
    auto* body = new QHBoxLayout;
    body->setSpacing(18);root->addLayout(body);
    auto* navigation = new QListWidget;
    navigation->setObjectName("swingNavigation");
    navigation->setAccessibleName("MLB settings sections");
    navigation->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    navigation->addItems({"General", "Detection", "Batting", "PCI"});
    navigation->setFixedWidth(120);body->addWidget(navigation);
    auto* pages = new QStackedWidget;
    pages->setObjectName("swingPages");body->addWidget(pages,1);
    const auto page = [&] {
        auto* scroll = new QScrollArea;
        scroll->setWidgetResizable(true);scroll->setFrameShape(QFrame::NoFrame);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        auto* content = new QWidget;content->setObjectName("swingPage");auto* fields = new QVBoxLayout(content);
        fields->setContentsMargins(16,16,16,16);fields->setSpacing(14);
        fields->setAlignment(Qt::AlignTop);scroll->setWidget(content);pages->addWidget(scroll);
        return fields;
    };
    auto* general = page();auto* detection = page();auto* batting = page();auto* pci = page();
    connect(navigation,&QListWidget::currentRowChanged,pages,&QStackedWidget::setCurrentIndex);
    navigation->setCurrentRow(0);
    auto* layout = general;
    layout->setSpacing(14);
    layout->addWidget(label("Setup", "section"));
    auto* cameraForm=new QFormLayout;
    camera_=new ValueComboBox;camera_->setObjectName("swingCamera");
    camera_->addItem("Retro","retro");camera_->addItem("Strike Zone 2 (testing)","strike-zone-2");
    camera_->setCurrentIndex(camera_->findData(cameraId_));
    camera_->setToolTip("Match the camera selected in MLB. Each camera saves its own tracking boxes, model, PCI corrections and timing. Stop MLB vision before changing camera.");
    cameraForm->addRow("Batting camera",camera_);layout->addLayout(cameraForm);
    auto* consoleHelp=label({},"hint");consoleHelp->setObjectName("swingConsoleHelp");layout->addWidget(consoleHelp);
    layout->addWidget(label("Align the pitching box and strike zone with your camera, then check your saved timing before enabling Auto Swing.", "hint"));
    restoreModel();

    layout = detection;
    layout->addWidget(label("Set the tracking areas", "section"));
    auto* areas = new QHBoxLayout;
    editPitch_ = new QPushButton("Move pitching box");
    editPitch_->setObjectName("swingEditPitch");
    editPitch_->setToolTip("Hold R2 and press D-pad Right to adjust the pitching box. Press again to save and finish.");
    editPitch_->setCheckable(true);
    editZone_ = new QPushButton("Adjust strike zone");
    editZone_->setObjectName("swingEditZone");
    editZone_->setCheckable(true);
    done_ = new QPushButton("Done");
    done_->setObjectName("swingEditDone");
    done_->setProperty("role", "primary");
    done_->setEnabled(false);
    areas->addWidget(editPitch_);
    areas->addWidget(editZone_);
    areas->addWidget(done_);
    layout->addLayout(areas);
    autoZone_ = new QCheckBox("Automatically align strike zone before each pitch");
    autoZone_->setObjectName("swingAutoZone");
    autoZone_->setChecked(store_.value(cameraRoot()+"/autoZone", cameraId_=="strike-zone-2").toBool());
    autoZone_->setToolTip("Find the game's rectangle near your saved strike-zone area. Confirm it across several frames and hold it during the pitch. The cyan preview box, strike checks and PCI follow the detected zone when hitters change. Waits for the first visible rectangle before automatic output. Turn this off to use your manual box.");
    layout->addWidget(autoZone_);
    editHelp_ = label("Choose an area. The left stick moves it; the right stick resizes only the strike zone. The pitching box has a fixed compact size. Select Done to save. Editing turns Auto Swing off.", "hint");
    editHelp_->setObjectName("swingEditHelp");
    layout->addWidget(editHelp_);
    boxSummary_ = label({}, "hint");
    boxSummary_->setObjectName("swingBoxSummary");
    layout->addWidget(boxSummary_);
    updateBoxSummary();

    layout = batting;
    layout->addWidget(label("Swing timing", "section"));

    auto* form = new QFormLayout;
    form->setVerticalSpacing(12);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    button_ = new ValueComboBox;
    button_->setObjectName("swingButton");
    button_->addItem("X / Cross", 1);
    button_->addItem("Square", 2);
    button_->addItem("Circle", 3);
    const int savedButton = std::clamp(store_.value(calibrationRoot()+"/button", 1).toInt(), 1, 3);
    button_->setCurrentIndex(button_->findData(savedButton));
    button_->setToolTip("The PS5 button Apollo will press to swing. Restores this button's saved timing, or uses an existing calibration as an unverified baseline. Changing it turns Auto Swing off; press R2 + D-pad Left to enable again.");
    form->addRow("Swing button", button_);
    auto range = [&](const QString& title, const char* objectName, const QString& key, int minimum, int maximum,
                     int initial, int step, const QString& suffix, const QString& help) {
        auto* field = new QWidget;
        auto* row = new QHBoxLayout(field);
        row->setContentsMargins(0, 0, 0, 0);
        auto* slider = new ValueSlider(Qt::Horizontal);
        slider->setMinimumHeight(26);
        slider->setObjectName(QString::fromLatin1(objectName) + "Slider");
        slider->setRange(minimum, maximum);
        slider->setSingleStep(step);
        auto* spin = new ValueSpinBox;
        spin->setObjectName(QString::fromLatin1(objectName));
        spin->setRange(minimum, maximum);
        spin->setSingleStep(step);
        spin->setKeyboardTracking(false);
        spin->setSuffix(suffix);
        spin->setValue(store_.value(key, initial).toInt());
        slider->setValue(spin->value());
        slider->setToolTip(help);
        spin->setToolTip(help);
        row->addWidget(slider, 1);
        row->addWidget(spin);
        form->addRow(title, field);
        connect(slider, &QSlider::valueChanged, spin, &QSpinBox::setValue);
        connect(spin, &QSpinBox::valueChanged, slider, &QSlider::setValue);
        return spin;
    };
    lead_ = range("Button-to-contact lead", "swingLead", "swing/leadMs", 0, 500, 120, 5, " ms",
        "Calibrated time from pressing the swing button until bat contact. This is a timing measurement, not the game's bat-speed rating.");
    timing_ = range("Timing adjustment", "swingTiming", "swing/timingMs", -300, 300, 0, 5, " ms",
        "Negative values swing earlier; positive values swing later. Changes apply live without restarting vision.");
    pulse_ = range("Button hold", "swingPulse", "swing/pulseMs", 40, 600, 350, 10, " ms",
        "Hold the swing button long enough to commit to a full swing. Start at 350 ms; short taps can check swing. This changes hold duration, not swing timing.");
    lateGrace_ = range("Late detection grace", "swingLateGrace", "swing/lateGraceMs", 0, 150, 75, 5, " ms",
        "Allow a measured strike to swing immediately if detection misses your requested timing by this much. It may swing late. Zero skips every missed deadline; it never swings after estimated contact.");
    cooldown_ = range("Wait between swings", "swingCooldown", "swing/cooldownMs", 800, 8000, 2500, 100, " ms",
        "Minimum time between automatic swings. Use enough time to avoid multiple swings on one pitch.");
    difficulty_=new ValueComboBox;difficulty_->setObjectName("swingDifficulty");
    for(const auto& p:mlb::difficultyPolicies)difficulty_->addItem(QLatin1String(p.name),QLatin1String(p.id));
    const auto savedDifficulty=store_.value("swing/difficulty","all-star").toString();
    difficultyId_=mlb::readDifficulty(savedDifficulty)?savedDifficulty:QString("all-star");
    difficulty_->setCurrentIndex(difficulty_->findData(difficultyId_));
    difficulty_->setToolTip("Match your in-game batting difficulty. Each level saves its own timing adjustment. These practice presets tighten Apollo's timing checks; they do not change the game's difficulty or guarantee Perfect timing.");
    form->addRow("Batting difficulty",difficulty_);
    contactTiming_ = range("Calibrated timing adjustment", "swingContactTiming", "swing/contactTimingMs", -100, 100, 0, 1, " ms",
        "Fine adjustment to the equipped calibration: negative swings earlier, positive later. Saved separately for each difficulty, connection and swing button. The calibration already includes button and capture delay.");
    // Retain saved values, bounds and worker settings without exposing these
    // fixed/legacy timing fields or leaving their labels and spacing visible.
    for(auto* spin:{lead_,timing_,pulse_,lateGrace_,cooldown_})
        form->setRowVisible(spin->parentWidget(),false);
    layout->addLayout(form);
    strikesOnly_ = new QCheckBox("Only swing at pitches in the strike zone");
    strikesOnly_->setObjectName("swingStrikesOnly");
    strikesOnly_->setChecked(store_.value("swing/strikesOnly", true).toBool());
    pitchWindow_ = new QCheckBox("Track balls inside the pitching box");
    pitchWindow_->setObjectName("swingPitchWindow");
    pitchWindow_->setChecked(store_.value("swing/pitchWindow", true).toBool());
    layout->addWidget(strikesOnly_);
    detection->addWidget(pitchWindow_);
    focusDetection_ = new QCheckBox("Focus detection around pitcher and strike zone");
    focusDetection_->setObjectName("swingFocusDetection");
    focusDetection_->setChecked(store_.value(cameraRoot()+"/focusDetection", false).toBool());
    focusDetection_->setToolTip("Enlarge the ball in the model input using one fixed area around both calibrated boxes. The muted outline shows the area being read. Test with your model and camera; turn off if detection gets worse. The pitching box still controls where a new track can start.");
    detection->addWidget(focusDetection_);
    layout = pci;
    layout->addWidget(label("PCI control", "section"));
    pciEnabled_ = new QCheckBox("Auto PCI (Zone hitting)");
    pciEnabled_->setObjectName("swingPciEnabled");
    pciEnabled_->setChecked(store_.value("swing/pciEnabled", false).toBool());
    layout->addWidget(pciEnabled_);
    layout->addWidget(label("Use Zone + Buttons with the PCI anchor centered. Follow mode lets your left stick take over. Snap at swing leaves you in control during the pitch, then briefly overrides your stick at the predicted contact position around the automatic swing. Circle / B cancels both modes.", "hint"));
    auto* pciFields = new QWidget;
    form = new QFormLayout(pciFields);
    form->setContentsMargins(0, 0, 0, 0);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    pciMode_ = new ValueComboBox;
    pciMode_->setObjectName("swingPciMode");
    pciMode_->addItem("Follow ball (manual override)", false);
    pciMode_->addItem("Snap at swing", true);
    pciMode_->setCurrentIndex(store_.value("swing/pciSnap", false).toBool() ? 1 : 0);
    pciMode_->setToolTip("Snap takes over 50 ms before a queued automatic swing and releases by the end of its button hold, at most 350 ms after the press. Your stick controls the rest of the pitch. Stale video, disabling Auto PCI, or Circle / B releases control. Snap uses contact prediction directly; PCI smoothing applies to Follow mode.");
    form->addRow("PCI mode", pciMode_);
    pciXOffset_ = range("Horizontal correction", "swingPciXOffset", cameraRoot()+"/pciXOffset", -100, 100, 0, 1, " %",
        "Shift PCI placement left (negative) or right (positive), as a percentage of half the strike-zone width. Correct a consistent position error without moving the zone or changing swing timing. Requires a centered PCI anchor.");
    pciYOffset_ = range("Vertical correction", "swingPciYOffset", cameraRoot()+"/pciYOffset", -100, 100, 0, 1, " %",
        "Shift PCI placement up (negative) or down (positive), as a percentage of half the strike-zone height. Correct a consistent height error without changing ball-drop prediction or swing timing. Zero preserves the original mapping.");
    pciSquaredResponse_ = new QCheckBox("Compensate MLB PCI response curve");
    pciSquaredResponse_->setObjectName("swingPciSquaredResponse");
    pciSquaredResponse_->setChecked(store_.value("swing/pciSquaredResponse", false).toBool());
    pciSquaredResponse_->setToolTip("Compensate the nonlinear radial stick response measured in MLB Zone hitting. Prevents small target movements from falling short. Check PCI placement after changing this; existing profiles default to the original linear mapping.");
    form->addRow(pciSquaredResponse_);
    pciLead_ = range("PCI contact adjustment", "swingPciLead", "swing/pciLeadMs", 0, 100, 30, 5, " ms",
        "Extra projection time after the expected bat-contact time (queued swing plus Button-to-contact lead). Higher values aim farther along the measured curve; lower values aim nearer. Sparse or noisy tracks use a short straight-line fallback. This changes PCI positioning, not swing timing; it is a screen-space estimate, not measured 3-D depth.");
    pciCaptureDelay_ = range("Capture delay for PCI", "swingPciCaptureDelay", "swing/pciCaptureDelayMs", 0, 300, 0, 5, " ms",
        "Calibrated delay between the game image and its arrival from the capture card. This is separate from Apollo's measured processing age. Adds forecast time for PCI only; it does not change when the swing button is pressed. Zero means no additional capture-delay compensation. A timing offset can suggest a starting estimate but does not measure this delay.");
    // The calibrated engine ignores these legacy offsets as well.
    for(auto* spin:{pciLead_,pciCaptureDelay_})
        form->setRowVisible(spin->parentWidget(),false);
    pciSmoothing_ = range("PCI smoothing", "swingPciSmoothing", "swing/pciSmoothingMs", 0, 100, 20, 5, " ms",
        "Smooth small corrections near the predicted contact point. Large moves automatically use less smoothing once three measured forecasts agree. New measurements keep correcting the target as the pitch breaks. Higher values calm fine movement; zero follows every target immediately.");
    pciSmoothing_->parentWidget()->setEnabled(!pciMode_->currentData().toBool());
    pciInvertY_ = new QCheckBox("Invert vertical PCI movement");
    pciInvertY_->setObjectName("swingPciInvertY");
    pciInvertY_->setChecked(store_.value("swing/pciInvertY", false).toBool());
    form->addRow(pciInvertY_);
    layout->addWidget(pciFields);
    pciFields->setEnabled(pciEnabled_->isChecked());
    connect(pciEnabled_, &QCheckBox::toggled, pciFields, &QWidget::setEnabled);
    layout = general;
    enable_ = new QCheckBox("Auto Swing");
    enable_->setObjectName("swingEnabled");
    enable_->setProperty("role","output");
    enable_->setToolTip("Hold R2 and press D-pad Left to toggle Auto Swing. Release D-pad Left before toggling again. Circle stops swing and PCI output; X, Square, and Triangle do not turn it off.");
    enable_->setEnabled(false);
    layout->addWidget(enable_);
    auto* shortcutHelp=label("Hold R2 + D-pad Left: Auto Swing on/off.\nHold R2 + D-pad Right: adjust pitching box / save and finish.\nCircle: stop Auto Swing and PCI.", "hint");
    shortcutHelp->setObjectName("swingShortcutHelp");
    layout->addWidget(shortcutHelp);
    status_ = label({});
    status_->setObjectName("swingStatus");
    status_->setProperty("role","status");
    layout->addWidget(status_);
    store_.remove("swing/enabled"); // Never restore live output from a previous session.
    updateConsoleLabels();
    restoreContactCalibration();
    if (!contactProfile_.isEmpty()) {
        persistContactCalibration();
        store_.sync();
    }
    connect(editPitch_, &QPushButton::clicked, this, [this] { editBox_ == 1 ? finishEdit() : beginEdit(1); });
    connect(editZone_, &QPushButton::clicked, this, [this] { editBox_ == 2 ? finishEdit() : beginEdit(2); });
    connect(done_, &QPushButton::clicked, this, [this] { finishEdit(); });
    for (auto* spin : {lead_, timing_, pulse_, cooldown_, lateGrace_, pciLead_, pciSmoothing_, pciCaptureDelay_, pciXOffset_, pciYOffset_, contactTiming_})
        connect(spin, &QSpinBox::valueChanged, this, [this] { changed(); });
    connect(button_, &QComboBox::currentIndexChanged, this, [this] {
        // contactKey_ still belongs to the previous selection. Save its fine
        // adjustment before loading this button's independent profile.
        persistContactCalibration();
        disarm();
        restoreContactCalibration();
        changed(true);
        updateAvailability();
    });
    connect(difficulty_, &QComboBox::currentIndexChanged, this, [this] {
        // The combo already displays the new selection; difficultyId_ still
        // identifies the previous timing profile until it has been saved.
        persistContactCalibration();disarm();shortcutReleased_=pitchShortcutReleased_=false;
        difficultyId_=difficulty_->currentData().toString();store_.setValue("swing/difficulty",difficultyId_);
        restoreContactCalibration();changed(true);updateAvailability();
    });
    connect(strikesOnly_, &QCheckBox::toggled, this, [this] { changed(true); });
    connect(pitchWindow_, &QCheckBox::toggled, this, [this] { changed(true); });
    connect(focusDetection_, &QCheckBox::toggled, this, [this] { changed(); });
    connect(pciEnabled_, &QCheckBox::toggled, this, [this] { changed(); });
    connect(pciMode_, &QComboBox::currentIndexChanged, this, [this] {
        pciSmoothing_->parentWidget()->setEnabled(!pciMode_->currentData().toBool());
        changed();
    });
    connect(pciInvertY_, &QCheckBox::toggled, this, [this] { changed(); });
    connect(pciSquaredResponse_, &QCheckBox::toggled, this, [this] { changed(); });
    connect(autoZone_, &QCheckBox::toggled, this, [this] { updateBoxSummary(); changed(); });
    connect(enable_, &QCheckBox::toggled, this, [this](bool on) {
        if (on && (!available_ || editBox_ != 0 || !validateModel(modelPath_) || !hasContactCalibration())) {
            const QSignalBlocker block(enable_);
            enable_->setChecked(false);
            modelValid_=validateModel(modelPath_,&onnxPath_);
            updateAvailability();
            return;
        }
        advanceRevision();
        if (onEnabledChanged) onEnabledChanged(on);
        if (onSettingsChanged) onSettingsChanged();
    });
    initializing_=false;
    connect(camera_,&QComboBox::currentIndexChanged,this,[this]{
        if(!selectCamera(camera_->currentData().toString())){
            const QSignalBlocker block(camera_);camera_->setCurrentIndex(camera_->findData(cameraId_));
        }
    });
    updateAvailability();
}

SwingControls::Box SwingControls::loadBox(const QString& key, const Box& fallback) const {
    const auto values = store_.value(key).toList();
    if (values.size() != 4) return fallback;
    Box box{};
    for (int i = 0; i < 4; ++i) {
        bool valid{};
        box[i] = values[i].toDouble(&valid);
        if (!valid || !std::isfinite(box[i])) return fallback;
    }
    box[2] = std::clamp(box[2], .03, 1.0);
    box[3] = std::clamp(box[3], .03, 1.0);
    box[0] = std::clamp(box[0], 0.0, 1.0 - box[2]);
    box[1] = std::clamp(box[1], 0.0, 1.0 - box[3]);
    return box;
}

void SwingControls::restoreBoxes() {
    const auto saved=loadBox(cameraRoot()+"/pitchBox",{.46,.30,.08,.10});
    // Preserve the selected release point, replacing only the acquisition size.
    // Normalized dimensions keep the same framing at 720p and 1080p.
    pitchBox_={std::clamp(saved[0]+saved[2]/2,.04,.96)-.04,
        std::clamp(saved[1]+saved[3]/2,.05,.95)-.05,.08,.10};
    const Box legacyZone{.40,.52,.20,.32},sz2Zone{.42,.36,.16,.36};
    zoneBox_=loadBox(cameraRoot()+"/zoneBox",cameraId_=="strike-zone-2"?sz2Zone:legacyZone);
    // Recover only the first preview's untouched generic guide. Keep manually
    // positioned guides and every Retro setting intact.
    if(cameraId_=="strike-zone-2" && zoneBox_==legacyZone && !store_.contains(cameraRoot()+"/zoneGuideVersion")) {
        zoneBox_=sz2Zone;store_.setValue(cameraRoot()+"/zoneBox",jsonBox(zoneBox_).toVariantList());
    }
    if(cameraId_=="strike-zone-2")store_.setValue(cameraRoot()+"/zoneGuideVersion",1);
}

QJsonObject SwingControls::settings() const {
    return {{"swing_camera",cameraId_},{"swing_console",console_},{"swing_difficulty",difficultyId_},{"swing_model", modelPath_}, {"swing_confidence", swingConfidencePercent / 100.0},
        {"swing_enabled", enabled()}, {"swing_revision", qint64(revision_)}, {"swing_button", button_->currentData().toInt()},
        {"swing_timing_ms", timing_->value()}, {"swing_lead_ms", lead_->value()}, {"swing_pulse_ms", pulse_->value()},
        {"swing_cooldown_ms", cooldown_->value()}, {"swing_strikes_only", strikesOnly_->isChecked()},
        {"swing_pitch_window", pitchWindow_->isChecked()}, {"swing_pitch_box", jsonBox(pitchBox_)},
        {"swing_zone_box", jsonBox(zoneBox_)}, {"swing_edit_box", editBox_}, {"swing_late_grace_ms", lateGrace_->value()},
        {"swing_pci_enabled", pciEnabled_->isChecked()}, {"swing_pci_snap", pciMode_->currentData().toBool()}, {"swing_pci_x_range", pciXRange_},
        {"swing_pci_y_range", pciYRange_}, {"swing_pci_lead_ms", pciLead_->value()},
        {"swing_pci_smoothing_ms", pciSmoothing_->value()}, {"swing_pci_invert_y", pciInvertY_->isChecked()},
        {"swing_focus_detection", focusDetection_->isChecked()},
        {"swing_pci_capture_delay_ms", pciCaptureDelay_->value()},
        {"swing_pci_x_offset", pciXOffset_->value()}, {"swing_pci_y_offset", pciYOffset_->value()},
        {"swing_pci_squared_response", pciSquaredResponse_->isChecked()},
        {"swing_auto_zone", autoZone_->isChecked()},
        {"swing_contact_enabled",hasContactCalibration()}, {"swing_contact_profile",contactProfile_},
        {"swing_contact_button_baseline",hasContactCalibration() && contactSourceButton_!=contactTargetButton_},
        {"swing_contact_timing_ms",contactTiming_->value()}};
}
bool SwingControls::enabled() const { return available_ && editBox_ == 0 && enable_->isChecked() && hasContactCalibration(); }
bool SwingControls::outputAvailable() const { return enable_->isEnabled(); }
void SwingControls::setOutputEnabled(bool enabled) { enable_->setChecked(enabled); }

void SwingControls::toggleFromController(bool r2Held, bool leftHeld, bool fresh) {
    if (!fresh || !running_) { shortcutReleased_=false; return; }
    if (!leftHeld) { shortcutReleased_=true; return; }
    if (!r2Held || !shortcutReleased_) return;
    // Consume even unavailable/editing presses; holding through recovery must
    // not re-enable output. R2 release alone does not rearm, avoiding repeats
    // from analog trigger noise while D-pad Left stays held.
    shortcutReleased_=false;
    if (enabled() || outputAvailable()) setOutputEnabled(!enabled());
}

void SwingControls::togglePitchBoxFromController(bool r2Held, bool rightHeld, bool fresh) {
    if (!fresh) { pitchShortcutReleased_=false; return; }
    if (!rightHeld) { pitchShortcutReleased_=true; return; }
    if (!r2Held || !pitchShortcutReleased_) return;
    pitchShortcutReleased_=false;
    // Box setup is available before a model/vision session, just like the
    // mouse button. The caller requires the selected MLB script and fresh
    // physical input. Finishing saves the box but never re-arms Auto Swing.
    if (editBox_==1) finishEdit(); else beginEdit(1);
}
QString SwingControls::statusText() const { return status_->text(); }
void SwingControls::advanceRevision() { if (++revision_ == 0) ++revision_; }
void SwingControls::disarm() { enable_->setChecked(false); }

void SwingControls::persist() {
    store_.setValue(cameraRoot()+"/model", modelPath_);
    store_.setValue("swing/confidence", swingConfidencePercent);
    store_.setValue(calibrationRoot()+"/button", button_->currentData());
    store_.setValue("swing/timingMs", timing_->value());
    store_.setValue("swing/leadMs", lead_->value());
    store_.setValue("swing/pulseMs", pulse_->value());
    store_.setValue("swing/lateGraceMs", lateGrace_->value());
    store_.setValue("swing/cooldownMs", cooldown_->value());
    store_.setValue("swing/strikesOnly", strikesOnly_->isChecked());
    store_.setValue("swing/pitchWindow", pitchWindow_->isChecked());
    store_.setValue(cameraRoot()+"/focusDetection", focusDetection_->isChecked());
    store_.setValue("swing/pciEnabled", pciEnabled_->isChecked());
    store_.setValue("swing/pciSnap", pciMode_->currentData().toBool());
    store_.setValue(cameraRoot()+"/pciXRange", pciXRange_);
    store_.setValue(cameraRoot()+"/pciYRange", pciYRange_);
    store_.setValue(cameraRoot()+"/pciXOffset", pciXOffset_->value());
    store_.setValue(cameraRoot()+"/pciYOffset", pciYOffset_->value());
    store_.setValue("swing/pciSquaredResponse", pciSquaredResponse_->isChecked());
    store_.setValue(cameraRoot()+"/autoZone", autoZone_->isChecked());
    persistContactCalibration();
    store_.setValue("swing/pciLeadMs", pciLead_->value());
    store_.setValue("swing/pciCaptureDelayMs", pciCaptureDelay_->value());
    store_.setValue("swing/pciSmoothingMs", pciSmoothing_->value());
    store_.setValue("swing/pciInvertY", pciInvertY_->isChecked());
    if (!editBox_) {
        store_.setValue(cameraRoot()+"/pitchBox", jsonBox(pitchBox_).toVariantList());
        store_.setValue(cameraRoot()+"/zoneBox", jsonBox(zoneBox_).toVariantList());
    }
    store_.sync();
}

void SwingControls::changed(bool reset) {
    if (reset) {
        const bool wasChecked = enable_->isChecked();
        disarm();
        if (!wasChecked) advanceRevision();
    } else {
        advanceRevision();
        if (onLiveSettingsChanged) onLiveSettingsChanged();
    }
    persist();
    if (onSettingsChanged) onSettingsChanged();
}

bool SwingControls::validateModel(const QString& path, QString* onnx) const {
    if (onnx) onnx->clear();
    QFile file(path);
    if (path.isEmpty() || !file.open(QIODevice::ReadOnly) || file.size() > 65536) return false;
    const auto manifest = QJsonDocument::fromJson(file.readAll()).object();
    if (manifest["schema"].toString() != "apollo.aim-model/1") return false;
    bool hasBall = false;
    const auto classes = manifest["classes"].toArray();
    if (classes.isEmpty() || classes.size() > 256) return false;
    for (const auto& item : classes) {
        if (!item.isString() || item.toString().trimmed().isEmpty()) return false;
        const auto name = item.toString().trimmed().toLower();
        hasBall |= name == "ball" || name == "baseball";
    }
    const auto filename = manifest["model"].toString();
    if (!hasBall || filename.isEmpty()) return false;
    const auto model = cv::distributedModelPath(QFileInfo(filename).isAbsolute() ? filename : QDir(QFileInfo(path).absolutePath()).filePath(filename));
    if (!cv::distributedModelFile(model)) return false;
    if (onnx) *onnx = QFileInfo(model).absoluteFilePath();
    return true;
}

void SwingControls::restoreModel() {
    modelPath_=store_.value(cameraRoot()+"/model",store_.value("swing/model")).toString();
    modelValid_=validateModel(modelPath_,&onnxPath_);
    if(modelValid_)return;
    // The shipped detector may be tried on another camera, but its Retro
    // calibration must never be presented as measured for that perspective.
    const QDir bundle(bundleRoot_);
    const auto candidate=bundle.filePath("models/mlb-retro-v4.json");
    QFile supplied(candidate),expected(":/models/mlb-retro-v4.json");
    if(supplied.open(QIODevice::ReadOnly) && supplied.size()<=65536 &&
       expected.open(QIODevice::ReadOnly) && supplied.readAll()==expected.readAll() &&
       QFileInfo(bundle.filePath("models/mlb-retro-v4.ennx")).isFile() && validateModel(candidate,&onnxPath_)) {
        modelPath_=candidate;modelValid_=true;store_.setValue(cameraRoot()+"/model",modelPath_);
    }
}

QString SwingControls::cameraRoot() const {
    // Retain every existing Retro key in place; new cameras have their own
    // geometry/model namespace and cannot migrate a different camera's timing.
    return cameraId_=="retro"?QString("swing"):QString("swing/cameras/")+cameraId_;
}

void SwingControls::restoreCamera() {
    const QSignalBlocker blockButton(button_),blockFocus(focusDetection_),blockAuto(autoZone_),
        blockX(pciXOffset_),blockY(pciYOffset_);
    restoreModel();
    restoreBoxes();
    focusDetection_->setChecked(store_.value(cameraRoot()+"/focusDetection",false).toBool());
    autoZone_->setChecked(store_.value(cameraRoot()+"/autoZone",cameraId_=="strike-zone-2").toBool());
    pciXRange_=std::clamp(store_.value(cameraRoot()+"/pciXRange",85).toInt(),10,150);
    pciYRange_=std::clamp(store_.value(cameraRoot()+"/pciYRange",86).toInt(),10,150);
    pciXOffset_->setValue(store_.value(cameraRoot()+"/pciXOffset",0).toInt());
    pciYOffset_->setValue(store_.value(cameraRoot()+"/pciYOffset",0).toInt());
    findChild<QSlider*>("swingPciXOffsetSlider")->setValue(pciXOffset_->value());
    findChild<QSlider*>("swingPciYOffsetSlider")->setValue(pciYOffset_->value());
    button_->setCurrentIndex(button_->findData(std::clamp(store_.value(calibrationRoot()+"/button",1).toInt(),1,3)));
    restoreContactCalibration();updateBoxSummary();updateConsoleLabels();
}

bool SwingControls::selectCamera(const QString& camera) {
    if(camera!="retro" && camera!="strike-zone-2")return false;
    if(camera==cameraId_)return true;
    if(!isEnabled() || running_ || editBox_)return false;
    persist();disarm();shortcutReleased_=pitchShortcutReleased_=false;
    cameraId_=camera;store_.setValue("swing/camera",cameraId_);
    {const QSignalBlocker block(camera_);camera_->setCurrentIndex(camera_->findData(cameraId_));}
    restoreCamera();changed(true);updateAvailability();return true;
}

bool SwingControls::selectModel(const QString& path) {
    if (!isEnabled() || running_ || editBox_ != 0) return false;
    QString onnx;
    if (!validateModel(path, &onnx)) return false;
    persist(); // Retain this model's calibration before changing selection.
    modelPath_ = QFileInfo(path).absoluteFilePath();
    onnxPath_ = onnx;
    modelValid_ = true;
    restoreContactCalibration();
    changed(true);
    updateAvailability();
    return true;
}

bool SwingControls::selectContactCalibration(const QString& path) {
    if (!loadContactCalibration(path)) return false;
    updateContactControls();
    if (!initializing_) changed(true);
    updateAvailability();
    return true;
}

bool SwingControls::selectManagedModel(const QString& path,const QJsonObject& calibrations){
    if(running_||editBox_||!validateModel(path))return false;
    if(modelPath_==QFileInfo(path).absoluteFilePath()&&managedCalibrations_==calibrations)return true;
    managedCalibrations_=calibrations;
    if(modelPath_!=QFileInfo(path).absoluteFilePath()){
        persist();disarm();modelPath_=QFileInfo(path).absoluteFilePath();modelValid_=validateModel(modelPath_,&onnxPath_);
    }
    restoreContactCalibration();changed(true);updateAvailability();return true;
}

bool SwingControls::hasContactCalibration() const {
    return contactTargetButton_==button_->currentData().toInt() &&
        !contactProfile_.isEmpty() && QFileInfo(contactProfile_).isFile();
}

QString SwingControls::calibrationRoot() const {
    return cameraRoot()+(remotePlay_?"/remotePlay":"/titan");
}
void SwingControls::setConsole(bool xbox) {
    if(remotePlay_ && xbox)return;
    const QString selected=xbox?"xbox":"playstation";
    if(selected==console_)return;
    finishEdit();persist();disarm();shortcutReleased_=pitchShortcutReleased_=false;
    console_=selected;store_.setValue("swing/console",console_);
    updateConsoleLabels();restoreContactCalibration();changed(true);updateAvailability();
}
void SwingControls::setRemotePlay(bool remote) {
    if(remotePlay_==remote) return;
    finishEdit();persist();disarm();shortcutReleased_=pitchShortcutReleased_=false;
    remotePlay_=remote;
    console_=remote?QString("playstation"):store_.value("swing/console","playstation").toString();
    {
        const QSignalBlocker buttonBlock(button_);
        button_->setCurrentIndex(button_->findData(std::clamp(store_.value(calibrationRoot()+"/button",1).toInt(),1,3)));
    }
    updateConsoleLabels();restoreContactCalibration();changed(true);updateAvailability();
}

void SwingControls::updateConsoleLabels() {
    const bool xbox=console_=="xbox";
    button_->setItemText(0,xbox?"A":"X / Cross");
    button_->setItemText(1,xbox?"X":"Square");
    button_->setItemText(2,xbox?"B":"Circle");
    const auto trigger=xbox?QString("RT"):QString("R2");
    const auto stop=xbox?QString("B"):QString("Circle");
    editPitch_->setToolTip(QString("Hold %1 and press D-pad Right to move the fixed 8% x 10% pitching box onto the pitcher's release point with the left stick. Press again to save and finish.").arg(trigger));
    button_->setToolTip(QString("The swing button Apollo will press. Restores its saved timing, or a matching-model timing baseline. Changing it turns Auto Swing off; press %1 + D-pad Left to enable again.").arg(trigger));
    enable_->setToolTip(QString("Hold %1 and press D-pad Left to toggle Auto Swing. Release D-pad Left before toggling again. %2 stops swing and PCI output.").arg(trigger,stop));
    findChild<QLabel*>("swingShortcutHelp")->setText(QString("Hold %1 + D-pad Left: Auto Swing on/off.\nHold %1 + D-pad Right: adjust pitching box / save and finish.\n%2: stop Auto Swing and PCI.").arg(trigger,stop));
    findChild<QLabel*>("swingConsoleHelp")->setText(remotePlay_
        ? "PS5 Remote Play keeps its own timing for each camera. A matching calibration loads automatically when available."
        : "Choose PS5 or Xbox in the Connection panel. Both share Titan timing; configure Titan's output protocol in Gtuner.");
}

QString SwingControls::contactModelKey() const {
    QFile model(modelPath_);
    if (!modelValid_ || !model.open(QIODevice::ReadOnly) || model.size() > 65536) return {};
    return calibrationRoot()+"/calibrations/" + QString::fromLatin1(
        QCryptographicHash::hash(model.readAll(), QCryptographicHash::Sha256).toHex());
}

void SwingControls::persistContactCalibration() {
    store_.remove(calibrationRoot()+"/contactEnabled"); // Calibration is required, not a saved on/off preference.
    store_.setValue(calibrationRoot()+"/contactProfile", contactProfile_);
    if(difficultyId_=="all-star")store_.setValue(calibrationRoot()+"/contactTimingMs", contactTiming_->value());
    if (!contactKey_.isEmpty() && !contactProfile_.isEmpty()) {
        store_.setValue(contactKey_ + "/profile", contactProfile_);
        store_.setValue(contactKey_ + "/buttonBaseline", contactSourceButton_!=contactTargetButton_);
        store_.remove(contactKey_ + "/enabled");
        if(difficultyId_=="all-star")store_.setValue(contactKey_ + "/timingMs", contactTiming_->value());
        else{
            const auto key=contactKey_+"/difficulties/"+difficultyId_;
            store_.setValue(key+"/timingMs",contactTiming_->value());store_.setValue(key+"/profile",contactProfile_);
        }
    }
}

void SwingControls::restoreContactCalibration() {
    const QSignalBlocker blockTiming(contactTiming_);
    contactProfile_.clear();
    contactKey_.clear();
    contactSourceButton_=contactTargetButton_=0;
    contactTiming_->setValue(0);
    contactTiming_->setToolTip("No compatible calibration is equipped for this model and connection.");
    const auto modelKey = contactModelKey();
    if (!modelKey.isEmpty()) {
        const auto key=modelKey+"/buttons/"+QString::number(button_->currentData().toInt());
        auto restore=[&](const QString& sourceKey, bool baseline, bool legacy=false) {
            const auto path=store_.value(sourceKey+(legacy?"/contactProfile":"/profile")).toString();
            if(path.isEmpty() || !loadContactCalibration(path,baseline))return false;
            contactTiming_->setValue(store_.value(sourceKey+(legacy?"/contactTimingMs":"/timingMs"),0).toInt());
            return true;
        };
        if(store_.contains(key+"/profile")) {
            restore(key,store_.value(key+"/buttonBaseline",false).toBool());
        } else {
            std::vector<std::pair<QString,bool>> sources;
            const auto hash=modelKey.section('/',-1);
            auto addRoot=[&](const QString& root) {
                const auto model=root+"/calibrations/"+hash;
                for(int button=1;button<=3;++button)
                    sources.emplace_back(model+"/buttons/"+QString::number(button),false);
                sources.emplace_back(model,false); // Old model-only registry.
                sources.emplace_back(root,true); // Old unkeyed reference.
            };
            addRoot(calibrationRoot());
            if(!remotePlay_ && cameraId_=="retro") {
                const bool xbox=store_.value("swing/titan/legacyPreference").toString()=="xbox";
                const QStringList legacyRoots=xbox?QStringList{"swing/xbox","swing"}:QStringList{"swing","swing/xbox"};
                for(const auto& root:legacyRoots) {
                    // A saved adjustment for this button takes precedence over
                    // borrowing another button's timing, even if it was itself
                    // tuned from a baseline measured with a different button.
                    const auto exact=root+"/calibrations/"+hash+"/buttons/"+QString::number(button_->currentData().toInt());
                    if(contactProfile_.isEmpty())restore(exact,store_.value(exact+"/buttonBaseline",false).toBool());
                    addRoot(root);
                }
            }
            // Prefer measured timing for this button. Only then borrow a
            // same-model reference, retaining its original measurement metadata.
            for(bool baseline:{false,true}) {
                if(!contactProfile_.isEmpty())break;
                for(const auto& [source,legacy]:sources)
                    if(restore(source,baseline,legacy))break;
                if(!contactProfile_.isEmpty())break;
            }
        }
        // Hosted baselines are selected by camera/transport/button and do not
        // replace a user's compatible saved timing adjustment.
        const auto context=cameraId_+(remotePlay_?"-remote-play-":"-titan-")+QString::number(button_->currentData().toInt());
        const auto assigned=managedCalibrations_[context].toString();
        if(contactProfile_.isEmpty()&&!assigned.isEmpty()&&loadContactCalibration(assigned)){
            QFile file(assigned);if(file.open(QIODevice::ReadOnly)&&file.size()<=65536){
                const auto doc=QJsonDocument::fromJson(file.readAll()).object();
                contactTiming_->setValue(std::clamp(doc["default_timing_adjustment_ms"].toInt(),-350,350));
            }
        }
        // Equip the reviewed product default on fresh profiles, or recover a
        // missing/damaged saved copy. The ordinary loader still checks the
        // exact detector-manifest hash and calibration data before accepting it.
        if(cameraId_=="retro" && contactProfile_.isEmpty() && (loadContactCalibration(":/calibrations/mlb-retro-v4.json",true) ||
            loadContactCalibration(":/calibrations/mlb-retro-v4-customer.json",true))) {
            contactTiming_->setValue(store_.value(key+"/timingMs",remotePlay_?40:27).toInt());
            if(!store_.contains("swing/focusDetection")) {
                const QSignalBlocker blockFocus(focusDetection_);
                focusDetection_->setChecked(true);
                store_.setValue("swing/focusDetection",true);
            }
        }
        // The SZ2 reference is a separate Titan/Cross measurement. Never use
        // Retro timing or advertise this untested reference as Remote Play.
        if(cameraId_=="strike-zone-2" && !remotePlay_ && button_->currentData().toInt()==1 && contactProfile_.isEmpty() &&
            (loadContactCalibration(":/calibrations/mlb-strike-zone-2-v4.json") ||
             loadContactCalibration(":/calibrations/mlb-strike-zone-2-v4-customer.json"))) {
            contactTiming_->setValue(store_.value(key+"/timingMs",-35).toInt());
            if(!store_.contains(cameraRoot()+"/focusDetection")) {
                const QSignalBlocker blockFocus(focusDetection_);
                focusDetection_->setChecked(true);store_.setValue(cameraRoot()+"/focusDetection",true);
            }
        }
    }
    if(!contactKey_.isEmpty() && !contactProfile_.isEmpty()){
        // Capture the inherited baseline once before loading a level-specific
        // adjustment, including migration from an older calibration registry.
        if(!store_.contains(contactKey_+"/timingMs"))store_.setValue(contactKey_+"/timingMs",contactTiming_->value());
        const auto key=contactKey_+"/difficulties/"+difficultyId_;
        if(difficultyId_!="all-star" && store_.value(key+"/profile").toString()==contactProfile_)
            contactTiming_->setValue(store_.value(key+"/timingMs",contactTiming_->value()).toInt());
    }
    // The blocked spin-box signal does not synchronize its slider.
    findChild<QSlider*>("swingContactTimingSlider")->setValue(contactTiming_->value());
    updateContactControls();
}

bool SwingControls::loadContactCalibration(const QString& path, bool allowButtonBaseline) {
    QFile file(path),model(modelPath_);
    if(!file.open(QIODevice::ReadOnly) || file.size()>256000 || !model.open(QIODevice::ReadOnly))return false;
    const auto data=file.readAll();
    const auto doc=QJsonDocument::fromJson(data).object();
    const auto sourceConsole=doc["console"].toString();
    const auto samples=doc["samples"].toArray();
    const auto resolution=doc["resolution"].toArray();
    const auto declaredCamera=doc["camera_id"].toString();
    const auto cameraName=doc["camera"].toString().trimmed().toLower().simplified();
    const bool strikeZone2=cameraName=="strike zone 2" || cameraName.startsWith("strike zone 2 -") ||
        cameraName.startsWith("strike zone 2 /") || cameraName=="strike-zone-2";
    if(doc.contains("camera_id") ? declaredCamera!=cameraId_ : (cameraId_=="strike-zone-2")!=strikeZone2)return false;
    if(doc["schema"].toString()!="apollo.swing-contact/1" || samples.size()<3 || samples.size()>100 ||
       doc["button"].toInt()<1 || doc["button"].toInt()>3 || doc["button"].toDouble()!=doc["button"].toInt() ||
       (!allowButtonBaseline && doc["button"].toInt()!=button_->currentData().toInt()) ||
       resolution.size()!=2 || !doc["focus_detection"].isBool() || doc["camera"].toString().trimmed().isEmpty() ||
       doc["model_sha256"].toString()!=QString::fromLatin1(QCryptographicHash::hash(model.readAll(),QCryptographicHash::Sha256).toHex()) ||
       (doc.contains("console") && sourceConsole!="playstation" && sourceConsole!="xbox") ||
       (remotePlay_ && sourceConsole=="xbox") ||
       (!remotePlay_ && doc["transport"].toString()=="remote-play"))return false;
    QStringList ids; std::vector<double> radii,delays;
    for(const auto& dimension:resolution)if(dimension.toInt()<240 || dimension.toInt()>7680 || dimension.toDouble()!=dimension.toInt())return false;
    for(const auto& value:samples) {
        const auto sample=value.toObject();const auto id=sample["pitch_id"].toString();
        const double r=sample["radius_px"].toDouble(-1),d=sample["command_to_contact_ms"].toDouble(-1);
        const double error=sample["radius_uncertainty_px"].toDouble(-1);
        if(id.isEmpty() || ids.contains(id) || !sample["reviewed"].toBool() || !std::isfinite(r) || r<2 || r>resolution[1].toInt()*.1 ||
           !std::isfinite(error) || error<0 || error>r*.1 ||
           !std::isfinite(d) || d<40 || d>1000)return false;
        ids.append(id);radii.push_back(r);delays.push_back(d);
    }
    auto median=[](std::vector<double> values){std::sort(values.begin(),values.end());const auto n=values.size();return (values[(n-1)/2]+values[n/2])/2;};
    const double radius=median(radii),delay=median(delays);
    for(double r:radii)if(std::abs(r-radius)>radius*.1)return false;
    for(double d:delays)if(std::abs(d-delay)>50)return false;
    if (doc.contains("pci_plane")) {
        const auto plane=doc["pci_plane"].toObject();
        const double r=plane["radius_px"].toDouble(-1);
        if (!plane["reviewed"].toBool() || plane["sample_count"].toInt()<6 || plane["validation_count"].toInt()<3 ||
            plane["sample_count"].toDouble()!=plane["sample_count"].toInt() ||
            plane["validation_count"].toDouble()!=plane["validation_count"].toInt() ||
            !std::isfinite(r) || r<radius*.75 || r>radius*1.5) return false;
    }
    // Own a durable copy instead of depending on a download/artifact path.
    // Content addressing retains earlier references without overwriting them.
    const auto directory=QDir(QFileInfo(store_.fileName()).absolutePath()).filePath("calibrations/mlb/saved");
    if (!QDir().mkpath(directory)) return false;
    const auto savedPath=QDir(directory).filePath(QString::fromLatin1(
        QCryptographicHash::hash(data,QCryptographicHash::Sha256).toHex())+".json");
    QFile existing(savedPath);
    const bool identical=existing.open(QIODevice::ReadOnly) && existing.readAll()==data;
    existing.close();
    if (!identical) {
        QSaveFile saved(savedPath);
        if (!saved.open(QIODevice::WriteOnly) || saved.write(data)!=data.size() || !saved.commit()) return false;
    }
    contactProfile_=savedPath;
    contactSourceButton_=doc["button"].toInt();
    contactTargetButton_=button_->currentData().toInt();
    contactKey_=calibrationRoot()+"/calibrations/"+doc["model_sha256"].toString()+"/buttons/"+QString::number(contactTargetButton_);
    const auto sourceName=button_->itemText(button_->findData(contactSourceButton_));
    const auto provenance=remotePlay_ && doc["transport"].toString()!="remote-play"
        ? QString("Imported timing baseline — not measured for Remote Play. Tune it with practice pitches; Titan timing remains unchanged.")
        : !remotePlay_ && !sourceConsole.isEmpty() && sourceConsole!=console_
        ? QString("Shared Titan baseline measured on %1. Confirm timing with practice pitches on this console; its measurements are retained unchanged.")
            .arg(sourceConsole=="playstation"?"PlayStation":"Xbox")
        : contactSourceButton_==contactTargetButton_
        ? QString("Measured %1 calibration - restores automatically for this model and button.").arg(sourceName)
        : QString("%1 timing baseline from %2 - not measured for %1. Tune Calibrated timing adjustment with practice pitches. Changes here do not change %2 timing.").arg(button_->currentText(),sourceName);
    contactTiming_->setToolTip(QString("Negative swings earlier; positive later. Saved separately for each difficulty, connection and swing button.\n")+provenance+QString("\n%1 reviewed source pitches | %2 | %3 x %4\nReference radius %5 px; source button + capture interval %6 ms. Keep this camera and capture mode.")
        .arg(samples.size()).arg(doc["camera"].toString()).arg(resolution[0].toInt()).arg(resolution[1].toInt())
        .arg(radius,0,'f',1).arg(delay,0,'f',0));
    return true;
}

void SwingControls::updateContactControls() {
    const bool calibrated=hasContactCalibration();
    for(auto* spin:{timing_,lead_,pciLead_,pciCaptureDelay_}) {
        spin->setEnabled(false); // Legacy clock controls cannot bypass required calibration.
        if(auto* slider=findChild<QSlider*>(spin->objectName()+"Slider"))slider->setEnabled(false);
    }
    contactTiming_->setEnabled(calibrated);
    if(auto* slider=findChild<QSlider*>("swingContactTimingSlider"))slider->setEnabled(calibrated);
}

void SwingControls::setAvailability(bool running, bool available, const QString& reason) {
    const bool filesPresent = modelValid_ && QFileInfo(modelPath_).isFile() && QFileInfo(onnxPath_).isFile();
    const bool nextAvailable = executionAvailable_ && running && available && filesPresent && hasContactCalibration();
    if (running_ == running && transportAvailable_ == available && availabilityReason_ == reason && available_ == nextAvailable) return;
    running_ = running;
    transportAvailable_ = available;
    availabilityReason_ = reason;
    updateAvailability();
}

void SwingControls::updateAvailability() {
    camera_->setEnabled(!running_ && editBox_==0);
    available_ = executionAvailable_ && running_ && transportAvailable_ && modelValid_ && QFileInfo(modelPath_).isFile() && QFileInfo(onnxPath_).isFile() && hasContactCalibration();
    if (!available_ || editBox_) disarm();
    enable_->setEnabled(available_ && editBox_ == 0);
    if (!executionAvailable_) setStatus(executionReason_);
    else if (editBox_) setStatus("Box setup active. Auto Swing is off until you finish and enable it again.");
    else if (!modelValid_ || !QFileInfo(onnxPath_).isFile()) setStatus(managedModels_?"Press Start MLB vision to prepare the approved ball model automatically.":"The equipped ball model is missing or invalid. Restore its files before enabling Auto Swing. You can set up the boxes now.");
    else if (!hasContactCalibration()) setStatus(cameraId_=="strike-zone-2"
        ? "Strike Zone 2 needs a reviewed timing calibration for this camera, model and connection. Start vision to test detection and set the boxes; Auto Swing remains off."
        : "Equipped calibration unavailable for this model or connection. Restore the matching model and calibration in an Apollo update. Detection and box setup are still available.");
    else if (!running_) setStatus("Model and calibration ready. Start vision, then enable Auto Swing.");
    else if (!transportAvailable_) setStatus(availabilityReason_);
    else if (!enabled()) setStatus("Auto Swing off. Check your boxes and timing, then enable when ready.");
}

void SwingControls::setExecutionAvailability(bool available,const QString& reason) {
    if(executionAvailable_==available && executionReason_==reason)return;
    executionAvailable_=available;executionReason_=reason;updateAvailability();
}

void SwingControls::setStatus(const QString& value) {
    if (status_->text() != value) status_->setText(value);
}

void SwingControls::setRuntimeStatus(const QString& value) {
    // Per-frame preview text must not hide the reason the output control is
    // disabled, such as missing calibration or unavailable script access.
    if(enable_->isEnabled()) setStatus(value);
    else updateAvailability();
}

void SwingControls::beginEdit(int box) {
    if (box != 1 && box != 2) return;
    const bool wasChecked = enable_->isChecked();
    disarm();
    if (!wasChecked) advanceRevision();
    editBox_ = box;
    editPitch_->setChecked(box == 1);
    editZone_->setChecked(box == 2);
    done_->setEnabled(true);
    editHelp_->setText(box==1
        ? "Move the fixed pitching box onto the pitcher's release point with the left stick. Its size stays 8% x 10%; the right stick does not resize it. The last aligned strike zone is kept. Press R2 / RT + D-pad Right again or Done to save."
        : "Editing strike zone. Left stick: move. Right stick: resize (right/down grows, left/up shrinks). Done saves the boxes.");
    pendingBoxUpdate_ = false;
    boxUpdateTimer_.invalidate();
    updateAvailability();
    if (onSettingsChanged) onSettingsChanged();
}

void SwingControls::finishEdit() {
    if (!editBox_) return;
    editBox_ = 0;
    editPitch_->setChecked(false);
    editZone_->setChecked(false);
    done_->setEnabled(false);
    pendingBoxUpdate_ = false;
    advanceRevision();
    persist();
    updateBoxSummary();
    editHelp_->setText("Boxes saved. Choose an area to adjust it again. Auto Swing stays off until you enable it.");
    updateAvailability();
    if (onSettingsChanged) onSettingsChanged();
}

void SwingControls::updateBoxSummary() {
    auto describe = [](const Box& box) {
        return QString("%1%, %2% · %3% × %4%")
            .arg(qRound(box[0] * 100)).arg(qRound(box[1] * 100)).arg(qRound(box[2] * 100)).arg(qRound(box[3] * 100));
    };
    boxSummary_->setText("Pitching box: " + describe(pitchBox_) +
        (autoZone_->isChecked() ? "\nStrike zone: automatic from game; see the cyan box in Live view. Manual box sets the search area."
                               : "\nStrike zone: " + describe(zoneBox_)));
}

void SwingControls::flushBoxUpdate() {
    if (!pendingBoxUpdate_ || (boxUpdateTimer_.isValid() && boxUpdateTimer_.elapsed() < 50)) return;
    pendingBoxUpdate_ = false;
    boxUpdateTimer_.restart();
    updateBoxSummary();
    if (onSettingsChanged) onSettingsChanged();
}

void SwingControls::adjustFromController(float lx, float ly, float rx, float ry, double dtSeconds) {
    if (!editBox_ || !std::isfinite(dtSeconds) || dtSeconds <= 0) return;
    const double dt = std::min(dtSeconds, .05);
    const double moveX = axis(lx), moveY = axis(ly), sizeX = editBox_==2?axis(rx):0, sizeY = editBox_==2?axis(ry):0;
    if (moveX == 0 && moveY == 0 && sizeX == 0 && sizeY == 0) { flushBoxUpdate(); return; }
    auto& box = editBox_ == 1 ? pitchBox_ : zoneBox_;
    const auto before = box;
    double centerX = box[0] + box[2] / 2 + moveX * .30 * dt;
    double centerY = box[1] + box[3] / 2 + moveY * .30 * dt;
    box[2] = std::clamp(box[2] + sizeX * .40 * dt, .03, 1.0);
    box[3] = std::clamp(box[3] + sizeY * .40 * dt, .03, 1.0);
    centerX = std::clamp(centerX, box[2] / 2, 1.0 - box[2] / 2);
    centerY = std::clamp(centerY, box[3] / 2, 1.0 - box[3] / 2);
    if(moveX!=0 || sizeX!=0)box[0] = centerX - box[2] / 2;
    if(moveY!=0 || sizeY!=0)box[1] = centerY - box[3] / 2;
    pendingBoxUpdate_ |= before != box;
    flushBoxUpdate();
}
} // namespace apollo::app
