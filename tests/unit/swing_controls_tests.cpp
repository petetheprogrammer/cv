#include "app/swing_controls.h"
#include "mlb/contact.h"
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QLabel>
#include <QJsonArray>
#include <QJsonDocument>
#include <QPushButton>
#include <QSettings>
#include <QSlider>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QWheelEvent>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>

namespace {
void check(bool value, const char* message) {
    if (!value) { std::cerr << message << '\n'; std::exit(1); }
}
void write(const QString& path, const QByteArray& contents) {
    QFile file(path);
    check(file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size(), "write fixture");
}
QJsonArray box(const apollo::app::SwingControls& controls, const char* key) {
    return controls.settings()[QString::fromLatin1(key)].toArray();
}
void bounded(const QJsonArray& values) {
    check(values.size() == 4, "box has four coordinates");
    const double x = values[0].toDouble(), y = values[1].toDouble(), w = values[2].toDouble(), h = values[3].toDouble();
    check(std::isfinite(x) && std::isfinite(y) && std::isfinite(w) && std::isfinite(h), "box coordinates finite");
    check(x >= 0 && y >= 0 && w >= .03 && h >= .03 && w <= 1 && h <= 1 && x + w <= 1.00000001 && y + h <= 1.00000001,
        "normalized box remains inside image with minimum size");
}
}

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    QTemporaryDir temporary;
    check(temporary.isValid(), "temporary workspace available");
    QFile equipped(":/calibrations/mlb-retro-v4.json");
    check(equipped.open(QIODevice::ReadOnly), "default calibration is embedded in the executable");
    const auto equippedJson=QJsonDocument::fromJson(equipped.readAll()).object();
    const auto equippedHash=equippedJson["model_sha256"].toString();
    QString calibrationError;
    const auto measured=apollo::mlb::Calibration::read(equippedJson,equippedHash,calibrationError);
    check(measured && measured->matches(1920,1080,true,1,false) &&
        std::abs(measured->commandMs-214.9057)<.0001 &&
        measured->pciRadius && std::abs(*measured->pciRadius-14.568920381400016)<.0001,
        "equipped calibration preserves the reviewed contact clock and PCI plane");
    check(!apollo::mlb::Calibration::read(equippedJson,QString(64,'a'),calibrationError) &&
        !measured->matches(1280,720,true,1,false) && !measured->matches(1920,1080,false,1,false) &&
        !measured->matches(1920,1080,true,2,false),
        "equipped calibration retains native model, capture and button validation");
    QFile publicModel(":/models/mlb-retro-v4.json"), publicCalibration(":/calibrations/mlb-retro-v4-customer.json");
    check(publicModel.open(QIODevice::ReadOnly) && publicCalibration.open(QIODevice::ReadOnly), "public model metadata and calibration embedded");
    const auto publicBytes = publicModel.readAll();
    auto publicCalibrationJson = QJsonDocument::fromJson(publicCalibration.readAll()).object();
    check(publicCalibrationJson["model_sha256"].toString() == QString::fromLatin1(QCryptographicHash::hash(publicBytes,QCryptographicHash::Sha256).toHex()),
        "customer calibration binds to the exact public manifest");
    publicCalibrationJson["model_sha256"] = equippedHash;
    check(publicCalibrationJson == equippedJson, "public metadata removes owner paths without changing any calibration measurement or default");
    {
        const auto bundle = temporary.path()+"/customer";
        check(QDir().mkpath(bundle+"/models"), "create isolated customer model fixture");
        write(bundle+"/models/mlb-retro-v4.json",publicBytes);
        // Native selection only checks identity and presence. Authenticated
        // decryption and licensed key issuance have separate regression suites.
        write(bundle+"/models/mlb-retro-v4.ennx","encrypted fixture; never run inference");
        QSettings fresh(temporary.path()+"/customer.ini",QSettings::IniFormat);
        fresh.setValue("swing/console","xbox");
        apollo::app::SwingControls controls(fresh,nullptr,bundle);
        check(controls.settings()["swing_pci_x_range"].toInt()==85 &&
            controls.settings()["swing_pci_y_range"].toInt()==86 &&
            !controls.findChild<QWidget*>("swingPciX") && !controls.findChild<QWidget*>("swingPciY") &&
            !controls.findChild<QWidget*>("swingPciXSlider") && !controls.findChild<QWidget*>("swingPciYSlider"),
            "fresh customer uses equipped PCI ranges without range controls");
        check(fresh.value("swing/model").toString()==bundle+"/models/mlb-retro-v4.json" &&
            controls.settings()["swing_contact_enabled"].toBool() && controls.settings()["swing_contact_timing_ms"].toInt()==27 &&
            controls.settings()["swing_focus_detection"].toBool() && !controls.enabled(),
            "fresh Xbox customer equips the encrypted model and calibration without arming output");
        check(controls.selectCamera("strike-zone-2") && controls.settings()["swing_contact_enabled"].toBool() &&
            controls.settings()["swing_contact_timing_ms"].toInt()==-35 && controls.settings()["swing_focus_detection"].toBool() &&
            !controls.enabled(),"fresh encrypted-model customer equips separate focused SZ2 Titan calibration while disarmed");
        QFile sz2Reference(controls.settings()["swing_contact_profile"].toString());
        check(sz2Reference.open(QIODevice::ReadOnly) && QJsonDocument::fromJson(sz2Reference.readAll()).object()["pci_plane"].isObject(),
            "SZ2 customer default includes its independently reviewed PCI placement reference");
        controls.setRemotePlay(true);
        check(!controls.settings()["swing_contact_enabled"].toBool() && !controls.enabled(),"SZ2 Titan default cannot unlock uncalibrated Remote Play");
        controls.setRemotePlay(false);
        check(controls.settings()["swing_contact_timing_ms"].toInt()==-35 && controls.selectCamera("retro") &&
            controls.settings()["swing_contact_timing_ms"].toInt()==27,"camera round trip preserves distinct Retro and SZ2 baselines");
        controls.setRemotePlay(true);
        check(controls.settings()["swing_contact_timing_ms"].toInt()==40 && !controls.enabled(),
            "customer model keeps Remote Play timing separate");
        controls.setAvailability(true,true,{});
        controls.setExecutionAvailability(false,"Auto Swing license required");
        controls.setOutputEnabled(true);
        check(!controls.outputAvailable() && !controls.enabled(),"equipped customer model does not bypass licensing");
        QSettings preserved(temporary.path()+"/preserved.ini",QSettings::IniFormat);
        write(temporary.path()+"/custom.json",publicBytes);
        write(temporary.path()+"/mlb-retro-v4.ennx","custom encrypted fixture");
        preserved.setValue("swing/model",temporary.path()+"/custom.json");
        apollo::app::SwingControls custom(preserved,nullptr,bundle);
        check(preserved.value("swing/model").toString()==temporary.path()+"/custom.json","valid saved owner model remains selected");
        write(bundle+"/models/mlb-retro-v4.json",publicBytes+" ");
        QSettings altered(temporary.path()+"/altered.ini",QSettings::IniFormat);
        apollo::app::SwingControls rejected(altered,nullptr,bundle);
        check(altered.value("swing/model").toString().isEmpty() && !rejected.settings()["swing_contact_enabled"].toBool(),
            "automatic selection refuses altered customer metadata");
        write(bundle+"/models/mlb-retro-v4.json",publicBytes);
        check(QFile::remove(bundle+"/models/mlb-retro-v4.ennx"),"remove isolated encrypted fixture");
        write(bundle+"/models/mlb-retro-v4.onnx","plaintext fixture");
        QSettings missing(temporary.path()+"/missing.ini",QSettings::IniFormat);
        apollo::app::SwingControls noFallback(missing,nullptr,bundle);
        check(missing.value("swing/model").toString().isEmpty(),"automatic customer selection never falls back to plaintext");
    }
    if(argc==3 && QString::fromLocal8Bit(argv[1])=="--customer-bundle") {
        QSettings fresh(temporary.path()+"/real-customer.ini",QSettings::IniFormat);
        fresh.setValue("swing/console","xbox");
        apollo::app::SwingControls controls(fresh,nullptr,QString::fromLocal8Bit(argv[2]));
        check(controls.settings()["swing_contact_enabled"].toBool() &&
            controls.settings()["swing_focus_detection"].toBool() && !controls.enabled(),
            "real bundle equips customer model and calibration on a fresh Xbox profile");
        controls.setExecutionAvailability(false,"Auto Swing license required");
        controls.setAvailability(true,true,{});controls.setOutputEnabled(true);
        check(!controls.outputAvailable() && !controls.enabled(),"real bundle remains disarmed without a run lease");
    }
    // Optional local acceptance with the owner's already-installed detector.
    // Never execute/copy model weights, alter the real profile, or commit its
    // private manifest just to reproduce the production SHA-256 in a fixture.
    if(argc==2) {
        QSettings defaultsStore(temporary.path()+"/equipped.ini",QSettings::IniFormat);
        defaultsStore.setValue("swing/model",QString::fromLocal8Bit(argv[1]));
        apollo::app::SwingControls ready(defaultsStore);
        auto* adjustment=ready.findChild<QSpinBox*>("swingContactTiming");
        check(ready.settings()["swing_contact_enabled"].toBool() && adjustment->value()==27 &&
            ready.settings()["swing_focus_detection"].toBool() && !ready.enabled(),
            "fresh matching model automatically equips its focused calibration and Titan default");
        ready.setAvailability(true,true,{});
        check(ready.outputAvailable() && !ready.enabled(),"equipped default makes output available without arming");
        adjustment->setValue(19);
        ready.setRemotePlay(true);
        check(ready.settings()["swing_contact_enabled"].toBool() && adjustment->value()==40 && !ready.enabled(),
            "fresh Remote Play automatically equips its separate default timing");
        adjustment->setValue(43);
        ready.setRemotePlay(false);
        check(adjustment->value()==19 && !ready.enabled(),"Remote Play preserves customized Titan timing");
        ready.setRemotePlay(true);
        auto* buttons=ready.findChild<QComboBox*>("swingButton");
        buttons->setCurrentIndex(buttons->findData(2));adjustment->setValue(11);
        buttons->setCurrentIndex(buttons->findData(1));
        check(adjustment->value()==43 && !ready.enabled(),"equipped calibration preserves per-button tuning");
        apollo::app::SwingControls restarted(defaultsStore);
        restarted.setRemotePlay(true);
        check(restarted.settings()["swing_contact_enabled"].toBool() &&
            restarted.settings()["swing_contact_timing_ms"].toInt()==43 && !restarted.enabled(),
            "equipped default and adjusted Remote Play timing survive restart");
        const auto saved=restarted.settings()["swing_contact_profile"].toString();
        write(saved,"corrupted calibration");
        apollo::app::SwingControls repaired(defaultsStore);repaired.setRemotePlay(true);
        check(repaired.settings()["swing_contact_enabled"].toBool() &&
            repaired.settings()["swing_contact_timing_ms"].toInt()==43 && !repaired.enabled(),
            "damaged equipped copy is repaired from the embedded default without resetting tuning");
        check(QFile::remove(saved),"remove only the isolated saved calibration");
        apollo::app::SwingControls recovered(defaultsStore);
        check(recovered.settings()["swing_contact_enabled"].toBool() &&
            recovered.settings()["swing_contact_timing_ms"].toInt()==19,
            "missing equipped copy is recreated while preserving Titan tuning");
        recovered.setConsole(true);
        recovered.setAvailability(true,true,{});
        check(recovered.settings()["swing_contact_enabled"].toBool() && recovered.outputAvailable() && !recovered.enabled() &&
            recovered.settings()["swing_contact_timing_ms"].toInt()==19,
            "Xbox labels use the same equipped Titan calibration and tuning without arming");
        check(recovered.findChild<QSpinBox*>("swingContactTiming")->toolTip().contains("measured on PlayStation"),
            "shared default retains its PlayStation measurement provenance");
        recovered.setOutputEnabled(true);
        check(recovered.enabled(),"equipped Titan default permits deliberate Xbox output once other guards pass");
        recovered.setExecutionAvailability(false,"Auto Swing license unavailable");
        recovered.setRuntimeStatus("Detection preview. Auto Swing off.");recovered.setOutputEnabled(true);
        check(!recovered.outputAvailable() && !recovered.enabled() && recovered.statusText()=="Auto Swing license unavailable",
            "equipped calibration cannot bypass or hide script licensing");
        QSettings freshXboxStore(temporary.path()+"/fresh-xbox.ini",QSettings::IniFormat);
        freshXboxStore.setValue("swing/model",QString::fromLocal8Bit(argv[1]));
        freshXboxStore.setValue("swing/console","xbox");
        apollo::app::SwingControls freshXbox(freshXboxStore);
        freshXbox.setAvailability(true,true,{});
        check(freshXbox.outputAvailable() && !freshXbox.enabled() &&
            freshXbox.settings()["swing_contact_timing_ms"].toInt()==27 &&
            freshXbox.findChild<QComboBox*>("swingButton")->currentText()=="A",
            "fresh Xbox startup equips the shared Titan default without a prior PlayStation setup");
        std::cout << "Installed Retro model default acceptance passed\n";
    }
    QSettings store(temporary.path() + "/cv.ini", QSettings::IniFormat);
    store.setValue("swing/enabled", true);
    store.setValue("swing/pciXRange",72);
    store.setValue("swing/pciYRange",93);
    apollo::app::SwingControls controls(store);
    auto* enabled = controls.findChild<QCheckBox*>("swingEnabled");
    auto* pitch = controls.findChild<QPushButton*>("swingEditPitch");
    auto* zone = controls.findChild<QPushButton*>("swingEditZone");
    auto* done = controls.findChild<QPushButton*>("swingEditDone");
    auto* button = controls.findChild<QComboBox*>("swingButton");
    const auto defaults = controls.settings();
    check(!controls.enabled() && !enabled->isEnabled() && !store.contains("swing/enabled"), "starts disarmed even if old state was enabled");
    controls.setOutputEnabled(true);
    check(!controls.enabled() && !controls.outputAvailable(), "Live-view enable uses the model and transport guards");
    check(defaults["swing_model"].toString().isEmpty() && defaults["swing_confidence"].toDouble() == .04 &&
        defaults["swing_button"].toInt() == 1 && defaults["swing_timing_ms"].toInt() == 0 &&
        defaults["swing_lead_ms"].toInt() == 120 && defaults["swing_pulse_ms"].toInt() == 350 && defaults["swing_late_grace_ms"].toInt() == 75 &&
        defaults["swing_cooldown_ms"].toInt() == 2500 && defaults["swing_strikes_only"].toBool() &&
        defaults["swing_pitch_window"].toBool(), "worker contract defaults");
    check(box(controls, "swing_pitch_box") == QJsonArray{.46, .30, .08, .10} &&
        box(controls, "swing_zone_box") == QJsonArray{.40, .52, .20, .32}, "default calibration boxes");
    {
        QSettings legacy(temporary.path()+"/fixed-box.ini",QSettings::IniFormat);
        legacy.setValue("swing/pitchBox",QVariantList{.30,.20,.30,.40});
        apollo::app::SwingControls fixed(legacy);
        const auto normalized=box(fixed,"swing_pitch_box");
        check(std::abs(normalized[0].toDouble()+.04-.45)<1e-12 &&
            std::abs(normalized[1].toDouble()+.05-.40)<1e-12 && normalized[2]==.08 && normalized[3]==.10,
            "legacy pitching box keeps its release-point center while adopting the fixed compact dimensions");
        legacy.setValue("swing/camera","strike-zone-2");
        legacy.setValue("swing/cameras/strike-zone-2/zoneBox",QVariantList{.40,.52,.20,.32});
        apollo::app::SwingControls migrated(legacy);
        check(box(migrated,"swing_zone_box")==QJsonArray{.42,.36,.16,.36},
            "untouched first-preview SZ2 guide moves up to include the real HUD top border");
        legacy.setValue("swing/cameras/strike-zone-2/zoneBox",QVariantList{.3,.2,.2,.4});
        apollo::app::SwingControls customized(legacy);
        check(box(customized,"swing_zone_box")==QJsonArray{.3,.2,.2,.4},"manually positioned new-camera guide is preserved");
    }
    controls.setAvailability(true, true, {});
    enabled->setChecked(true);
    check(!controls.enabled() && !enabled->isChecked(), "model-less calibration cannot enable swing output");
    pitch->click();
    check(controls.editBox() == 1 && done->isEnabled(), "pitch calibration allowed without model");
    const auto before = box(controls, "swing_pitch_box");
    controls.adjustFromController(.18f, -.18f, .1f, 0, .05);
    check(box(controls, "swing_pitch_box") == before, "controller deadzone ignores drift");
    controls.adjustFromController(1, 0, 0, 0, 10.0);
    const auto shifted = box(controls, "swing_pitch_box");
    check(shifted[0].toDouble() > before[0].toDouble() && shifted[0].toDouble() - before[0].toDouble() <= .015001,
        "large frame gap is bounded instead of jumping box");
    controls.adjustFromController(0, 0, 1, 1, .05);
    check(box(controls, "swing_pitch_box")==shifted, "right stick cannot resize or drift the fixed pitching box");
    const auto valid = box(controls, "swing_pitch_box");
    controls.adjustFromController(1, 1, 1, 1, std::numeric_limits<double>::infinity());
    controls.adjustFromController(1, 1, 1, 1, -1);
    controls.adjustFromController(std::numeric_limits<float>::quiet_NaN(), 0, 0, 0, .05);
    check(box(controls, "swing_pitch_box") == valid, "nonfinite axes and invalid intervals ignored");
    int updates = 0;
    controls.onSettingsChanged = [&] { ++updates; };
    QElapsedTimer elapsed;
    elapsed.start();
    for (int index = 0; index < 400; ++index) controls.adjustFromController(1, 1, -1, -1, .05);
    bounded(box(controls, "swing_pitch_box"));
    check(updates <= elapsed.elapsed() / 50 + 2, "controller config notifications are limited to twenty per second");
    check(!store.contains("swing/pitchBox"), "moving boxes does not write settings repeatedly");
    done->click();
    const auto savedBox = box(controls, "swing_pitch_box");
    check(controls.editBox() == 0 && !controls.enabled() && store.value("swing/pitchBox").toList() == savedBox.toVariantList(),
        "Done persists normalized box and leaves output off");
    controls.adjustFromController(-1, -1, 1, 1, .05);
    check(box(controls, "swing_pitch_box") == savedBox, "sticks do not edit outside calibration mode");

    const auto model = temporary.path() + "/ball.json";
    write(temporary.path() + "/ball.onnx", "model fixture, never executed");
    write(model, R"({"schema":"apollo.aim-model/1","model":"ball.onnx","classes":["baseball","batter"]})");
    check(!controls.selectModel(model), "model cannot switch while worker running");
    controls.setAvailability(false, false, {});
    check(controls.selectModel(model), "Apollo baseball model accepted");
    check(!controls.findChild<QWidget*>("swingModel") && !controls.findChild<QPushButton*>("swingBrowseModel") &&
        !controls.findChild<QWidget*>("swingContactBrowse") && !controls.findChild<QWidget*>("swingContactSummary"),
        "equipped model and calibration have no path field, picker or import summary in script controls");
    check(!controls.findChild<QWidget*>("swingConfidence") &&
        !controls.findChild<QWidget*>("swingConfidenceSlider"),
        "equipped confidence has no customer spin box or slider");
    for(int percent : {1, 4, 35, 95}) {
        store.setValue("swing/confidence",percent);
        apollo::app::SwingControls reopened(store);
        check(reopened.settings()["swing_confidence"].toDouble()==.04 &&
            store.value("swing/confidence").toInt()==4 &&
            reopened.settings()["swing_model"].toString()==model,
            "upgrade replaces saved confidence while preserving the equipped model");
        reopened.setConsole(true);
        reopened.setRemotePlay(true);
        check(reopened.settings()["swing_confidence"].toDouble()==.04 && !reopened.enabled(),
            "console and connection changes retain four percent without arming output");
        store.setValue("swing/confidence",95);
        check(reopened.settings()["swing_confidence"].toDouble()==.04,
            "external legacy settings cannot change the active threshold");
    }
    controls.setRemotePlay(true);
    controls.setRemotePlay(false);
    check(store.value("swing/confidence").toInt()==4 && controls.settings()["swing_confidence"].toDouble()==.04,
        "normal settings persistence keeps the equipped confidence");
    const auto invalid = temporary.path() + "/invalid.json";
    write(invalid, R"({"schema":"apollo.aim-model/1","model":"ball.onnx","classes":["enemy"]})");
    check(!controls.selectModel(invalid), "unrelated detector rejected");
    write(invalid, R"({"schema":"apollo.aim-model/1","model":"missing.onnx","classes":["ball"]})");
    check(!controls.selectModel(invalid), "missing ONNX rejected");
    write(invalid, R"({"schema":"other","model":"ball.onnx","classes":["ball"]})");
    check(!controls.selectModel(invalid), "invalid manifest schema rejected");
    controls.setAvailability(true, true, {});
    controls.setOutputEnabled(true);
    check(!controls.enabled() && !controls.outputAvailable() && controls.statusText().contains("calibration unavailable"),
        "a ready model and Titan cannot arm Auto Swing without calibration");
    controls.setRuntimeStatus("Detection preview. Auto Swing off.");
    check(controls.statusText().contains("calibration unavailable"),"preview cannot mask missing calibration for an unknown model");
    check(!controls.findChild<QCheckBox*>("swingContactEnabled"),"required calibration has no on/off control");
    {
        QFile manifest(model);check(manifest.open(QIODevice::ReadOnly),"read initial fixture binding");
        const auto hash=QString::fromLatin1(QCryptographicHash::hash(manifest.readAll(),QCryptographicHash::Sha256).toHex());
        QJsonArray references;
        for(int i=0;i<3;++i)references.append(QJsonObject{{"pitch_id",QString::number(i)},{"reviewed",true},
            {"radius_px",12.0},{"radius_uncertainty_px",.3},{"command_to_contact_ms",215}});
        QJsonObject calibration{{"schema","apollo.swing-contact/1"},{"model_sha256",hash},{"camera","Retro"},
            {"resolution",QJsonArray{1920,1080}},{"focus_detection",false},{"button",1},{"samples",references}};
        const auto path=temporary.path()+"/initial-contact.json";
        write(path,QJsonDocument(calibration).toJson());
        check(controls.selectContactCalibration(path) && controls.outputAvailable() && !controls.enabled(),
            "adding required calibration makes output available without arming it");
    }
    {
        // A new swing button may start with the existing measured clock, but
        // source provenance and per-button adjustments must remain independent.
        QSettings buttonStore(temporary.path()+"/button-profiles.ini",QSettings::IniFormat);
        buttonStore.setValue("swing/model",model);
        buttonStore.setValue("swing/contactProfile",temporary.path()+"/initial-contact.json");
        buttonStore.setValue("swing/contactTimingMs",14);
        apollo::app::SwingControls profiles(buttonStore);
        profiles.setAvailability(true,true,{});
        auto* selection=profiles.findChild<QComboBox*>("swingButton");
        auto* adjustment=profiles.findChild<QSpinBox*>("swingContactTiming");
        const auto crossProfile=profiles.settings()["swing_contact_profile"].toString();
        profiles.setOutputEnabled(true);
        selection->setCurrentIndex(selection->findData(2));
        check(!profiles.enabled() && profiles.outputAvailable() &&
            profiles.settings()["swing_contact_enabled"].toBool() &&
            profiles.settings()["swing_contact_button_baseline"].toBool() &&
            profiles.settings()["swing_contact_profile"].toString()==crossProfile && adjustment->value()==14,
            "Square borrows existing timing explicitly and requires re-enabling after button change");
        check(adjustment->toolTip().contains("not measured for Square"),
            "timing tooltip distinguishes borrowed Square timing from reviewed Square measurements");
        profiles.setOutputEnabled(true);check(profiles.enabled(),"Square baseline is usable");
        adjustment->setValue(-8);
        selection->setCurrentIndex(selection->findData(1));
        check(adjustment->value()==14 && !profiles.settings()["swing_contact_button_baseline"].toBool() && !profiles.enabled(),
            "returning to X restores its measured calibration and original adjustment");
        selection->setCurrentIndex(selection->findData(2));
        check(adjustment->value()==-8 && profiles.findChild<QSlider*>("swingContactTimingSlider")->value()==-8,
            "Square restores its own fine adjustment and slider");
        apollo::app::SwingControls restarted(buttonStore);
        check(restarted.settings()["swing_button"].toInt()==2 &&
            restarted.settings()["swing_contact_timing_ms"].toInt()==-8 &&
            restarted.settings()["swing_contact_button_baseline"].toBool() && !restarted.enabled(),
            "restart restores Square baseline provenance and tuning without enabling output");
        QFile measuredSource(crossProfile);check(measuredSource.open(QIODevice::ReadOnly),"read source calibration");
        auto measured=QJsonDocument::fromJson(measuredSource.readAll()).object();
        check(measured["button"].toInt()==1,"borrowing never changes the actual calibration measurement");
        measured["button"]=2;
        const auto squareFixture=temporary.path()+"/square-measured-fixture.json";
        write(squareFixture,QJsonDocument(measured).toJson());
        check(profiles.selectContactCalibration(squareFixture) && !profiles.settings()["swing_contact_button_baseline"].toBool(),
            "importing measured Square data replaces only the Square baseline");
        selection->setCurrentIndex(selection->findData(1));
        check(profiles.settings()["swing_contact_profile"].toString()==crossProfile && adjustment->value()==14,
            "Square import cannot overwrite X calibration or timing");
    }
    {
        QSettings shortcutStore(temporary.path()+"/shortcut.ini",QSettings::IniFormat);
        shortcutStore.setValue("swing/model",model);
        shortcutStore.setValue("swing/contactProfile",temporary.path()+"/initial-contact.json");
        shortcutStore.setValue("swing/contactTimingMs",14);
        shortcutStore.setValue("swing/pciEnabled",true);
        apollo::app::SwingControls shortcut(shortcutStore);
        shortcut.setAvailability(true,true,{});
        int transitions=0;shortcut.onEnabledChanged=[&](bool){++transitions;};
        shortcut.toggleFromController(true,true,true);
        check(!shortcut.enabled(),"already held startup chord cannot arm output");
        shortcut.toggleFromController(true,false,true);
        const auto revision=shortcut.revision();
        shortcut.toggleFromController(true,true,true);
        check(shortcut.enabled() && transitions==1 && shortcut.revision()!=revision,
            "fresh R2 plus D-pad Left uses the ordinary enable callback and revision");
        for(int i=0;i<100;++i)shortcut.toggleFromController(true,true,true);
        shortcut.toggleFromController(false,true,true);
        shortcut.toggleFromController(true,true,true);
        check(shortcut.enabled() && transitions==1,"holding the chord or R2 jitter cannot repeatedly toggle");
        shortcut.toggleFromController(true,false,true);shortcut.toggleFromController(true,true,true);
        check(!shortcut.enabled() && transitions==2,"keeping R2 held and tapping D-pad Left again stops output");
        shortcut.toggleFromController(false,false,true);shortcut.toggleFromController(false,true,true);
        check(!shortcut.enabled(),"D-pad Left alone cannot toggle");
        shortcut.toggleFromController(true,true,true);
        check(shortcut.enabled(),"either button order works after a fresh D-pad release");
        shortcut.disarm();shortcut.toggleFromController(true,true,true);
        check(!shortcut.enabled(),"a stop during a held shortcut cannot automatically re-enable");
        shortcut.toggleFromController(false,false,false);
        shortcut.toggleFromController(true,true,true);
        check(!shortcut.enabled(),"input freshness recovery while held requires a new D-pad press");
        shortcut.setAvailability(true,false,"Receiver unavailable");
        shortcut.toggleFromController(true,false,true);shortcut.toggleFromController(true,true,true);
        shortcut.setAvailability(true,true,{});shortcut.toggleFromController(true,true,true);
        check(!shortcut.enabled(),"an unavailable receiver consumes the press instead of queuing an enable");
        shortcut.toggleFromController(true,false,true);shortcut.toggleFromController(true,true,true);
        check(shortcut.enabled(),"release and repress works after receiver recovery");
        shortcut.findChild<QPushButton*>("swingEditPitch")->click();
        shortcut.toggleFromController(true,false,true);shortcut.toggleFromController(true,true,true);
        check(!shortcut.enabled(),"shortcut cannot bypass box editing");
        shortcut.findChild<QPushButton*>("swingEditDone")->click();shortcut.toggleFromController(true,true,true);
        check(!shortcut.enabled(),"finishing editing with a held shortcut does not rearm");
        shortcut.setAvailability(false,false,{});
        shortcut.toggleFromController(true,false,true);shortcut.toggleFromController(true,true,true);
        shortcut.setAvailability(true,true,{});shortcut.toggleFromController(true,true,true);
        check(!shortcut.enabled(),"changing script or restarting vision requires a new press");
        shortcut.toggleFromController(true,false,true);shortcut.toggleFromController(true,true,true);
        check(shortcut.enabled() && shortcut.settings()["swing_contact_timing_ms"].toInt()==14 &&
            shortcut.settings()["swing_pci_enabled"].toBool(),"shortcut resumes existing timing and PCI settings unchanged");
        const auto zoneBefore=box(shortcut,"swing_zone_box");
        shortcut.togglePitchBoxFromController(true,true,true);
        check(shortcut.editBox()==0 && shortcut.enabled(),"pitch adjustment ignores an already held startup chord");
        shortcut.togglePitchBoxFromController(true,false,true);
        const auto stopsBefore=transitions;
        shortcut.togglePitchBoxFromController(true,true,true);
        check(shortcut.editBox()==1 && !shortcut.enabled() && transitions==stopsBefore+1 &&
            shortcut.findChild<QPushButton*>("swingEditPitch")->isChecked(),
            "R2 plus Right enters the existing pitching editor and cancels automatic output");
        const auto pitchBefore=box(shortcut,"swing_pitch_box");
        shortcut.adjustFromController(.8f,-.6f,.4f,.7f,.05);
        const auto editedPitch=box(shortcut,"swing_pitch_box");
        check(editedPitch!=pitchBefore && box(shortcut,"swing_zone_box")==zoneBefore,
            "shortcut editor moves the fixed pitching box without changing the strike zone");
        for(int i=0;i<100;++i)shortcut.togglePitchBoxFromController(true,true,true);
        shortcut.togglePitchBoxFromController(false,true,true);shortcut.togglePitchBoxFromController(true,true,true);
        check(shortcut.editBox()==1,"held Right and trigger jitter cannot repeatedly finish/reopen the editor");
        shortcut.toggleFromController(true,false,true);shortcut.toggleFromController(true,true,true);
        check(!shortcut.enabled(),"Left shortcut cannot enable Auto Swing while Right shortcut is editing");
        shortcut.togglePitchBoxFromController(true,false,true);shortcut.togglePitchBoxFromController(true,true,true);
        check(shortcut.editBox()==0 && !shortcut.enabled() &&
            shortcutStore.value("swing/pitchBox").toList()==editedPitch.toVariantList() &&
            box(shortcut,"swing_zone_box")==zoneBefore && shortcut.settings()["swing_contact_timing_ms"].toInt()==14,
            "second Right press saves exactly like Done, retaining timing and leaving output off");
        shortcut.toggleFromController(true,true,true);
        check(!shortcut.enabled(),"an Auto Swing press consumed during editing cannot rearm after finishing");
        shortcut.toggleFromController(true,false,true);shortcut.toggleFromController(true,true,true);
        check(shortcut.enabled(),"Left shortcut resumes Auto Swing after Right saves the pitching box");
        shortcut.findChild<QPushButton*>("swingEditZone")->click();
        shortcut.togglePitchBoxFromController(true,false,true);shortcut.togglePitchBoxFromController(true,true,true);
        check(shortcut.editBox()==1,"Right shortcut selects the pitching box when the strike-zone editor is active");
        shortcut.togglePitchBoxFromController(false,false,false);shortcut.togglePitchBoxFromController(true,true,true);
        check(shortcut.editBox()==1,"reconnecting with Right held cannot finish or move the editor");
        shortcut.togglePitchBoxFromController(false,false,true);shortcut.togglePitchBoxFromController(false,true,true);
        check(shortcut.editBox()==1,"D-pad Right alone cannot toggle the editor");
        shortcut.togglePitchBoxFromController(true,true,true);
        check(shortcut.editBox()==0,"pressing R2 after a fresh Right press also completes the shortcut");
        shortcut.disarm();
    }
    {
        QSettings setupStore(temporary.path()+"/shortcut-setup.ini",QSettings::IniFormat);
        apollo::app::SwingControls setup(setupStore);
        setup.togglePitchBoxFromController(true,false,true);setup.togglePitchBoxFromController(true,true,true);
        check(setup.editBox()==1 && !setup.enabled(),"pitching-box shortcut is available for setup before loading a model");
        setup.togglePitchBoxFromController(true,false,true);setup.togglePitchBoxFromController(true,true,true);
        check(setup.editBox()==0 && setupStore.contains("swing/pitchBox"),"model-free shortcut setup saves normally");
    }
    const auto offRevision = controls.revision();
    bool cancelled = false;
    controls.onEnabledChanged = [&](bool on) { if (!on) cancelled = true; };
    controls.setOutputEnabled(true);
    check(controls.enabled() && controls.revision() != offRevision, "enable fresh revision only with ready model and receiver");
    controls.setStatus("Stopped by a manual button");
    check(controls.statusText()=="Stopped by a manual button", "Live-view status retains the stop reason");
    const auto liveRevision = controls.revision();
    QStringList liveOrder;
    controls.onLiveSettingsChanged = [&] {
        check(controls.enabled() && enabled->isChecked() && controls.revision() != liveRevision,
            "live cancellation observes new revision while user stays enabled");
        liveOrder.append("cancel");
    };
    controls.onSettingsChanged = [&] { liveOrder.append("settings"); };
    controls.findChild<QSpinBox*>("swingTiming")->setValue(-175);
    controls.findChild<QSpinBox*>("swingLead")->setValue(145);
    check(controls.enabled() && controls.revision() != liveRevision && controls.settings()["swing_timing_ms"].toInt() == -175 &&
        store.value("swing/timingMs").toInt() == -175, "timing and calibrated lead update live with new revision without disarming");
    check(liveOrder == QStringList{"cancel", "settings", "cancel", "settings"}, "pending swing cancelled before each live settings publication");
    controls.onLiveSettingsChanged = {};
    auto* autoZone=controls.findChild<QCheckBox*>("swingAutoZone");
    check(autoZone && !autoZone->isChecked(), "automatic strike zone is explicit in existing profiles");
    const auto manualZone=controls.settings().value("swing_zone_box");
    autoZone->setChecked(true);
    check(controls.enabled() && controls.settings()["swing_auto_zone"].toBool() && store.value("swing/autoZone").toBool() &&
        controls.settings().value("swing_zone_box")==manualZone, "automatic mode persists live and preserves the manual search/fallback box");
    autoZone->setChecked(false);
    check(controls.enabled() && !controls.settings()["swing_auto_zone"].toBool(), "manual mode can return without restarting vision");
    auto* focusDetection = controls.findChild<QCheckBox*>("swingFocusDetection");
    check(focusDetection && !focusDetection->isChecked(), "focused detection is opt-in for each camera/model");
    focusDetection->setChecked(true);
    check(controls.enabled() && controls.settings()["swing_focus_detection"].toBool() &&
        store.value("swing/focusDetection").toBool(), "focused view changes apply live without disabling Auto Swing");
    auto* pciEnabled = controls.findChild<QCheckBox*>("swingPciEnabled");
    auto* pciSmoothing=controls.findChild<QSpinBox*>("swingPciSmoothing");
    check(pciEnabled && pciSmoothing && !pciEnabled->isChecked() && !pciSmoothing->isEnabled(), "PCI opt-in defaults off");
    pciEnabled->setChecked(true);
    auto* pciMode=controls.findChild<QComboBox*>("swingPciMode");
    auto* pciSmoothingSlider=controls.findChild<QSlider*>("swingPciSmoothingSlider");
    check(pciMode && pciSmoothing && !pciMode->currentData().toBool() && pciSmoothing->isEnabled(),
        "existing profiles default to Follow with manual override");
    liveOrder.clear();
    controls.onLiveSettingsChanged=[&] { liveOrder.append("cancel"); };
    pciMode->setCurrentIndex(1);
    check(controls.enabled() && controls.settings()["swing_pci_snap"].toBool() &&
        store.value("swing/pciSnap").toBool() && !pciSmoothing->isEnabled() && pciSmoothingSlider && !pciSmoothingSlider->isEnabled() &&
        liveOrder==QStringList{"cancel","settings"},
        "Snap persists live and cancels the old action before publishing new settings");
    controls.onLiveSettingsChanged={};
    QWheelEvent modeWheel(QPointF(2,2),QPointF(2,2),QPoint{},QPoint(0,120),Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);
    QApplication::sendEvent(pciMode,&modeWheel);
    check(pciMode->currentIndex()==1,"scrolling over PCI mode cannot accidentally change it");
    pciMode->setCurrentIndex(0);
    check(pciSmoothing->isEnabled() && pciSmoothingSlider->isEnabled() && !controls.settings()["swing_pci_snap"].toBool(),
        "returning to Follow restores smoothing");
    pciMode->setCurrentIndex(1);
    auto* pciCaptureDelay=controls.findChild<QSpinBox*>("swingPciCaptureDelay");
    check(pciCaptureDelay && pciCaptureDelay->value()==0, "unknown capture delay defaults to zero");
    pciCaptureDelay->setValue(160);
    check(controls.enabled() && controls.settings()["swing_pci_capture_delay_ms"].toInt()==160 &&
        store.value("swing/pciCaptureDelayMs").toInt()==160 && controls.settings()["swing_timing_ms"].toInt()==-175,
        "PCI capture compensation applies live independently of swing timing");
    check(controls.enabled() && controls.settings()["swing_pci_enabled"].toBool() &&
        controls.settings()["swing_pci_x_range"].toInt()==72 && store.value("swing/pciXRange").toInt()==72 &&
        controls.settings()["swing_pci_y_range"].toInt()==93 && store.value("swing/pciYRange").toInt()==93,
        "changing other controls preserves existing PCI range calibration in output and storage");
    auto* pciYOffset=controls.findChild<QSpinBox*>("swingPciYOffset");
    auto* pciXOffset=controls.findChild<QSpinBox*>("swingPciXOffset");
    check(pciYOffset && pciXOffset && pciYOffset->value()==0 && pciXOffset->value()==0,
        "PCI neutral calibration defaults preserve the old mapping");
    const auto calibratedZone=controls.settings().value("swing_zone_box");
    pciYOffset->setValue(65);
    pciXOffset->setValue(-4);
    check(controls.enabled() && controls.settings()["swing_pci_y_offset"].toInt()==65 &&
        controls.settings()["swing_pci_x_offset"].toInt()==-4 && store.value("swing/pciYOffset").toInt()==65 &&
        store.value("swing/pciXOffset").toInt()==-4 && controls.settings()["swing_zone_box"]==calibratedZone &&
        controls.settings()["swing_timing_ms"].toInt()==-175,
        "PCI position correction persists live independently of zone and swing timing");
    auto* pciCurve=controls.findChild<QCheckBox*>("swingPciSquaredResponse");
    check(pciCurve && !pciCurve->isChecked(), "existing profiles keep linear PCI until calibrated");
    pciCurve->setChecked(true);
    check(controls.enabled() && controls.settings()["swing_pci_squared_response"].toBool() &&
        store.value("swing/pciSquaredResponse").toBool(), "calibrated radial response applies and persists live");
    pciEnabled->setChecked(false);
    check(!pciSmoothing->isEnabled() && controls.enabled(), "disabling PCI leaves timing-only Auto Swing enabled");
    button->setCurrentIndex(button->findData(2));
    check(!controls.enabled() && cancelled && controls.revision() != liveRevision && controls.settings()["swing_button"].toInt() == 2,
        "changing swing button cancels output and resets revision");
    enabled->setChecked(true);
    cancelled = false;
    zone->click();
    check(controls.editBox() == 2 && !controls.enabled() && cancelled && !enabled->isEnabled(), "box editing cancels active output immediately");
    enabled->setChecked(true);
    check(!controls.enabled() && !enabled->isChecked(), "programmatic enable cannot bypass calibration interlock");
    for (int index = 0; index < 200; ++index) controls.adjustFromController(-1, -1, 1, 1, .05);
    bounded(box(controls, "swing_zone_box"));
    check(box(controls, "swing_zone_box")[2].toDouble() == 1.0, "growing box stops at frame boundary");
    done->click();
    check(!controls.enabled(), "finishing calibration does not auto-enable");
    enabled->setChecked(true);
    controls.setAvailability(true, false, "Titan disconnected");
    check(!controls.enabled(), "disconnect disarms immediately");
    controls.setAvailability(true, true, {});
    check(!controls.enabled(), "reconnect does not rearm");
    controls.setExecutionAvailability(false,"Auto Swing license expired.");
    enabled->setChecked(true);
    check(!controls.enabled() && !enabled->isChecked() && !enabled->isEnabled(),"native authorization denial cannot be bypassed by checking the box");
    controls.setExecutionAvailability(true,{});
    check(!controls.enabled(),"license recovery never automatically rearms swing");

    auto* timing = controls.findChild<QSpinBox*>("swingTiming");
    auto* slider = controls.findChild<QSlider*>("swingTimingSlider");
    timing->setValue(9999);
    check(timing->value() == 300 && slider->value() == 300, "timing spin and slider share bounds");
    slider->setValue(-9999);
    check(timing->value() == -300 && slider->value() == -300, "slider updates spin within negative bound");
    QWheelEvent wheel(QPointF(2, 2), QPointF(2, 2), QPoint{}, QPoint(0, 120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    QApplication::sendEvent(timing, &wheel);
    QApplication::sendEvent(slider, &wheel);
    check(timing->value() == -300 && slider->value() == -300, "scroll wheel cannot change calibration timing values");
    apollo::app::SwingControls restored(store);
    check(restored.settings()["swing_pci_x_range"].toInt()==72 && restored.settings()["swing_pci_y_range"].toInt()==93,
        "existing PCI ranges survive restart after removing their controls");
    check(restored.settings()["swing_pci_snap"].toBool() && !restored.enabled(),
        "Snap mode survives restart without automatically arming output");
    check(box(restored, "swing_pitch_box") == box(controls, "swing_pitch_box") &&
        box(restored, "swing_zone_box") == box(controls, "swing_zone_box") && !restored.enabled() && restored.editBox() == 0,
        "saved boxes restore independently of arming and editor session");
    QFile manifest(model);check(manifest.open(QIODevice::ReadOnly),"read fixture binding");
    const auto hash=QString::fromLatin1(QCryptographicHash::hash(manifest.readAll(),QCryptographicHash::Sha256).toHex());
    QJsonArray references;
    for(int i=0;i<3;++i) references.append(QJsonObject{{"pitch_id",QString::number(i)},{"reviewed",true},
        {"radius_px",12.0},{"radius_uncertainty_px",.3},{"command_to_contact_ms",215}});
    QJsonObject calibration{{"schema","apollo.swing-contact/1"},{"model_sha256",hash},{"camera","Retro"},
        {"resolution",QJsonArray{1920,1080}},{"focus_detection",true},{"button",2},{"samples",references}};
    const auto contactPath=temporary.path()+"/contact.json";
    {
        auto hosted=calibration;hosted["default_timing_adjustment_ms"]=-21;
        const auto hostedPath=temporary.path()+"/hosted-contact.json";write(hostedPath,QJsonDocument(hosted).toJson());
        QSettings managed(temporary.path()+"/managed.ini",QSettings::IniFormat);managed.setValue("swing/button",2);
        apollo::app::SwingControls profile(managed);profile.useManagedModels();
        check(profile.selectManagedModel(model,{{"retro-titan-2",hostedPath}}),"managed model equips with matching hosted baseline");
        check(profile.settings()["swing_contact_timing_ms"].toInt()==-21&&!profile.enabled(),"hosted default applies without arming output");
        profile.findChild<QSpinBox*>("swingContactTiming")->setValue(17);const auto revision=profile.revision();
        check(profile.selectManagedModel(model,{{"retro-titan-2",hostedPath}})&&profile.revision()==revision&&profile.settings()["swing_contact_timing_ms"].toInt()==17,
            "repeated startup polling preserves user timing and does not reset revision");
    }
    write(contactPath,QJsonDocument(calibration).toJson());
    check(controls.selectContactCalibration(contactPath),"reviewed matching calibration loads");
    const auto ownedContact=controls.settings()["swing_contact_profile"].toString();
    check(ownedContact!=contactPath && QFileInfo(ownedContact).isFile(),"calibration is retained inside Apollo, independent of its import path");
    auto* contactTiming=controls.findChild<QSpinBox*>("swingContactTiming");
    check(!controls.enabled() && !timing->isEnabled() && !slider->isEnabled() && contactTiming->isEnabled() &&
        contactTiming->value()==0 && timing->value()==-300,"new clock disarms and does not inherit legacy adjustment");
    controls.setOutputEnabled(true);contactTiming->setValue(-8);
    check(controls.enabled() && controls.settings()["swing_contact_timing_ms"].toInt()==-8 &&
        store.value("swing/titan/contactProfile").toString()==ownedContact,"calibrated adjustment updates live and persists");
    apollo::app::SwingControls contactRestored(store);
    check(contactRestored.settings()["swing_contact_enabled"].toBool() && !store.contains("swing/contactEnabled") &&
        !contactRestored.enabled(),"calibration restores automatically without an optional preference or arming output");
    check(!timing->isEnabled() && timing->value()==-300 && contactTiming->isEnabled(),"required calibration keeps legacy tuning inactive");
    {
        QSettings levels(temporary.path()+"/difficulty.ini",QSettings::IniFormat);
        levels.setValue("swing/model",model);levels.setValue("swing/button",2);
        levels.setValue("swing/contactProfile",ownedContact);levels.setValue("swing/contactTimingMs",-8);
        apollo::app::SwingControls profile(levels);
        auto* difficulty=profile.findChild<QComboBox*>("swingDifficulty");auto* fine=profile.findChild<QSpinBox*>("swingContactTiming");
        check(difficulty&&difficulty->count()==3&&difficulty->currentData()=="all-star"&&fine->value()==-8,"legacy calibration and baseline difficulty retained");
        profile.setAvailability(true,true,{});profile.setOutputEnabled(true);const auto revision=profile.revision();
        difficulty->setCurrentIndex(difficulty->findData("hall-of-fame"));
        check(!profile.enabled()&&profile.revision()!=revision&&profile.settings()["swing_difficulty"]=="hall-of-fame"&&fine->value()==-8,"difficulty switch cancels output and inherits the equipped baseline initially");
        fine->setValue(-14);difficulty->setCurrentIndex(difficulty->findData("legend"));
        check(fine->value()==-8,"new Legend profile does not inherit HOF edits");fine->setValue(-22);
        difficulty->setCurrentIndex(difficulty->findData("all-star"));check(fine->value()==-8,"harder-level edits preserve original timing");
        difficulty->setCurrentIndex(difficulty->findData("hall-of-fame"));check(fine->value()==-14,"HOF timing restored independently");
        difficulty->setCurrentIndex(difficulty->findData("legend"));check(fine->value()==-22,"Legend timing restored independently");
        profile.setConsole(true);check(fine->value()==-22,"Xbox and PS5 retain their shared Titan profile at this difficulty");
        profile.setRemotePlay(true);check(!profile.enabled()&&fine->value()!=-22,"Remote Play does not inherit Titan difficulty tuning");
        profile.setRemotePlay(false);check(fine->value()==-22,"Titan difficulty tuning restored after transport switch");
        auto* button=profile.findChild<QComboBox*>("swingButton");button->setCurrentIndex(button->findData(1));
        check(fine->value()!=-22,"another swing button does not inherit Legend adjustment");button->setCurrentIndex(button->findData(2));check(fine->value()==-22,"original button's difficulty adjustment restored");
        apollo::app::SwingControls restarted(levels);check(restarted.settings()["swing_difficulty"]=="legend"&&restarted.settings()["swing_contact_timing_ms"]==-22&&!restarted.enabled(),"restart restores level and adjustment without arming");
        check(restarted.settings()["swing_confidence"]==.04&&restarted.settings()["swing_pulse_ms"]==350,"difficulty preserves fixed confidence and full-swing hold");
        levels.setValue("swing/difficulty","invalid");apollo::app::SwingControls invalid(levels);
        check(invalid.settings()["swing_difficulty"]=="all-star"&&!invalid.enabled(),"damaged saved level falls back to baseline while disarmed");
    }
    {
        QSettings cameras(temporary.path()+"/cameras.ini",QSettings::IniFormat);
        cameras.setValue("swing/model",model);cameras.setValue("swing/button",2);
        cameras.setValue("swing/contactProfile",ownedContact);cameras.setValue("swing/contactTimingMs",-8);
        cameras.setValue("swing/focusDetection",true);cameras.setValue("swing/pciXOffset",17);
        cameras.setValue("swing/pitchBox",QVariantList{.4,.2,.1,.15});
        cameras.setValue("swing/zoneBox",QVariantList{.3,.4,.3,.4});
        apollo::app::SwingControls profile(cameras);
        auto* camera=profile.findChild<QComboBox*>("swingCamera");
        auto* fine=profile.findChild<QSpinBox*>("swingContactTiming");
        auto* button=profile.findChild<QComboBox*>("swingButton");
        const auto retro=profile.settings();
        check(camera && camera->currentData()=="retro" && retro["swing_contact_timing_ms"]==-8,
            "existing settings remain the Retro camera profile without changing timing");
        profile.setAvailability(true,true,{});profile.setOutputEnabled(true);
        check(!camera->isEnabled() && !profile.selectCamera("strike-zone-2") && profile.enabled(),
            "a camera cannot change during live output or vision");
        profile.setAvailability(false,false,{});const auto revision=profile.revision();
        camera->setCurrentIndex(camera->findData("strike-zone-2"));
        check(profile.settings()["swing_camera"]=="strike-zone-2" && profile.revision()!=revision && !profile.enabled() &&
            !profile.settings()["swing_contact_enabled"].toBool() && fine->value()==0 &&
            profile.settings()["swing_model"]==retro["swing_model"] && !profile.settings()["swing_focus_detection"].toBool() &&
            profile.settings()["swing_pci_x_offset"]==0 && profile.statusText().contains("Strike Zone 2 needs"),
            "new camera can preview the equipped detector without borrowing Retro timing, crop or PCI tuning");
        check(!profile.selectContactCalibration(ownedContact),"Strike Zone 2 refuses Retro measurements for the same model");
        profile.setAvailability(true,true,{});profile.setOutputEnabled(true);
        check(!profile.outputAvailable() && !profile.enabled(),"a detector alone never arms an uncalibrated new camera");
        profile.setAvailability(false,false,{});
        auto sz2=calibration;sz2["camera"]="Strike Zone 2";sz2["camera_id"]="strike-zone-2";sz2["button"]=1;
        const auto sz2Path=temporary.path()+"/strike-zone-2.json";write(sz2Path,QJsonDocument(sz2).toJson());
        check(profile.selectContactCalibration(sz2Path),"matching reviewed Strike Zone 2 measurements load");
        fine->setValue(31);profile.findChild<QSpinBox*>("swingPciXOffset")->setValue(-13);
        profile.findChild<QCheckBox*>("swingAutoZone")->setChecked(true);
        profile.findChild<QPushButton*>("swingEditPitch")->click();
        check(!camera->isEnabled() && !profile.selectCamera("retro"),"camera switching cannot discard an active box edit");
        profile.adjustFromController(.8,.4,0,0,.05);profile.findChild<QPushButton*>("swingEditDone")->click();
        const auto sz2Box=profile.settings().value("swing_pitch_box");
        auto* difficulty=profile.findChild<QComboBox*>("swingDifficulty");
        difficulty->setCurrentIndex(difficulty->findData("legend"));fine->setValue(23);
        profile.setRemotePlay(true);
        check(!profile.settings()["swing_contact_enabled"].toBool(),"new-camera Remote Play cannot borrow Titan measurements");
        profile.setRemotePlay(false);check(fine->value()==23,"new-camera Titan difficulty timing restores");
        difficulty->setCurrentIndex(difficulty->findData("all-star"));check(fine->value()==31,"new-camera baseline timing is independent of Legend");
        check(profile.selectCamera("retro") && !profile.enabled() && fine->value()==-8 && button->currentData()==2 &&
            profile.settings()["swing_pitch_box"]==retro["swing_pitch_box"] &&
            profile.settings()["swing_zone_box"]==retro["swing_zone_box"] &&
            profile.settings()["swing_focus_detection"]==retro["swing_focus_detection"] &&
            profile.settings()["swing_pci_x_offset"]==17,
            "returning to Retro restores its original boxes, button, calibration and tuning");
        check(!profile.selectContactCalibration(sz2Path),"Retro refuses a declared Strike Zone 2 calibration");
        check(profile.selectCamera("strike-zone-2") && fine->value()==31 &&
            profile.settings()["swing_pitch_box"]==sz2Box && profile.settings()["swing_auto_zone"].toBool() &&
            profile.settings()["swing_pci_x_offset"]==-13,"new-camera geometry and tuning survive a round trip");
        apollo::app::SwingControls restarted(cameras);
        check(restarted.settings()["swing_camera"]=="strike-zone-2" && restarted.settings()["swing_contact_timing_ms"]==31 &&
            restarted.settings()["swing_pitch_box"]==sz2Box && !restarted.enabled(),"restart restores selected camera while disarmed");
        check(!profile.selectCamera("unknown") && cameras.value("swing/model")==retro["swing_model"].toVariant() &&
            cameras.value("swing/titan/contactTimingMs").toInt()==-8,"camera operations preserve original Retro keys and reject unknown cameras");
        auto invalidCamera=sz2;invalidCamera["camera_id"]="unknown";
        const auto invalidCameraPath=temporary.path()+"/unknown-camera.json";
        write(invalidCameraPath,QJsonDocument(invalidCamera).toJson());
        check(!profile.selectContactCalibration(invalidCameraPath),"unknown declared calibration camera cannot unlock output");
        auto legacyCamera=sz2;legacyCamera.remove("camera_id");legacyCamera["camera"]="Strike Zone 2 - practice";
        write(invalidCameraPath,QJsonDocument(legacyCamera).toJson());
        check(profile.selectContactCalibration(invalidCameraPath),"legacy descriptive Strike Zone 2 calibration is recognized");
        QFile originalModel(model);check(originalModel.open(QIODevice::ReadOnly),"read original model for camera fixture");
        auto distinctModel=QJsonDocument::fromJson(originalModel.readAll()).object();distinctModel["name"]="Strike Zone 2 fixture";
        const auto distinctPath=temporary.path()+"/sz2-model.json";write(distinctPath,QJsonDocument(distinctModel).toJson());
        check(profile.selectModel(distinctPath) && !profile.settings()["swing_contact_enabled"].toBool(),
            "another camera model cannot borrow timing from the old detector");
        check(profile.selectCamera("retro") && profile.settings()["swing_model"]==retro["swing_model"] &&
            profile.selectCamera("strike-zone-2") && profile.settings()["swing_model"]==distinctPath && !profile.enabled(),
            "each camera restores its own detector without changing the Retro selection");
        cameras.setValue("swing/camera","damaged");apollo::app::SwingControls invalid(cameras);
        check(invalid.settings()["swing_camera"]=="retro" && !invalid.enabled(),"unknown saved camera recovers to Retro without arming");
    }
    {
        QSettings consoles(temporary.path()+"/consoles.ini",QSettings::IniFormat);
        consoles.setValue("swing/model",model);consoles.setValue("swing/button",2);
        consoles.setValue("swing/contactProfile",ownedContact);consoles.setValue("swing/contactTimingMs",-8);
        apollo::app::SwingControls platform(consoles);
        check(!platform.findChild<QComboBox*>("swingConsole"),"console choice belongs in the main Connection panel");
        auto* swingButton=platform.findChild<QComboBox*>("swingButton");
        auto* fine=platform.findChild<QSpinBox*>("swingContactTiming");
        platform.setAvailability(true,true,{});platform.setOutputEnabled(true);
        check(platform.enabled(),"legacy PlayStation profile can still arm with valid fixtures");
        int stopped=0;platform.onEnabledChanged=[&](bool enabled){if(!enabled)++stopped;};
        const auto revision=platform.revision();
        platform.setConsole(true);
        check(stopped==1 && platform.revision()!=revision && !platform.enabled() && platform.outputAvailable(),"changing labels cancels active output but retains calibrated Titan readiness");
        check(platform.settings()["swing_contact_enabled"].toBool() && fine->value()==-8 && swingButton->currentData().toInt()==2 &&
            consoles.value("swing/contactProfile").toString()==ownedContact && consoles.value("swing/contactTimingMs").toInt()==-8,
            "Xbox shares migrated Titan calibration while preserving the legacy settings");
        check(swingButton->itemText(0)=="A" && swingButton->itemText(1)=="X" && swingButton->itemText(2)=="B" &&
            platform.findChild<QLabel*>("swingShortcutHelp")->text().contains("RT + D-pad Left"),"Xbox has its own swing and shortcut labels");
        auto xboxCalibration=calibration;xboxCalibration["console"]="xbox";xboxCalibration["button"]=1;
        const auto xboxPath=temporary.path()+"/xbox-contact.json";write(xboxPath,QJsonDocument(xboxCalibration).toJson());
        swingButton->setCurrentIndex(swingButton->findData(1));
        check(platform.selectContactCalibration(xboxPath),"explicit Xbox calibration import accepted");
        fine->setValue(11);platform.setOutputEnabled(true);
        check(platform.enabled() && consoles.contains("swing/titan/calibrations/"+hash+"/buttons/1/profile"),"Xbox measurements persist in the shared Titan registry with unchanged receiver button IDs");
        platform.setConsole(false);
        check(!platform.enabled() && fine->value()==11 && swingButton->currentData().toInt()==1 && swingButton->currentText()=="X / Cross",
            "PlayStation labels retain the same Titan button and timing while disarmed");
        check(fine->toolTip().contains("measured on Xbox") && platform.selectContactCalibration(xboxPath),
            "shared Titan accepts Xbox measurements with their original provenance");
        auto invalidConsole=xboxCalibration;invalidConsole["console"]="unknown";
        const auto invalidPath=temporary.path()+"/invalid-console.json";write(invalidPath,QJsonDocument(invalidConsole).toJson());
        check(!platform.selectContactCalibration(invalidPath),"unknown console metadata remains invalid");
        invalidConsole["console"]="playstation";invalidConsole["transport"]="remote-play";
        write(invalidPath,QJsonDocument(invalidConsole).toJson());
        check(!platform.selectContactCalibration(invalidPath),"Remote Play measurements cannot silently become Titan timing");
        platform.setConsole(true);
        check(!platform.enabled() && fine->value()==11 && swingButton->currentText()=="A","Xbox labels preserve shared timing without arming");
        swingButton->setCurrentIndex(swingButton->findData(2));
        check(fine->value()==-8 && !platform.enabled(),"shared Titan still preserves distinct timing for different swing buttons");
        swingButton->setCurrentIndex(swingButton->findData(1));
        apollo::app::SwingControls restartedConsole(consoles);
        check(restartedConsole.settings()["swing_console"].toString()=="xbox" && restartedConsole.settings()["swing_contact_timing_ms"].toInt()==11 && !restartedConsole.enabled(),
            "button labels and shared timing survive restart without restoring active output");
    }
    // Old per-console installations may have unkeyed, model-only or per-button
    // entries. Conflicts prefer the console selected at upgrade, once, while
    // subsequent label changes and restarts must use the shared saved values.
    for(int format=0;format<3;++format)for(const auto preference:{"playstation","xbox"}) {
        QSettings old(temporary.path()+QString("/migration-%1-%2.ini").arg(format).arg(preference),QSettings::IniFormat);
        old.setValue("swing/model",model);old.setValue("swing/console",preference);
        auto xbox=calibration;xbox["console"]="xbox";
        const auto xboxPath=temporary.path()+"/migration-xbox.json";write(xboxPath,QJsonDocument(xbox).toJson());
        for(const auto root:{QString("swing"),QString("swing/xbox")}) {
            const bool isXbox=root.endsWith("xbox");
            const auto group=format==0?root:root+"/calibrations/"+hash+(format==2?"/buttons/2":"");
            old.setValue(root+"/button",2);
            old.setValue(group+(format==0?"/contactProfile":"/profile"),isXbox?xboxPath:ownedContact);
            old.setValue(group+(format==0?"/contactTimingMs":"/timingMs"),isXbox?11:-8);
            if(format==2) {
                const auto baseline=root+"/calibrations/"+hash+"/buttons/1";
                old.setValue(baseline+"/profile",isXbox?xboxPath:ownedContact);
                old.setValue(baseline+"/buttonBaseline",true);
                old.setValue(baseline+"/timingMs",isXbox?23:17);
            }
        }
        old.setValue("swing/remotePlay/contactTimingMs",55);
        apollo::app::SwingControls migrated(old);
        const bool preferXbox=QString(preference)=="xbox";
        check(migrated.settings()["swing_contact_enabled"].toBool() &&
            migrated.settings()["swing_contact_timing_ms"].toInt()==(preferXbox?11:-8) && !migrated.enabled(),
            "legacy migration prefers the previously selected console's valid measurements and timing");
        migrated.findChild<QSpinBox*>("swingContactTiming")->setValue(37);
        migrated.setConsole(!preferXbox);
        apollo::app::SwingControls restart(old);
        check(restart.settings()["swing_contact_timing_ms"].toInt()==37 && !restart.enabled() &&
            old.value("swing/remotePlay/contactTimingMs").toInt()==55,
            "shared tuning survives label changes and restart without re-migrating or changing Remote Play");
        if(format==2) {
            auto* button=restart.findChild<QComboBox*>("swingButton");
            button->setCurrentIndex(button->findData(1));
            check(restart.settings()["swing_contact_timing_ms"].toInt()==(preferXbox?23:17) &&
                restart.settings()["swing_contact_button_baseline"].toBool(),
                "legacy per-button baseline tuning wins over borrowing another shared button's adjustment");
            button->setCurrentIndex(button->findData(2));
            check(restart.settings()["swing_contact_timing_ms"].toInt()==37,
                "migrating another button never overwrites tuned shared timing");
        }
        for(const auto root:{QString("swing"),QString("swing/xbox")}) {
            const auto group=format==0?root:root+"/calibrations/"+hash+(format==2?"/buttons/2":"");
            check(old.value(group+(format==0?"/contactTimingMs":"/timingMs")).toInt()==(root.endsWith("xbox")?11:-8),
                "migration preserves original per-console tuning for recovery");
        }
    }
    {
        QSettings transports(temporary.path()+"/transport.ini",QSettings::IniFormat);
        transports.setValue("swing/model",model);transports.setValue("swing/button",2);
        transports.setValue("swing/contactProfile",ownedContact);transports.setValue("swing/contactTimingMs",-8);
        apollo::app::SwingControls separate(transports);
        check(separate.settings()["swing_contact_enabled"].toBool(),"Titan calibration fixture unavailable");
        separate.setRemotePlay(true);
        separate.setConsole(true);
        check(!separate.settings()["swing_contact_enabled"].toBool() && !separate.enabled() &&
            separate.settings()["swing_console"]=="playstation","Remote Play cannot inherit Titan timing or Xbox selection");
        auto* buttons=separate.findChild<QComboBox*>("swingButton");
        check(buttons,"Swing button selector missing");buttons->setCurrentIndex(buttons->findData(2));
        check(separate.selectContactCalibration(ownedContact),"Explicit Remote Play baseline import rejected");
        separate.findChild<QSpinBox*>("swingContactTiming")->setValue(23);
        separate.setRemotePlay(false);
        check(separate.settings()["swing_contact_timing_ms"].toInt()==-8 && separate.settings()["swing_button"].toInt()==2 && !separate.enabled(),"Remote Play overwrote original Titan timing");
        separate.setRemotePlay(true);
        check(separate.settings()["swing_contact_timing_ms"].toInt()==23 && !separate.enabled(),"Remote Play timing did not restore separately");
    }
    calibration["model_sha256"]="wrong";write(contactPath,QJsonDocument(calibration).toJson());
    check(!controls.selectContactCalibration(contactPath),"calibration for a different detector is rejected");
    check(QFile::remove(contactPath),"original imported calibration can be removed");
    check(contactRestored.selectModel(model) && contactRestored.settings()["swing_contact_profile"].toString()==ownedContact &&
        contactRestored.settings()["swing_contact_enabled"].toBool(),"reselecting model always restores calibration");
    check(contactRestored.selectModel(model) && contactRestored.settings()["swing_contact_enabled"].toBool() &&
        contactRestored.settings()["swing_contact_timing_ms"].toInt()==-8 && !contactRestored.enabled(),
        "equipping the same model retains calibration and timing without arming output");

    const auto otherModel=temporary.path()+"/second.json";
    write(otherModel,R"({"schema":"apollo.aim-model/1","model":"ball.onnx","classes":["baseball"]})");
    check(contactRestored.selectModel(otherModel) && !contactRestored.settings()["swing_contact_enabled"].toBool() &&
        contactRestored.settings()["swing_contact_profile"].toString().isEmpty(),"a new detector cannot inherit the previous detector's reference");
    contactRestored.setAvailability(true,true,{});
    contactRestored.setOutputEnabled(true);
    check(!contactRestored.enabled() && !contactRestored.outputAvailable(),"switching to an uncalibrated model cannot fall back to uncalibrated swings");
    contactRestored.setAvailability(false,false,{});
    QFile otherManifest(otherModel);check(otherManifest.open(QIODevice::ReadOnly),"read second model");
    calibration["model_sha256"]=QString::fromLatin1(QCryptographicHash::hash(otherManifest.readAll(),QCryptographicHash::Sha256).toHex());
    calibration["camera"]="Second calibration";
    write(contactPath,QJsonDocument(calibration).toJson());
    check(contactRestored.selectContactCalibration(contactPath) && contactRestored.settings()["swing_contact_enabled"].toBool(),
        "importing a reviewed calibration enables it in one step");
    contactRestored.findChild<QSpinBox*>("swingContactTiming")->setValue(14);
    const auto otherContact=contactRestored.settings()["swing_contact_profile"].toString();
    check(otherContact!=ownedContact && contactRestored.selectModel(model) &&
        contactRestored.settings()["swing_contact_profile"].toString()==ownedContact &&
        contactRestored.settings()["swing_contact_timing_ms"].toInt()==-8 &&
        contactRestored.findChild<QSlider*>("swingContactTimingSlider")->value()==-8,
        "returning to an earlier model restores its own calibration and adjustment");
    check(contactRestored.selectModel(otherModel) && contactRestored.settings()["swing_contact_profile"].toString()==otherContact &&
        contactRestored.settings()["swing_contact_timing_ms"].toInt()==14,"multiple detector/calibration pairings remain independent");
    check(QFile::remove(contactPath),"second imported source removed");
    store.sync();
    QSettings reopenedStore(store.fileName(),QSettings::IniFormat);
    reopenedStore.setValue("swing/calibrations/"+calibration["model_sha256"].toString()+"/enabled",false);
    apollo::app::SwingControls automaticRestart(reopenedStore);
    check(automaticRestart.settings()["swing_contact_enabled"].toBool() &&
        automaticRestart.settings()["swing_contact_profile"].toString()==otherContact &&
        automaticRestart.settings()["swing_contact_timing_ms"].toInt()==14 && !automaticRestart.enabled(),
        "restart always restores owned calibration, ignoring the removed off preference, without arming output");
    calibration["model_sha256"]="wrong";
    write(otherContact,QJsonDocument(calibration).toJson());
    apollo::app::SwingControls invalidSaved(reopenedStore);
    check(!invalidSaved.settings()["swing_contact_enabled"].toBool() &&
        invalidSaved.settings()["swing_contact_profile"].toString().isEmpty() &&
        invalidSaved.statusText().contains("calibration unavailable"),
        "automatic restoration validates saved files instead of accepting mismatched data");

    QSettings legacyStore(temporary.path()+"/legacy.ini",QSettings::IniFormat);
    legacyStore.setValue("swing/model",model);
    legacyStore.setValue("swing/button",2);
    legacyStore.setValue("swing/contactProfile",ownedContact);
    legacyStore.setValue("swing/contactEnabled",false);
    legacyStore.setValue("swing/contactTimingMs",14);
    apollo::app::SwingControls migrated(legacyStore);
    check(migrated.settings()["swing_contact_enabled"].toBool() &&
        migrated.settings()["swing_contact_timing_ms"].toInt()==14 &&
        legacyStore.contains("swing/titan/calibrations/"+hash+"/buttons/2/profile") && !migrated.enabled(),
        "existing installations migrate reference and timing even when the removed checkbox was off");
    controls.disarm();
    check(QFile::remove(temporary.path() + "/ball.onnx"), "remove ONNX fixture");
    enabled->setChecked(true);
    check(!controls.enabled(), "missing model file cannot be armed");

    QSettings badStore(temporary.path() + "/bounds.ini", QSettings::IniFormat);
    badStore.setValue("swing/pitchBox", QVariantList{-.5, 4.0, .001, 3.0});
    badStore.setValue("swing/zoneBox", QVariantList{"invalid", .5, .2, .2});
    badStore.setValue("swing/timingMs", 9999);
    badStore.setValue("swing/leadMs", -9999);
    badStore.setValue("swing/pulseMs", 9999);
    badStore.setValue("swing/cooldownMs", -9999);
    badStore.setValue("swing/button", 99);
    apollo::app::SwingControls boundedControls(badStore);
    bounded(box(boundedControls, "swing_pitch_box"));
    check(box(boundedControls, "swing_zone_box") == QJsonArray{.40, .52, .20, .32}, "malformed persisted box uses safe default");
    const auto bounds = boundedControls.settings();
    check(bounds["swing_timing_ms"].toInt() == 300 && bounds["swing_lead_ms"].toInt() == 0 &&
        bounds["swing_pulse_ms"].toInt() == 600 && bounds["swing_cooldown_ms"].toInt() == 800 && bounds["swing_button"].toInt() == 3,
        "persisted numeric settings are bounded by contract");
    std::cout << "Swing controls checks passed\n";
}
