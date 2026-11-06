#include "aim_controls.h"
#include "cv/model_path.h"
#include "value_controls.h"
#include "controller_labels.h"
#include "script_controls_style.h"
#include <QFrame>
#include <QCheckBox>
#include <QComboBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFile>
#include <QDir>
#include <QJsonDocument>
#include <QJsonArray>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QShowEvent>
#include <QRegularExpression>
#include <QSet>
#include <QSpinBox>
#include <QStringList>
#include <QToolButton>
#include <QVBoxLayout>

namespace apollo::app {
AimControls::AimControls(QSettings& settings, QWidget* parent):QWidget(parent),store_(settings) {
    setObjectName("aimControls");
    auto* layout=new QVBoxLayout(this); layout->setContentsMargins(0,0,0,0); layout->setSpacing(16);
    layout->setSizeConstraint(QLayout::SetMinimumSize);
    layout->addWidget(scriptHeading("TARGETING", "Aim Engine", "Choose your activation button and assistance strength."));
    auto* modelGroup=new QGroupBox("Detection model");modelGroup->setObjectName("aimModelGroup");
    auto* modelLayout=new QVBoxLayout(modelGroup);
    auto* modelRow=new QHBoxLayout;
    model_=new QLineEdit(store_.value("aim/model").toString()); model_->setObjectName("aimModel");
    model_->setReadOnly(true); model_->setPlaceholderText("Trained model (.json)"); model_->setMinimumWidth(0);
    model_->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
    model_->setToolTip(model_->text());
    browse_=new QPushButton("Choose model..."); browse_->setObjectName("aimBrowseModel");
    modelRow->addWidget(model_,1); modelRow->addWidget(browse_); modelLayout->addLayout(modelRow);
    auto* modelHelp=new QLabel("Choose the Apollo .json file saved with your trained model.");
    modelHelp->setWordWrap(true); modelHelp->setProperty("role","hint"); modelLayout->addWidget(modelHelp);
    modelSummary_=new QLabel; modelSummary_->setObjectName("aimModelSummary"); modelSummary_->setWordWrap(true);
    modelSummary_->setTextFormat(Qt::PlainText); modelSummary_->setProperty("role","hint"); modelLayout->addWidget(modelSummary_);
    updateModelSummary();
    layout->addWidget(modelGroup);
    auto* gameGroup=new QGroupBox("Game");gameGroup->setObjectName("aimGameGroup");
    auto* gameLayout=new QVBoxLayout(gameGroup);auto* gameRow=new QHBoxLayout;
    game_=new ValueComboBox;game_->setObjectName("aimGame");game_->setAccessibleName("Game");
    game_->setMinimumWidth(0);game_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    game_->addItem("Sign in to load games",QString{});game_->setEnabled(false);
    refreshGames_=new QPushButton("Refresh");refreshGames_->setObjectName("aimRefreshGames");
    gameRow->addWidget(game_,1);gameRow->addWidget(refreshGames_);gameLayout->addLayout(gameRow);
    gameStatus_=new QLabel("Apollo prepares the approved model automatically.");gameStatus_->setObjectName("aimGameStatus");
    gameStatus_->setTextFormat(Qt::PlainText);gameStatus_->setWordWrap(true);gameStatus_->setProperty("role","hint");
    gameLayout->addWidget(gameStatus_);layout->addWidget(gameGroup);gameGroup->hide();
    connect(refreshGames_,&QPushButton::clicked,this,&AimControls::requestGames);
    connect(game_,&QComboBox::currentIndexChanged,this,[this]{
        if(!managed_||loadingProfile_||gameLocked_)return;
        const auto target=game_->currentData().toString();if(target==selectedGame_)return;
        disarm();selectedGame_=target;store_.setValue("aim/selectedGame",selectedGame_);loadGame();changed();
        if(onGameChanged)onGameChanged();
    });
    enable_=new QCheckBox("Enable aiming"); enable_->setObjectName("aimEnabled"); enable_->setEnabled(false); layout->addWidget(enable_);
    enable_->setProperty("role","output");
    enable_->setToolTip("Hold the selected button for aim assistance. Your right stick passes through: moving away takes priority, and larger movements fade out assistance.");
    auto* form=new QFormLayout; form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow); layout->addLayout(form);
    button_=new ValueComboBox; button_->setObjectName("aimButton"); button_->setMinimumHeight(30);
    button_->addItems(titanControlLabels());
    button_->setCurrentIndex(std::clamp(store_.value("aim/button",16).toInt(),0,17)); form->addRow("Hold to assist",button_);
    button_->setAccessibleName("Hold to assist");
    teamFilter_=new ValueComboBox; teamFilter_->setObjectName("aimTeamFilter"); teamFilter_->setMinimumHeight(30);
    teamFilter_->addItem("Disabled","off"); teamFilter_->addItem("Red enemies / blue teammates","red_blue");
    const auto savedFilter=teamFilter_->findData(store_.value("aim/teamFilter","off").toString());
    teamFilter_->setCurrentIndex(savedFilter<0?0:savedFilter); teamFilter_->setAccessibleName("Enemy filter");
    teamFilter_->setToolTip("Red/blue mode requires red enemy outline or nameplate evidence and rejects blue teammates or uncertain targets. It can filter a generic Hero model, but a model trained with enemy and teammate classes is still preferable. Use Disabled for other team colors or games.");
    form->addRow("Enemy filter",teamFilter_);
    auto slider=[&](QVBoxLayout* parent,const QString& label,const QString& key,int lower,int upper,int value,
                   const QString& suffix,const QString& hint) {
        auto* group=new QFrame;group->setProperty("role","controlCard"); auto* rows=new QVBoxLayout(group); rows->setContentsMargins(12,12,12,12); rows->setSpacing(8);
        auto* row=new QHBoxLayout; auto* name=new QLabel(label); row->addWidget(name); row->addStretch();
        auto* control=new ValueSpinBox; control->setMinimumHeight(30); control->setRange(lower,upper); control->setSuffix(suffix); control->setKeyboardTracking(false);
        control->setValue(store_.value("aim/"+key,value).toInt()); control->setObjectName("aim"+key);
        control->setFixedWidth(100); control->setAccessibleName(label); control->setToolTip(hint); name->setBuddy(control);
        row->addWidget(control); rows->addLayout(row);
        auto* track=new ValueSlider(Qt::Horizontal); track->setRange(lower,upper); track->setValue(control->value());
        track->setObjectName("aim"+key+"Slider"); track->setAccessibleName(label); track->setToolTip(hint);
        track->setMinimumHeight(24); rows->addWidget(track);
        auto* help=new QLabel(hint); help->setWordWrap(true); help->setProperty("role","hint"); rows->addWidget(help);
        connect(track,&QSlider::valueChanged,control,&QSpinBox::setValue);
        connect(control,&QSpinBox::valueChanged,track,&QSlider::setValue);
        connect(control,&QSpinBox::valueChanged,this,[this]{changed();}); parent->addWidget(group); return control;
    };
    strength_=slider(layout,"Assist strength","strength",0,100,20,"%","Controls the pull toward a target. Above 50% increases snap. Smoothing controls slowdown near the target; manual aim keeps priority.");
    strength_->setToolTip("Above 50%, pull ramps up. At 100%, gain is 8x; Smoothing still eases the approach. Stick output is capped at 100%.");
    confidence_=slider(layout,"Detection confidence","confidence",5,100,50,"%","Minimum model score to accept a detection. Higher values can miss players; confidence alone does not identify enemies or guarantee accuracy.");
    point_=slider(layout,"Aim point","point",0,100,50,"%","Position down the detected box: 0% top, 50% center, 100% bottom. This is a position estimate, not head detection.");
    auto* recoilGroup=new QGroupBox("Recoil resistance"); recoilGroup->setObjectName("aimRecoilGroup");
    auto* recoilLayout=new QVBoxLayout(recoilGroup); recoilLayout->setSpacing(12);
    recoil_=new QCheckBox("Enable recoil resistance while firing (R2 / RT)"); recoil_->setObjectName("aimRecoilEnabled");
    recoil_->setChecked(store_.value("aim/recoilEnabled",false).toBool()); recoilLayout->addWidget(recoil_);
    auto* recoilHelp=new QLabel("Requires Enable aiming and running vision. Applies while R2 / RT is held, even without a detected target. Release R2 / RT and your aim button after enabling. This adds a fixed stick correction; it does not measure the weapon's recoil.");
    recoilHelp->setWordWrap(true); recoilHelp->setProperty("role","hint"); recoilLayout->addWidget(recoilHelp);
    auto* recoilValues=new QWidget; auto* recoilRows=new QVBoxLayout(recoilValues); recoilRows->setContentsMargins(0,0,0,0); recoilRows->setSpacing(12);
    recoilX_=slider(recoilRows,"Horizontal resistance (X)","recoilX",-100,100,0,"%","0 leaves horizontal aim unchanged. Negative pulls left; positive pulls right. Manual stick movement keeps priority.");
    recoilY_=slider(recoilRows,"Vertical resistance (Y)","recoilY",-100,100,10,"%","Positive pulls down to counter upward recoil; negative pulls up. Start low and increase until the climb is reduced.");
    recoilValues->setEnabled(recoil_->isChecked()); recoilLayout->addWidget(recoilValues); layout->addWidget(recoilGroup);
    connect(recoil_,&QCheckBox::toggled,this,[this,recoilValues](bool enabled) {
        recoilValues->setEnabled(enabled); changed();
        if(onRecoilToggled) onRecoilToggled();
    });
    auto* tuning=new QToolButton; tuning->setText("More tuning"); tuning->setObjectName("aimMoreTuning");
    tuning->setCheckable(true); tuning->setToolButtonStyle(Qt::ToolButtonTextBesideIcon); tuning->setArrowType(Qt::RightArrow); layout->addWidget(tuning);
    auto* detail=new QWidget; auto* detailLayout=new QVBoxLayout(detail); detailLayout->setContentsMargins(0,0,0,0); detailLayout->setSpacing(16);
    radius_=slider(detailLayout,"Target radius","radius",20,960,240," px","Target acquisition area around the capture center. Smaller values limit new targets to those near your crosshair.");
    deadzone_=slider(detailLayout,"Deadzone compensation","deadzone",0,30,15,"%","Minimum pull outside the stopping zone. Increase if aim stalls; reduce if it jumps across targets.");
    settle_=slider(detailLayout,"Stopping distance","settle",0,20,3," px","Stop each axis this close to the aim point. Increase to reduce small movements around the target.");
    smoothing_=slider(detailLayout,"Smoothing","smoothing",0,200,35,"","Higher values slow the pull sooner as you approach the aim point. Keeps strong pull farther away, even at 100% strength. 0 adds no extra slowdown.");
    lead_=slider(detailLayout,"Motion lead","lead",0,100,0," ms","Predict ahead of target motion. Start at 0 ms; camera motion also affects this estimate.");
    detail->hide(); layout->addWidget(detail); connect(tuning,&QToolButton::toggled,this,[detail,tuning](bool checked) {
        detail->setVisible(checked); tuning->setArrowType(checked?Qt::DownArrow:Qt::RightArrow);
    });
    status_=new QLabel("Choose a trained model to begin."); status_->setWordWrap(true); status_->setObjectName("aimStatus"); layout->addWidget(status_);
    status_->setProperty("role","status");
    connect(browse_,&QPushButton::clicked,this,[this] {
        const auto path=QFileDialog::getOpenFileName(this,"Apollo aim model",model_->text(),"Apollo model manifest (*.json)");
        if(path.isEmpty()) return;
        if(!selectModel(path))setStatus("This model could not be loaded. Choose an Apollo model JSON with its ONNX file beside it.");
    });
    connect(button_,&QComboBox::currentIndexChanged,this,[this] {
        changed();
        if(onHoldButtonChanged) onHoldButtonChanged();
    });
    connect(teamFilter_,&QComboBox::currentIndexChanged,this,[this] { changed(); });
    connect(enable_,&QCheckBox::toggled,this,[this](bool enabled) {
        if(enabled && !available_) { QSignalBlocker blocker(enable_); enable_->setChecked(false); return; }
        if(onEnabledChanged) onEnabledChanged(enabled);
    });
}
unsigned AimControls::button() const { return static_cast<unsigned>(button_->currentIndex()); }
void AimControls::setRemotePlay(bool remote) {
    if(remotePlay_==remote)return;
    disarm();remotePlay_=remote;
    for(auto* control:{lead_,smoothing_}) {
        const QSignalBlocker blocker(control);
        control->setValue(store_.value(settingKey(control->objectName().mid(3),true),control==lead_?0:35).toInt());
        if(auto* slider=findChild<QSlider*>(control->objectName()+"Slider")){const QSignalBlocker blockSlider(slider);slider->setValue(control->value());}
    }
    changed();
}
QJsonObject AimControls::settings() const {
    return {{"aim_model",model_->text()},{"aim_button",static_cast<int>(button())},{"aim_revision",static_cast<qint64>(revision_)},
        {"aim_y",point_->value()/100.0},{"aim_strength",strength_->value()},{"aim_radius",radius_->value()},
        {"aim_smoothing_ms",smoothing_->value()},{"aim_confidence",confidence_->value()/100.0},{"aim_lead_ms",lead_->value()},
        {"aim_deadzone",deadzone_->value()},{"aim_settle_px",settle_->value()},{"aim_team_filter",teamFilter_->currentData().toString()},
        {"aim_recoil_enabled",recoilEnabled()},{"aim_recoil_x",recoilX()},{"aim_recoil_y",recoilY()}};
}
void AimControls::changed() {
    if(loadingProfile_)return;
    if(revision_==UINT32_MAX) { disarm(); setStatus("Restart Apollo to reset the settings counter."); return; }
    ++revision_;
    if(!managed_)store_.setValue("aim/model",model_->text());
    if(managed_&&selectedGame_.isEmpty()){if(onSettingsChanged)onSettingsChanged();return;}
    store_.setValue(settingKey("button"),button_->currentIndex());
    store_.setValue(settingKey("teamFilter"),teamFilter_->currentData().toString());
    store_.setValue(settingKey("recoilEnabled"),recoilEnabled());
    for(auto* control:{point_,strength_,radius_,smoothing_,confidence_,lead_,deadzone_,settle_,recoilX_,recoilY_}) if(control)
        store_.setValue(settingKey(control->objectName().mid(3),control==lead_||control==smoothing_),control->value());
    if(onSettingsChanged) onSettingsChanged();
}
bool AimControls::enabled() const { return available_ && enable_->isChecked(); }
bool AimControls::recoilEnabled() const { return recoil_ && recoil_->isChecked(); }
int AimControls::recoilX() const { return recoilX_?recoilX_->value():0; }
int AimControls::recoilY() const { return recoilY_?recoilY_->value():0; }
void AimControls::disarm() { enable_->setChecked(false); }
void AimControls::updateModelSummary() {
    modelSummary_->clear(); modelSummary_->hide();
    QFile file(model_->text());
    if(!file.open(QIODevice::ReadOnly) || file.size()>64*1024)return;
    const auto manifest=QJsonDocument::fromJson(file.readAll()).object();
    if(manifest["schema"]!="apollo.aim-model/1")return;
    QStringList classes; bool teamLabels=false;
    for(const auto& value:manifest["classes"].toArray()) {
        if(!value.isString())continue;
        const auto label=value.toString(); classes.append(label);
        const auto normalized=label.toLower();
        teamLabels|=normalized.contains("enemy") || normalized.contains("enemies") || normalized.contains("ally") ||
            normalized.contains("allies") || normalized.contains("friend") || normalized.contains("teammate");
    }
    if(classes.isEmpty())return;
    QString summary="Model classes: "+classes.mid(0,8).join(", ");
    if(classes.size()>8)summary+=QString(" (+%1 more)").arg(classes.size()-8);
    summary+=".";
    if(!teamLabels)summary+=" These labels do not identify teams. Use the Enemy filter for red enemies and blue teammates; a high confidence score alone cannot separate them.";
    modelSummary_->setText(summary); modelSummary_->show();
}
bool AimControls::acceptsModel(const QString& path) const {
    QFile file(path);if(!file.open(QIODevice::ReadOnly)||file.size()>65536)return false;
    const auto manifest=QJsonDocument::fromJson(file.readAll()).object();
    const auto model=manifest["model"].toString();
    return manifest["schema"]=="apollo.aim-model/1"&&!manifest["classes"].toArray().isEmpty()&&
        cv::distributedModelFile(QDir(QFileInfo(path).absolutePath()).filePath(model));
}
bool AimControls::selectModel(const QString& path) {
    if(!browse_->isEnabled()||!acceptsModel(path))return false;
    disarm();model_->setText(QFileInfo(path).absoluteFilePath());model_->setToolTip(path);updateModelSummary();changed();return true;
}
void AimControls::setAvailability(bool running,bool available,const QString& reason) {
    available_=running && available && QFileInfo(model_->text()).isFile();
    browse_->setEnabled(!running);
    browse_->setToolTip(running?"Stop vision to choose another model.":"Choose the Apollo .json file saved with your trained model.");
    if(!available_) disarm();
    enable_->setEnabled(available_);
    if(!running) setStatus(managed_?"Choose a game, then start vision.":"Choose a model, then start vision.");
    else if(!available) setStatus(reason);
    else if(!enabled()) setStatus("Aiming is off. Enable it with the hold button released.");
}
void AimControls::setStatus(const QString& status) { if(status_->text()!=status) status_->setText(status); }
QString AimControls::settingKey(const QString& key,bool transport) const {
    if(managed_)return "aim/games/"+selectedGame_+"/"+(transport&&remotePlay_?"remotePlay/":"")+key;
    return (transport&&remotePlay_?"remotePlay/aim/":"aim/")+key;
}
void AimControls::loadGame(){
    loadingProfile_=true;disarm();available_=false;enable_->setEnabled(false);model_->clear();updateModelSummary();
    button_->setCurrentIndex(std::clamp(store_.value(settingKey("button"),16).toInt(),0,17));
    const auto filter=teamFilter_->findData(store_.value(settingKey("teamFilter"),"off"));teamFilter_->setCurrentIndex(filter<0?0:filter);
    recoil_->setChecked(store_.value(settingKey("recoilEnabled"),false).toBool());
    const std::pair<QSpinBox*,int> defaults[]={{point_,50},{strength_,20},{radius_,240},{smoothing_,35},{confidence_,50},
        {lead_,0},{deadzone_,15},{settle_,3},{recoilX_,0},{recoilY_,10}};
    for(const auto& [control,value]:defaults)control->setValue(store_.value(settingKey(control->objectName().mid(3),control==lead_||control==smoothing_),value).toInt());
    loadingProfile_=false;
}
void AimControls::useManagedModels(){
    if(managed_)return;
    // Existing live Aim users used Overwatch. Copy tuning once, retaining the
    // original owner profile and keeping transport timing separate.
    if(!store_.value("aim/gamesMigrated",false).toBool()){
        for(const auto& key:store_.allKeys()){
            QString destination;
            if(key.startsWith("aim/")&&key.count('/')==1&&key!="aim/model"&&key!="aim/selectedGame")destination="aim/games/overwatch/"+key.mid(4);
            if(key.startsWith("remotePlay/aim/"))destination="aim/games/overwatch/remotePlay/"+key.mid(15);
            if(!destination.isEmpty()&&!store_.contains(destination))store_.setValue(destination,store_.value(key));
        }
        store_.setValue("aim/gamesMigrated",true);
    }
    managed_=true;findChild<QGroupBox*>("aimModelGroup")->hide();findChild<QGroupBox*>("aimGameGroup")->show();
    loadGame();setStatus("Choose a game, then start vision.");
}
void AimControls::requestGames(){
    if(!managed_||(gameLocked_&&!(allowInitialCatalog_&&selectedGame_.isEmpty()))||catalogPending_)return;
    catalogPending_=true;
    refreshGames_->setEnabled(false);gameStatus_->setText("Loading available games...");
    if(onGamesRequested)onGamesRequested();
    else setGames({},"Sign in to load available games.");
}
void AimControls::showEvent(QShowEvent* event){QWidget::showEvent(event);if(managed_)requestGames();}
void AimControls::setGameSelectionLocked(bool locked,bool allowInitialCatalog){
    gameLocked_=locked;allowInitialCatalog_=allowInitialCatalog;game_->setEnabled(!locked&&game_->count()>1);
    refreshGames_->setEnabled(!locked&&!catalogPending_);
    game_->setToolTip(locked?"Stop vision before choosing another game.":"Apollo downloads this game's approved model when needed.");
}
void AimControls::setGames(const QJsonArray& games,const QString& error){
    catalogPending_=false;refreshGames_->setEnabled(!gameLocked_);
    if(gameLocked_&&!(allowInitialCatalog_&&selectedGame_.isEmpty()))return;
    // Initial startup can receive its first list before any model is chosen.
    // A late refresh cannot switch an already selected/running game.
    QString problem=error;QSet<QString> targets;
    static const QRegularExpression slug("^[a-z0-9][a-z0-9._-]{0,99}$");
    if(games.size()>64)problem="The game list is invalid. Retry Refresh.";
    for(const auto& value:games){const auto g=value.toObject();const auto target=g["target"].toString(),name=g["name"].toString();
        if(!slug.match(target).hasMatch()||target.contains("..")||target=="default"||name.trimmed().isEmpty()||name.size()>80||targets.contains(target)||
           std::any_of(name.begin(),name.end(),[](QChar c){return c.category()==QChar::Other_Control;}))problem="The game list is invalid. Retry Refresh.";
        targets.insert(target);
    }
    if(!problem.isEmpty()){gameStatus_->setText(problem);return;}
    const auto previous=selectedGame_;auto wanted=previous.isEmpty()?store_.value("aim/selectedGame","overwatch").toString():previous;
    {QSignalBlocker blocker(game_);game_->clear();game_->addItem("Choose a game",QString{});
        for(const auto& value:games){const auto g=value.toObject();game_->addItem(g["name"].toString(),g["target"].toString());}
        const auto index=game_->findData(wanted);game_->setCurrentIndex(index<0?0:index);selectedGame_=game_->currentData().toString();}
    game_->setEnabled(!gameLocked_&&!games.isEmpty());
    gameStatus_->setText(games.isEmpty()?"No games are available yet. Your provider needs to assign a model.":"Apollo prepares the approved model automatically.");
    if(selectedGame_!=previous){loadGame();changed();if(!selectedGame_.isEmpty())store_.setValue("aim/selectedGame",selectedGame_);}
    if(onGameChanged)onGameChanged(); // Refresh also rechecks the host assignment.
}
void AimControls::setGameModelStatus(const QString& text){if(managed_&&!catalogPending_)gameStatus_->setText(text);}
}
