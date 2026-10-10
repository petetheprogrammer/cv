#include "fishing_controls.h"
#include "value_controls.h"
#include "script_controls_style.h"
#include <QGroupBox>
#include <QCheckBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QVBoxLayout>
namespace apollo::app {
FishingControls::FishingControls(QSettings& store,QWidget* parent):QWidget(parent),store_(store) {
    setObjectName("fishingControls");
    auto* layout=new QVBoxLayout(this);layout->setContentsMargins(0,0,0,0);layout->setSpacing(14);
    layout->addWidget(scriptHeading("MINECRAFT", "Auto Fishing", "Equip a rod and face open water. Keep the bobber above the preview guide; Apollo reels when it moves down, then casts again."));
    auto* detectionGroup=new QGroupBox("Detection model");auto* detectionLayout=new QVBoxLayout(detectionGroup);detectionLayout->setSpacing(10);layout->addWidget(detectionGroup);
    auto* row=new QHBoxLayout;
    model_=new QLineEdit(store_.value("fishing/model").toString());model_->setObjectName("fishingModel");
    model_->setReadOnly(true);model_->setPlaceholderText("Minecraft bobber model (.json)");
    model_->setMinimumWidth(0);model_->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);model_->setToolTip(model_->text());
    browse_=new QPushButton("Choose model...");browse_->setObjectName("fishingBrowseModel");
    row->addWidget(model_,1);row->addWidget(browse_);detectionLayout->addLayout(row);
    auto* detectionHelp=new QLabel("Apollo reads the top two-thirds of the picture. Choose your trained bobber model.");detectionHelp->setWordWrap(true);detectionHelp->setProperty("role","hint");detectionLayout->addWidget(detectionHelp);
    auto* timingGroup=new QGroupBox("Bite and recast");auto* form=new QFormLayout(timingGroup);form->setVerticalSpacing(12);layout->addWidget(timingGroup);
    confidence_=new ValueSpinBox;confidence_->setObjectName("fishingConfidence");confidence_->setRange(1,95);
    confidence_->setSuffix(" %");confidence_->setKeyboardTracking(false);confidence_->setValue(store_.value("fishing/confidence",40).toInt());
    confidence_->setToolTip("Minimum detection confidence. Lower values may find faint bobbers but add false detections.");
    recast_=new ValueSpinBox;recast_->setObjectName("fishingRecastDelay");recast_->setRange(500,4000);recast_->setSingleStep(100);
    recast_->setSuffix(" ms");recast_->setKeyboardTracking(false);recast_->setValue(store_.value("fishing/recastMs",1000).toInt());
    drop_=new ValueSpinBox;drop_->setObjectName("fishingDrop");drop_->setRange(4,60);drop_->setSuffix(" px");drop_->setKeyboardTracking(false);
    drop_->setValue(store_.value("fishing/dropPx",12).toInt());
    drop_->setToolTip("How far the tracked box center must move below its resting height to reel. Requires consecutive frames. Values refer to 1080p and scale with capture resolution. Lower catches smaller dips; higher ignores more bobbing. Keep the view steady.");
    form->addRow("Detection confidence",confidence_);form->addRow("Bite drop",drop_);form->addRow("Wait before recasting",recast_);
    recast_->setToolTip("Wait after a detected bite and reel before casting again. This is not a repeating cast timer.");
    store_.remove("fishing/lineOut");
    enable_=new QCheckBox("Auto-fishing");enable_->setObjectName("fishingEnabled");enable_->setEnabled(false);layout->addWidget(enable_);
    enable_->setProperty("role","output");
    status_=new QLabel("Choose a model, then start vision.");status_->setObjectName("fishingStatus");status_->setWordWrap(true);layout->addWidget(status_);
    status_->setProperty("role","status");
    auto* hint=new QLabel("If no bobber is detected for 4 seconds, Apollo presses L2 / LT once and restarts that timer. A detected bobber resets the timer. Turning this off cancels pending input; pressing L2 / LT manually also stops automation.");
    hint->setWordWrap(true);hint->setProperty("role","hint");layout->addWidget(hint);
    connect(browse_,&QPushButton::clicked,this,[this]{
        const auto path=QFileDialog::getOpenFileName(this,"Choose Minecraft fishing model",model_->text(),"Apollo model (*.json)");
        if(!path.isEmpty() && !selectModel(path))setStatus("Choose an Apollo model with bobber, or on_water and under_water classes.");
    });
    connect(confidence_,&QSpinBox::valueChanged,this,[this]{changed();});
    connect(recast_,&QSpinBox::valueChanged,this,[this]{changed();});
    connect(drop_,&QSpinBox::valueChanged,this,[this]{changed();});
    connect(enable_,&QCheckBox::toggled,this,[this](bool value){
        if(value && !available_) {const QSignalBlocker block(enable_);enable_->setChecked(false);return;}
        if(++revision_==0)++revision_;
        if(onEnabledChanged)onEnabledChanged(value);
        if(onSettingsChanged)onSettingsChanged();
    });
}
QJsonObject FishingControls::settings() const {
    return {{"fishing_model",model_->text()},{"fishing_confidence",confidence_->value()/100.0},
        {"fishing_recast_ms",recast_->value()},{"fishing_drop_px",drop_->value()},
        {"fishing_enabled",enabled()},{"fishing_revision",qint64(revision_)}};
}
bool FishingControls::enabled() const {return available_ && enable_->isChecked();}
void FishingControls::disarm(const QString& reason){
    enable_->setChecked(false);
    if(!reason.isEmpty())setStatus(reason);
}
void FishingControls::resynchronize(const QString& reason){
    if(!enabled())return;
    if(++revision_==0)++revision_;
    setStatus(reason);
    // A new worker session discards old pulses and rebuilds the receiver's
    // neutral handshake without changing the user's enabled preference.
    if(onSettingsChanged)onSettingsChanged();
}
void FishingControls::changed(){
    store_.setValue("fishing/model",model_->text());store_.setValue("fishing/confidence",confidence_->value());
    store_.setValue("fishing/recastMs",recast_->value());
    store_.setValue("fishing/dropPx",drop_->value());
    store_.sync();
    if(onSettingsChanged)onSettingsChanged();
}
bool FishingControls::selectModel(const QString& path){
    if(!browse_->isEnabled())return false;
    QFile file(path);if(!file.open(QIODevice::ReadOnly)||file.size()>65536)return false;
    const auto json=QJsonDocument::fromJson(file.readAll()).object();
    auto labels=json["classes"].toArray();
    const bool supported=(labels.size()==1 && labels.contains("bobber")) ||
        (labels.size()==2 && labels.contains("on_water") && labels.contains("under_water"));
    if(json["schema"]!="apollo.aim-model/1" || !supported ||
       !QFileInfo(QDir(QFileInfo(path).absolutePath()).filePath(json["model"].toString())).isFile())return false;
    disarm();model_->setText(QFileInfo(path).absoluteFilePath());model_->setToolTip(model_->text());changed();return true;
}
void FishingControls::setAvailability(bool running,bool available,const QString& reason){
    const bool nextAvailable=running && available && QFileInfo(model_->text()).isFile();
    if(availabilityInitialized_ && running_==running && transportAvailable_==available &&
       availabilityReason_==reason && available_==nextAvailable)return;
    availabilityInitialized_=true;running_=running;transportAvailable_=available;availabilityReason_=reason;
    available_=nextAvailable;browse_->setEnabled(!running);
    if(!available_)disarm();enable_->setEnabled(available_);
    if(!running)setStatus("Choose a model, then start vision.");
    else if(!available)setStatus(reason);
    else if(!enabled())setStatus("Auto-fishing off. Equip a rod, face water, then enable.");
}
void FishingControls::setStatus(const QString& text){
    if(status_->text()==text)return;
    status_->setText(text);
    if(onStatusChanged)onStatusChanged(text);
}
}
