#include "pitch_studio.h"
#include "dataset_studio.h"
#include "model_library.h"
#include "value_controls.h"
#include "smooth_list_widget.h"
#include "cv/worker_host.h"
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QGridLayout>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QSaveFile>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QShowEvent>
#include <QSlider>
#include <QSpinBox>
#include <QSplitter>
#include <QToolButton>
#include <QTextBrowser>
#include <QUuid>
#include <QVBoxLayout>
#ifdef Q_OS_WIN
#include <windows.h>
#endif
namespace apollo::app {
namespace {
QJsonObject read(const QString& path){QFile f(path);if(!f.open(QIODevice::ReadOnly))return {};return QJsonDocument::fromJson(f.readAll()).object();}
bool write(const QString& path,const QJsonObject& value){QSaveFile f(path);return f.open(QIODevice::WriteOnly)&&f.write(QJsonDocument(value).toJson())>=0&&f.commit();}
QRectF normalizedRect(const QJsonArray& a){return QRectF(QPointF(a[0].toDouble(),a[1].toDouble()),QPointF(a[2].toDouble(),a[3].toDouble()));}
QJsonArray coords(const QRectF& r){return {r.left(),r.top(),r.right(),r.bottom()};}
bool validRect(const QJsonArray& a){return a.size()==4&&a[0].toDouble()>=0&&a[1].toDouble()>=0&&a[2].toDouble()<=1&&a[3].toDouble()<=1&&a[2].toDouble()>a[0].toDouble()&&a[3].toDouble()>a[1].toDouble();}
bool missingBox(const QJsonObject& row){return row["review"]!="skipped"&&row["review"]!="approved"&&row["boxes"].toArray().isEmpty();}
bool needsCheck(const QJsonObject& row){return row["review"]!="skipped"&&(missingBox(row)||!row["flags"].toArray().isEmpty());}
bool rangeReady(const QJsonObject& labels){return (labels["range_start_set"].toBool()&&labels["range_end_set"].toBool())||(labels["range_edited"].toBool()&&!labels["prelabel"].toBool());}
QDateTime completedAt(const LocalModelRecord& model){
    const auto started=model.status["started_unix"].toDouble(),elapsed=model.status["elapsed_seconds"].toDouble(-1);
    if(started>0&&elapsed>=0)return QDateTime::fromMSecsSinceEpoch(qint64((started+elapsed)*1000)).toLocalTime();
    return model.lastSaved.isValid()?model.lastSaved:model.updated;
}
QString ballModelTitle(const LocalModelRecord& model){
    return QString("Version %1 | %2 | %3").arg(model.manifest["model_version"].toInt(1)).arg(completedAt(model).toString("MMM d, yyyy h:mm AP")).arg(model.name);
}
QString reviewReason(const QString& flag){
    if(flag=="missing_box")return "Missing ball box";
    if(flag=="recovered_box_check")return "Check model suggestion";
    if(flag=="low_confidence_recovery")return "Check low-confidence recovery";
    if(flag=="unbracketed_recovery")return "Not enough neighboring boxes to verify";
    if(flag=="extrapolated_recovery")return "Check estimate from one side of the gap";
    if(flag=="single_frame_box_check")return "Check frame suggestion";
    if(flag=="edited_check")return "Confirm your edit";
    if(flag=="position_jump")return "Position jumped";
    if(flag=="size_jump")return "Size changed suddenly";
    if(flag=="ambiguous_box")return "More than one possible ball";
    if(flag=="capture_gap")return "Capture frames missing";
    if(flag=="stationary_track")return "Box may be on a stationary object";
    if(flag=="large_box")return "Unusually large box";
    if(flag=="recording_interrupted_or_dropped")return "Check recording interruption";
    auto text=flag;text.replace('_',' ');return text;
}
}
PitchStudio::PitchStudio(const QString& directory,QWidget* parent):QWidget(parent),directory_(directory),settings_(std::make_unique<QSettings>(directory+"/pitch-studio.ini",QSettings::IniFormat)) {
    setObjectName("pitchStudio");auto* layout=new QVBoxLayout(this);layout->setSpacing(4);
    auto* projectRow=new QHBoxLayout;auto* create=new QPushButton("New pitch project...");create->setObjectName("pitchNew");auto* open=new QPushButton("Open project...");open->setObjectName("pitchOpen");
    projectLabel_=new QLineEdit;projectLabel_->setReadOnly(true);projectLabel_->setPlaceholderText("Collect pitches, review replays, train a new model version");
    projectRow->addWidget(create);projectRow->addWidget(open);projectRow->addWidget(projectLabel_,1);layout->addLayout(projectRow);
    trainingModelControls_=new QWidget;auto* modelLayout=new QVBoxLayout(trainingModelControls_);modelLayout->setContentsMargins(0,0,0,0);modelLayout->setSpacing(2);
    auto* modelRow=new QHBoxLayout;modelRow->addWidget(new QLabel("Build on"));
    trainingModel_=new ValueComboBox;trainingModel_->setObjectName("pitchTrainingModel");trainingModel_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);trainingModel_->setMinimumContentsLength(22);modelRow->addWidget(trainingModel_,1);
    trainingModel_->setToolTip("Latest completed automatically follows your newest finished ball model. Choose an older version to keep building from that version instead.");
    trainingModelDetails_=new QPushButton("Model details");trainingModelDetails_->setObjectName("pitchModelDetails");modelRow->addWidget(trainingModelDetails_);
    auto* refreshModels=new QPushButton("Refresh");refreshModels->setObjectName("pitchRefreshModels");modelRow->addWidget(refreshModels);modelLayout->addLayout(modelRow);
    trainingModelInfo_=new QLabel;trainingModelInfo_->setObjectName("pitchTrainingModelInfo");trainingModelInfo_->setWordWrap(true);trainingModelInfo_->setTextFormat(Qt::PlainText);modelLayout->addWidget(trainingModelInfo_);layout->addWidget(trainingModelControls_);
    auto* setupToggle=new QToolButton;setupToggle->setText("Collection and training setup");setupToggle->setCheckable(true);setupToggle->setChecked(false);setupToggle->setObjectName("pitchSetupToggle");layout->addWidget(setupToggle);
    auto* setupArea=new QScrollArea;setupArea->setWidgetResizable(true);setupArea->setMaximumHeight(250);setupArea->setMinimumHeight(140);
    setup_=new QWidget;auto* form=new QFormLayout(setup_);form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    session_=new QLineEdit("session-"+QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss"));session_->setObjectName("pitchSession");form->addRow("Recording session",session_);
    split_=new ValueComboBox;split_->addItems({"Training","Validation","Test"});split_->setObjectName("pitchSplit");form->addRow("Entire session belongs to",split_);
    QSettings cv(directory+"/cv.ini",QSettings::IniFormat),annotation(directory+"/annotation.ini",QSettings::IniFormat),training(directory+"/training.ini",QSettings::IniFormat);
    parentPath_=cv.value("swing/model").toString();
    sam_=new QLineEdit(annotation.value("model").toString());sam_->setObjectName("pitchSam");
    {
        auto* row=new QHBoxLayout;sam_->setMinimumWidth(0);row->addWidget(sam_,1);auto* choose=new QPushButton("Choose...");row->addWidget(choose);form->addRow("SAM 3 folder",row);
        connect(choose,&QPushButton::clicked,this,[this]{auto path=QFileDialog::getExistingDirectory(this,"SAM 3 folder",sam_->text());if(!path.isEmpty()){sam_->setText(path);saveConfig();}});
    }
    auto number=[&](const QString& name,const QString& id,int low,int high,int value,const QString& suffix){auto* field=new ValueSpinBox;field->setObjectName(id);field->setRange(low,high);field->setValue(value);field->setSuffix(suffix);field->setKeyboardTracking(false);form->addRow(name,field);return field;};
    confidence_=number("SAM confidence","pitchConfidence",5,95,25,"%");epochs_=number("Train batch epochs","pitchEpochs",1,1000,training.value("Epochs",100).toInt(),"");
    streak_=number("Initial short-gap neighbor streak","pitchStreak",2,30,3,"");gap_=number("Initial short-gap limit","pitchGap",15,150,40," ms");storage_=number("Project recording limit","pitchStorage",1,200,20," GB");
    streak_->setToolTip("For the initial short-gap pass after SAM. Find missing boxes checks the entire selected range.");gap_->setToolTip(streak_->toolTip());
    recoveryConfidence_=number("Gap-fill model confidence","pitchRecoveryConfidence",1,95,15,"%");
    recoveryConfidence_->setToolTip("Starting confidence for the latest ball model. Missing frames retry down to the minimum below, then use SAM 3. Every recovered box needs review.");
    recoveryFloor_=number("Minimum retry confidence","pitchRecoveryFloor",1,95,1,"%");
    recoveryFloor_->setToolTip("Retries lower confidence in 5-point steps to this floor (or the starting confidence, if lower). Results are reused without running inference again at each step.");
    rangePreroll_=number("Frames before first ball","pitchRangePreroll",0,12,4,"");
    autoRecover_=new QCheckBox("Fill missing boxes after labeling or adjusting a labeled range");autoRecover_->setObjectName("pitchAutoRecover");autoRecover_->setChecked(true);form->addRow(autoRecover_);
    latestRecovery_=new QCheckBox("Use the latest completed ball model to fill gaps");latestRecovery_->setObjectName("pitchLatestRecovery");latestRecovery_->setChecked(true);form->addRow(latestRecovery_);
    latestRecovery_->setToolTip("Uses a completed ball-only export. When unchecked, gap filling uses the version selected in Build on.");
    autoLabel_=new QCheckBox("Label selected ranges automatically when collection stops");autoLabel_->setChecked(false);form->addRow(autoLabel_);
    discardOutside_=new QCheckBox("Delete outside frames after successful labeling");discardOutside_->setObjectName("pitchDiscardOutside");discardOutside_->setChecked(true);form->addRow(discardOutside_);
    discardOutside_->setToolTip("Permanently deletes recorded images before your start and after your end, only after that pitch's labels are saved. You cannot expand into deleted frames later. Uncheck to keep the full recording.");
    auto* help=new QLabel("Fit the strike-zone box tightly to the visible in-game rectangle. The SAM window must cover the ball's entire flight. Keep a whole recording session in one split. Train batch retains your starting model's original data and validation set.");help->setWordWrap(true);form->addRow(help);
    setupArea->setWidget(setup_);layout->addWidget(setupArea);setupArea->hide();connect(setupToggle,&QToolButton::toggled,setupArea,&QWidget::setVisible);
    const auto storedZone=cv.value("swing/zoneBox").toStringList();if(storedZone.size()==4){double x=storedZone[0].toDouble(),y=storedZone[1].toDouble();QJsonArray a{x,y,x+storedZone[2].toDouble(),y+storedZone[3].toDouble()};if(validRect(a))zone_=a;}
    auto* actions=new QGridLayout;int actionIndex=0;auto action=[&](QString text,QString id){auto* b=new QPushButton(text);b->setObjectName(id);actions->addWidget(b,actionIndex/3,actionIndex%3);++actionIndex;return b;};
    editZone_=action("Set strike-zone box","pitchEditZone");editFlight_=action("Set SAM window","pitchEditFlight");doneRegion_=action("Done adjusting","pitchRegionDone");
    editZone_->hide();editFlight_->hide();connect(setupToggle,&QToolButton::toggled,editZone_,&QWidget::setVisible);connect(setupToggle,&QToolButton::toggled,editFlight_,&QWidget::setVisible);
    collect_=action("Calibrate and collect","pitchCollect");stopCollect_=action("Stop collection","pitchStopCollect");label_=action("Label queued ranges","pitchLabel");label_->setToolTip("Set both start and end for each pitch first. SAM processes only those frames. Pitches without a range wait; approved and excluded pitches are kept.");layout->addLayout(actions);
    auto* rangeActions=new QHBoxLayout;
    findRanges_=new QPushButton("Find pitch ranges");findRanges_->setObjectName("pitchFindRanges");rangeActions->addWidget(findRanges_);
    recoverAll_=new QPushButton("Find missing in all pitches");recoverAll_->setObjectName("pitchRecoverAll");rangeActions->addWidget(recoverAll_);
    recoverAll_->setToolTip("Check missing boxes in every labeled pitch still awaiting review. Run the ball model across the whole queue, then load SAM 3 once for all remaining gaps. Approved, excluded, and unlabeled pitches are skipped. Suggestions still need review.");
    connect(recoverAll_,&QPushButton::clicked,this,[this]{recoveryTimer_.stop();run("recover");});
    findRanges_->setToolTip("Automatically fill unset boundaries: four frames before a reliable moving-ball sequence, and the first frame of the strike zone's sustained return. Uses the latest ball model and recorded zone scores. Existing boundaries stay unchanged; review and adjust before labeling. No images are deleted by this step.");
    showPastBatches_=new QCheckBox("Show past batches");showPastBatches_->setObjectName("pitchShowPastBatches");showPastBatches_->setToolTip("View submitted pitches and their training status. Their source frames and reviews are kept; they are not added again to new batches.");rangeActions->addWidget(showPastBatches_);rangeActions->addStretch();layout->addLayout(rangeActions);
    connect(findRanges_,&QPushButton::clicked,this,[this]{recoveryTimer_.stop();run("ranges");});
    connect(showPastBatches_,&QCheckBox::toggled,this,[this]{if(saveFrame())refreshPitches();});
    auto* splitView=new QSplitter;pitches_=new SmoothListWidget;pitches_->setObjectName("pitchList");pitches_->setUniformItemSizes(true);pitches_->setMinimumWidth(100);pitches_->setMaximumWidth(180);splitView->addWidget(pitches_);
    auto* view=new QWidget;auto* viewLayout=new QVBoxLayout(view);viewLayout->setContentsMargins(0,0,0,0);viewLayout->setSpacing(4);
    canvas_=new AnnotationCanvas;canvas_->setObjectName("pitchCanvas");canvas_->setMinimumHeight(280);canvas_->setMinimumWidth(180);viewLayout->addWidget(canvas_,1);
    timeline_=new ValueSlider(Qt::Horizontal);timeline_->setObjectName("pitchTimeline");viewLayout->addWidget(timeline_);
    frameInfo_=new QLabel;frameInfo_->setWordWrap(true);viewLayout->addWidget(frameInfo_);
    auto* transport=new QHBoxLayout;play_=new QPushButton("Play replay");play_->setObjectName("pitchPlay");transport->addWidget(play_);
    playSpeed_=new ValueComboBox;playSpeed_->addItem("Quarter speed",.25);playSpeed_->addItem("Half speed",.5);playSpeed_->addItem("Normal speed",1.);playSpeed_->setCurrentIndex(1);transport->addWidget(playSpeed_);
    first_=new QPushButton("Set pitch start");first_->setObjectName("pitchStartHere");last_=new QPushButton("Set pitch end");last_->setObjectName("pitchEndHere");transport->addWidget(first_);transport->addWidget(last_);viewLayout->addLayout(transport);
    last_->setToolTip("Save this pitch's end, then open the next pitch that still needs a start/end range. Set the start first. Finished and submitted pitches are skipped.");
    auto* gapActions=new QHBoxLayout;
    recover_=new QPushButton("Find missing boxes");recover_->setObjectName("pitchRecover");recover_->setToolTip("Try the latest ball model, lowering confidence for missing boxes, then SAM 3 for unresolved gaps. Compare measured boxes against neighboring positions and sizes. Recovered boxes remain flagged for review. Existing boxes and reviewed frames are kept.");gapActions->addWidget(recover_);
    nextMissing_=new QPushButton("Next missing box");nextMissing_->setObjectName("pitchNextMissing");gapActions->addWidget(nextMissing_);
    nextCheck_=new QPushButton("Next check");nextCheck_->setObjectName("pitchNextCheck");gapActions->addWidget(nextCheck_);viewLayout->addLayout(gapActions);
    auto* suggestRow=new QHBoxLayout;
    suggest_=new QPushButton("Suggest this frame");suggest_->setObjectName("pitchSuggest");suggestRow->addWidget(suggest_);
    suggest_->setToolTip("Suggest one ball box for the current missing frame, or retry an unedited frame suggestion. Check it, then Accept & next check. Existing edits and accepted frames are kept.");
    suggestEngine_=new ValueComboBox;suggestEngine_->setObjectName("pitchSuggestEngine");suggestEngine_->addItem("Latest ball model","model");suggestEngine_->addItem("SAM 3","sam3");suggestRow->addWidget(suggestEngine_);
    suggestEngine_->setToolTip("The first frame loads the model. Further frames reuse it while you review. Switching engines, starting training or vision, or five idle minutes releases it. Confidence retries reuse saved detections.");
    suggestRow->addWidget(new QLabel("Confidence"));suggestConfidence_=new ValueSlider(Qt::Horizontal);suggestConfidence_->setObjectName("pitchSuggestConfidence");suggestConfidence_->setRange(1,95);suggestConfidence_->setValue(15);suggestConfidence_->setMinimumWidth(65);suggestRow->addWidget(suggestConfidence_,1);
    suggestConfidence_->setToolTip("Lower values may recover a missed ball but can suggest false boxes. Applies only to Suggest this frame; does not change batch labeling or live vision.");
    suggestValue_=new QLabel("15%");suggestValue_->setObjectName("pitchSuggestValue");suggestValue_->setMinimumWidth(32);suggestRow->addWidget(suggestValue_);viewLayout->addLayout(suggestRow);
    recoveryInfo_=new QLabel;recoveryInfo_->setObjectName("pitchRecoveryInfo");recoveryInfo_->setWordWrap(true);viewLayout->addWidget(recoveryInfo_);
    reviewSummary_=new QLabel("Select a recording, set its start and end, then Label queued ranges.");reviewSummary_->setObjectName("pitchReviewSummary");reviewSummary_->setWordWrap(true);viewLayout->addWidget(reviewSummary_);
    flags_=new QListWidget;flags_->setObjectName("pitchFlags");flags_->setMaximumHeight(48);flags_->hide();viewLayout->addWidget(flags_);splitView->addWidget(view);splitView->setStretchFactor(1,1);layout->addWidget(splitView,1);
    reviewButtons_=new QWidget;auto* buttons=new QGridLayout(reviewButtons_);int reviewIndex=0;buttons->setContentsMargins(0,0,0,0);
    acceptFrame_=new QPushButton("Accept && next check");acceptFrame_->setObjectName("pitchAcceptFrame");skipFrame_=new QPushButton("Exclude && next check");skipFrame_->setObjectName("pitchSkipFrame");emptyFrame_=new QPushButton("No ball && next check");emptyFrame_->setObjectName("pitchEmptyFrame");
    acceptFrame_->setToolTip("Save this box, then jump to the next missing box in the selected range. Once misses are resolved, continue through the other checks.");
    emptyFrame_->setToolTip("Confirm that no baseball is visible in this frame, save it as an empty example, then continue.");
    approve_=new QPushButton("Approve pitch");approve_->setObjectName("pitchApprove");approve_->setToolTip("Save this pitch's approval, then open the next unfinished pitch. Approved and excluded pitches are skipped.");exclude_=new QPushButton("Exclude pitch");exclude_->setObjectName("pitchExclude");train_=new QPushButton("Train batch");train_->setObjectName("pitchTrain");
    for(auto* b:{acceptFrame_,skipFrame_,emptyFrame_,approve_,exclude_,train_}){buttons->addWidget(b,reviewIndex/3,reviewIndex%3);++reviewIndex;}layout->addWidget(reviewButtons_);
    summary_=new QLabel;summary_->setWordWrap(true);summary_->setObjectName("pitchSummary");layout->addWidget(summary_);
    progress_=new QProgressBar;progress_->hide();layout->addWidget(progress_);
    status_=new QLabel("Start capture, choose a project, fit both boxes, then calibrate while the game strike zone is visible.");status_->setWordWrap(true);status_->setObjectName("pitchStatus");layout->addWidget(status_);
    stopJob_=new QPushButton("Stop processing");stopJob_->hide();layout->addWidget(stopJob_);
    connect(refreshModels,&QPushButton::clicked,this,&PitchStudio::refreshTrainingModels);
    connect(trainingModel_,&QComboBox::currentIndexChanged,this,[this](int index){latestParent_=index==0;parentPath_=trainingModel_->currentData().toString();updateTrainingModel();recoveryModel();saveConfig();});
    connect(trainingModelDetails_,&QPushButton::clicked,this,[this]{
        const auto* model=selectedTrainingModel();if(!model)return;
        QDialog dialog(this);dialog.setObjectName("pitchModelDetailsDialog");dialog.setWindowTitle(ballModelTitle(*model));dialog.resize(760,640);
        auto* content=new QVBoxLayout(&dialog);auto* history=new QTextBrowser;history->setHtml(modelHistoryHtml(*model));content->addWidget(history);
        auto* close=new QDialogButtonBox(QDialogButtonBox::Close);connect(close,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);content->addWidget(close);dialog.exec();
    });
    connect(create,&QPushButton::clicked,this,[this]{if(busy()||collecting_)return;auto base=QFileDialog::getExistingDirectory(this,"Choose a folder for the new pitch project");if(base.isEmpty())return;auto path=QDir(base).filePath("pitch-batch-"+QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss"));if(!QDir().mkpath(path+"/pitches")||!write(path+"/pitch-project.json",{{"schema","apollo.pitch-project/1"},{"created",QDateTime::currentDateTimeUtc().toString(Qt::ISODate)}})){status_->setText("Could not create project.");return;}openProject(path);saveConfig();});
    connect(open,&QPushButton::clicked,this,[this]{if(busy()||collecting_)return;auto path=QFileDialog::getExistingDirectory(this,"Open pitch project",root_);if(!path.isEmpty())openProject(path);});
    connect(editZone_,&QPushButton::clicked,this,[this]{editRegion(1);});connect(editFlight_,&QPushButton::clicked,this,[this]{editRegion(2);});connect(doneRegion_,&QPushButton::clicked,this,[this]{editRegion(0);});
    connect(collect_,&QPushButton::clicked,this,&PitchStudio::collect);connect(stopCollect_,&QPushButton::clicked,this,&PitchStudio::stopCollection);
    connect(label_,&QPushButton::clicked,this,[this]{queued_=false;run("annotate");});
    connect(pitches_,&QListWidget::currentRowChanged,this,&PitchStudio::loadPitch);
    connect(timeline_,&QSlider::valueChanged,this,[this](int row){if(!loading_){replay_.stop();play_->setText("Play replay");showFrame(row);}});
    connect(flags_,&QListWidget::itemClicked,this,[this](QListWidgetItem* item){replay_.stop();showFrame(item->data(Qt::UserRole).toInt());});
    connect(play_,&QPushButton::clicked,this,[this]{if(replay_.isActive()){replay_.stop();play_->setText("Play replay");return;}if(frameRow_<0||!saveFrame())return;const auto frames=pitch_["frames"].toArray();if(frameRow_>=timeline_->maximum())showFrame(timeline_->minimum());playbackStartNs_=frames[frameRow_].toObject()["captured_ns"].toInteger();playbackClock_.start();replay_.start(16);play_->setText("Pause");});
    connect(&replay_,&QTimer::timeout,this,[this]{const auto frames=pitch_["frames"].toArray();const auto time=playbackStartNs_+qint64(playbackClock_.elapsed()*1e6*playSpeed_->currentData().toDouble());int row=frameRow_;while(row<timeline_->maximum()&&frames[row+1].toObject()["captured_ns"].toInteger()<=time)++row;if(row!=frameRow_)showFrame(row);if(row>=timeline_->maximum()){replay_.stop();play_->setText("Play replay");}});
    canvas_->onChanged=[this]{if(!loading_&&!editMode_){dirty_=true;replay_.stop();saveFrame();}};
    canvas_->onDetectionRegionChanged=[this]{if(editMode_==1)zone_=coords(canvas_->detectionRegion());if(editMode_==2)flight_=coords(canvas_->detectionRegion());saveConfig();};
    connect(acceptFrame_,&QPushButton::clicked,this,[this]{finishFrame();});connect(skipFrame_,&QPushButton::clicked,this,[this]{finishFrame(true);});connect(emptyFrame_,&QPushButton::clicked,this,[this]{finishFrame(false,true);});
    connect(nextMissing_,&QPushButton::clicked,this,[this]{advanceCheck(true);});connect(nextCheck_,&QPushButton::clicked,this,[this]{advanceCheck();});
    connect(recover_,&QPushButton::clicked,this,[this]{recoveryTimer_.stop();run("recover",true);});
    connect(suggest_,&QPushButton::clicked,this,[this]{recoveryTimer_.stop();run("suggest",true);});
    connect(suggestConfidence_,&QSlider::valueChanged,this,[this](int value){suggestValue_->setText(QString::number(value)+"%");if(suggestEngine_->currentData()=="sam3")suggestSamConfidence_=value;else suggestModelConfidence_=value;saveConfig();});
    connect(suggestEngine_,&QComboBox::currentIndexChanged,this,[this]{suggestConfidence_->setValue(suggestEngine_->currentData()=="sam3"?suggestSamConfidence_:suggestModelConfidence_);saveConfig();});
    recoveryTimer_.setSingleShot(true);recoveryTimer_.setInterval(750);
    connect(&recoveryTimer_,&QTimer::timeout,this,[this]{
        if(closing_||!autoRecover_->isChecked()||labels_["prelabel"].toBool()||labels_["review"]!="pending")return;
        if(busy()||collecting_||editMode_||(canProcess&&!canProcess())){status_->setText("Gap filling is waiting for collection, live vision, or the current processing job to stop.");recoveryTimer_.start(1500);return;}
        run("recover",true);
    });
    connect(autoRecover_,&QCheckBox::toggled,this,[this](bool enabled){if(!enabled)recoveryTimer_.stop();saveConfig();});
    connect(latestRecovery_,&QCheckBox::toggled,this,[this]{recoveryModel();saveConfig();});
    connect(discardOutside_,&QCheckBox::toggled,this,[this]{saveConfig();refreshReview();});
    connect(first_,&QPushButton::clicked,this,[this]{setBoundary(true);});connect(last_,&QPushButton::clicked,this,[this]{setBoundary(false);});
    connect(approve_,&QPushButton::clicked,this,[this]{approvePitch(true);});connect(exclude_,&QPushButton::clicked,this,[this]{approvePitch(false);});connect(train_,&QPushButton::clicked,this,&PitchStudio::trainBatch);
    connect(stopJob_,&QPushButton::clicked,this,[this]{queued_=false;QFile f(cancelPath_);if(f.open(QIODevice::WriteOnly))f.close();status_->setText("Stopping; saved work is retained.");});
    process_.setProcessChannelMode(QProcess::SeparateChannels);connect(&process_,&QProcess::readyReadStandardOutput,this,&PitchStudio::readOutput);connect(&process_,&QProcess::readyReadStandardError,this,[this]{errors_+=process_.readAllStandardError();if(errors_.size()>32000)errors_=errors_.right(32000);});
#ifdef Q_OS_WIN
    process_.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* args){args->flags|=CREATE_NO_WINDOW;});
#endif
    connect(&process_,&QProcess::finished,this,[this](int code,QProcess::ExitStatus exit){readOutput();const auto completed=action_;action_.clear();if(!terminal_)status_->setText("Processing stopped: "+QString::fromUtf8(errors_).right(500));refreshPitches();loadPitch(pitches_->currentRow());updateControls();if(onBusyChanged)onBusyChanged();
        if(closing_||code||exit!=QProcess::NormalExit||QFileInfo::exists(cancelPath_))return;
        if(completed=="ranges"&&!labels_.isEmpty())showFrame(labels_["first"].toInt());
        if(completed=="recover"&&jobResult_["remaining"].toInt()>0){const bool selected=rangeRecovery_;QTimer::singleShot(0,this,[this,selected]{if(!closing_)run("recover_sam",selected);});}
        if((completed=="recover"||completed=="recover_sam")&&rangeRecovery_){const auto message=status_->text();advanceCheck(false,true);status_->setText(message);}
        if(completed=="annotate"&&jobResult_["labeled_pitches"].toInt()>0&&autoRecover_->isChecked())QTimer::singleShot(0,this,[this]{if(!closing_)run("recover");});
        if(completed=="export"&&onTrainBatch){if(!onTrainBatch(parentPath_,jobResult_["data"].toString(),epochs_->value()))status_->setText("Batch exported. Training could not start; check GPU availability and model history.");}
    });
    connect(&process_,&QProcess::errorOccurred,this,[this](QProcess::ProcessError e){if(e==QProcess::FailedToStart){status_->setText("Could not start processing Python: "+process_.errorString());if(action_=="suggest"){recoveryInfo_->setText(status_->text());recoveryInfo_->setToolTip(status_->text());}action_.clear();updateControls();if(onBusyChanged)onBusyChanged();}});
    suggestionProcess_.setProcessChannelMode(QProcess::SeparateChannels);
#ifdef Q_OS_WIN
    suggestionProcess_.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* args){args->flags|=CREATE_NO_WINDOW;});
#endif
    connect(&suggestionProcess_,&QProcess::readyReadStandardOutput,this,&PitchStudio::readSuggestionOutput);
    connect(&suggestionProcess_,&QProcess::readyReadStandardError,this,[this]{suggestionErrors_+=suggestionProcess_.readAllStandardError();if(suggestionErrors_.size()>32000)suggestionErrors_=suggestionErrors_.right(32000);});
    connect(&suggestionProcess_,&QProcess::finished,this,[this]{
        readSuggestionOutput();suggestionReusable_=false;
        if(!suggestionActive_)return;
        suggestionActive_=false;action_.clear();
        const auto message="Frame worker stopped. Retry this frame. "+QString::fromUtf8(suggestionErrors_).right(300);
        refreshPitches();loadPitch(pitches_->currentRow());status_->setText(message);recoveryInfo_->setText(message);recoveryInfo_->setToolTip(message);updateControls();if(onBusyChanged)onBusyChanged();
    });
    connect(&suggestionProcess_,&QProcess::errorOccurred,this,[this](QProcess::ProcessError error){
        if(error!=QProcess::FailedToStart&&error!=QProcess::WriteError)return;
        suggestionReusable_=false;
        if(!suggestionActive_)return;
        suggestionActive_=false;action_.clear();
        const auto message="Could not run frame suggestion: "+suggestionProcess_.errorString()+". Please retry.";
        status_->setText(message);recoveryInfo_->setText(message);recoveryInfo_->setToolTip(message);updateControls();if(onBusyChanged)onBusyChanged();
    });
    connect(&poll_,&QTimer::timeout,this,&PitchStudio::poll);poll_.start(750);liveClock_.start();updateControls();
    auto saved=settings_->value("project").toString();if(!saved.isEmpty())QTimer::singleShot(0,this,[this,saved]{openProject(saved);});
}
PitchStudio::~PitchStudio(){stopForClose();}
bool PitchStudio::saveForUpdate(){if(busy()||collecting_||!saveFrame())return false;saveConfig();return true;}
void PitchStudio::showEvent(QShowEvent* event){QWidget::showEvent(event);refreshTrainingModels();}
const LocalModelRecord* PitchStudio::selectedTrainingModel() const{
    for(const auto& model:ballModels_)if(model.manifestPath==parentPath_)return &model;
    return nullptr;
}
void PitchStudio::refreshTrainingModels(){
    if(busy()||collecting_||closing_)return;
    QSettings training(directory_+"/training.ini",QSettings::IniFormat),cv(directory_+"/cv.ini",QSettings::IniFormat);QStringList roots;
    for(const auto& path:{parentPath_,cv.value("swing/model").toString()})if(QFileInfo(path).isFile()){
        QDir family(QFileInfo(path).absolutePath());family.cdUp();roots<<family.absolutePath();
    }
    const auto destination=training.value("destination").toString();if(!destination.isEmpty())roots<<destination;
    if(roots.isEmpty())roots<<directory_;
    roots.removeDuplicates();ballModels_.clear();
    for(auto& model:discoverLocalModels(directory_,roots)){
        if(model.completedExport&&model.status["state"]=="complete"&&model.manifest["classes"].toArray()==QJsonArray{"ball"}&&!model.checkpointPath.isEmpty()&&!model.receipt.isEmpty())ballModels_.push_back(std::move(model));
    }
    std::sort(ballModels_.begin(),ballModels_.end(),[](const auto& a,const auto& b){const auto at=completedAt(a),bt=completedAt(b);return at==bt?a.manifestPath<b.manifestPath:at>bt;});
    const auto previous=parentPath_;const QSignalBlocker blocker(trainingModel_);trainingModel_->clear();
    const auto newest=ballModels_.empty()?QString{}:ballModels_.front().manifestPath;
    trainingModel_->addItem(ballModels_.empty()?"Latest completed - no trainable ball model found":"Latest completed (automatic) - "+ballModelTitle(ballModels_.front()),newest);
    int chosen=0;
    for(const auto& model:ballModels_){
        trainingModel_->addItem(ballModelTitle(model),model.manifestPath);
        trainingModel_->setItemData(trainingModel_->count()-1,model.runDirectory,Qt::ToolTipRole);
        if(!latestParent_&&QFileInfo(model.manifestPath)==QFileInfo(parentPath_))chosen=trainingModel_->count()-1;
    }
    if(!latestParent_&&chosen==0){trainingModel_->addItem("Selected version unavailable - choose another model",parentPath_);chosen=trainingModel_->count()-1;}
    trainingModel_->setCurrentIndex(chosen);parentPath_=trainingModel_->currentData().toString();
    updateTrainingModel();recoveryModel();updateControls();if(previous!=parentPath_)saveConfig();
}
void PitchStudio::updateTrainingModel(){
    const auto* model=selectedTrainingModel();trainingModelDetails_->setEnabled(model!=nullptr);
    if(!model){trainingModelInfo_->setText("No completed ball model with a saved checkpoint and training history is available. Finish a ball-model training run, then Refresh.");trainingModelInfo_->setToolTip({});return;}
    QStringList details;details<<(latestParent_?"Automatically follows your newest completed ball model.":"Using this version until you choose another.");
    const auto images=model->receipt["images"].toObject();const QLocale locale;
    if(images["train"].isDouble())details<<locale.toString(images["train"].toInteger())+" training images";
    if(images["val"].isDouble())details<<locale.toString(images["val"].toInteger())+" validation images";
    if(model->completedEpochs>=0)details<<QString::number(model->completedEpochs)+" completed epochs";
    trainingModelInfo_->setText(details.join(" | "));trainingModelInfo_->setToolTip(model->manifestPath);
}
bool PitchStudio::busy() const{return process_.state()!=QProcess::NotRunning||suggestionActive_;}
QString PitchStudio::resource(const QString& installed,const QString& source)const{auto candidate=QDir(QCoreApplication::applicationDirPath()).filePath(installed);if(QFileInfo::exists(candidate))return candidate;QDir dir(QCoreApplication::applicationDirPath());for(int i=0;i<5;++i){candidate=dir.filePath(source);if(QFileInfo::exists(candidate))return candidate;if(!dir.cdUp())break;}return {};}
bool PitchStudio::openProject(const QString& path){if(busy()||collecting_)return false;auto meta=read(path+"/pitch-project.json");if(meta["schema"]!="apollo.pitch-project/1"){status_->setText("Choose a Pitch batches project folder.");return false;}if(!saveFrame()||!releaseSuggestionModel())return false;pitchSummaries_.clear();pitchFolder_.clear();root_=QFileInfo(path).absoluteFilePath();projectLabel_->setText(root_);settings_->setValue("project",root_);pitch_={};labels_={};frameRow_=-1;
    const auto config=read(root_+"/setup.json");if(validRect(config["zone"].toArray()))zone_=config["zone"].toArray();if(validRect(config["flight"].toArray()))flight_=config["flight"].toArray();
    if(config.contains("session"))session_->setText(config["session"].toString());split_->setCurrentIndex(std::max<qsizetype>(0,QStringList{"train","valid","test"}.indexOf(config["split"].toString("train"))));
    for(auto pair:{std::pair{confidence_,QString("confidence")},std::pair{epochs_,QString("epochs")},std::pair{streak_,QString("streak")},std::pair{gap_,QString("gap_ms")},std::pair{storage_,QString("storage_gb")}})if(config.contains(pair.second))pair.first->setValue(config[pair.second].toInt());autoLabel_->setChecked(config["auto_label"].toBool(false));
    {const QSignalBlocker a(autoRecover_),b(latestRecovery_),c(discardOutside_);autoRecover_->setChecked(config["auto_recover"].toBool(true));latestRecovery_->setChecked(config["latest_recovery_model"].toBool(true));discardOutside_->setChecked(config["discard_outside"].toBool(true));}
    recoveryConfidence_->setValue(config["recovery_confidence"].toInt(15));recoveryTimer_.stop();
    recoveryFloor_->setValue(config["recovery_floor"].toInt(1));rangePreroll_->setValue(config["range_preroll"].toInt(4));
    {const QSignalBlocker a(suggestEngine_),b(suggestConfidence_);suggestModelConfidence_=std::clamp(config["suggest_model_confidence"].toInt(15),1,95);suggestSamConfidence_=std::clamp(config["suggest_sam_confidence"].toInt(25),1,95);suggestEngine_->setCurrentIndex(config["suggest_engine"]=="sam3"?1:0);suggestConfidence_->setValue(suggestEngine_->currentIndex()?suggestSamConfidence_:suggestModelConfidence_);suggestValue_->setText(QString::number(suggestConfidence_->value())+"%");}
    parentPath_=config["parent"].toString(parentPath_);latestParent_=config["latest_training_model"].toBool(true);if(config.contains("model"))sam_->setText(config["model"].toString());refreshTrainingModels();recoveryModel();refreshPitches();updateControls();return true;}
void PitchStudio::saveConfig(){if(root_.isEmpty())return;write(root_+"/setup.json",{{"zone",zone_},{"flight",flight_},{"session",session_->text()},{"split",QStringList{"train","valid","test"}[split_->currentIndex()]},{"parent",parentPath_},{"latest_training_model",latestParent_},{"model",sam_->text()},{"confidence",confidence_->value()},{"epochs",epochs_->value()},{"streak",streak_->value()},{"gap_ms",gap_->value()},{"storage_gb",storage_->value()},{"auto_label",autoLabel_->isChecked()},{"discard_outside",discardOutside_->isChecked()},{"auto_recover",autoRecover_->isChecked()},{"latest_recovery_model",latestRecovery_->isChecked()},{"recovery_confidence",recoveryConfidence_->value()},{ "recovery_floor",recoveryFloor_->value()},{"range_preroll",rangePreroll_->value()},{"suggest_engine",suggestEngine_->currentData().toString()},{"suggest_model_confidence",suggestModelConfidence_},{"suggest_sam_confidence",suggestSamConfidence_}});}
QString PitchStudio::recoveryModel(bool forceLatest){
    QString selected=parentPath_;QString description="Selected training model";
    if(forceLatest||latestRecovery_->isChecked()){
        QSettings training(directory_+"/training.ini",QSettings::IniFormat);QStringList roots;
        if(QFileInfo(selected).isFile()){QDir family(QFileInfo(selected).absolutePath());family.cdUp();roots<<family.absolutePath();}
        const auto destination=training.value("destination").toString();if(!destination.isEmpty())roots<<destination;
        if(roots.isEmpty())roots<<directory_;
        QDateTime newest;
        for(const auto& model:discoverLocalModels(directory_,roots)){
            if(!model.completedExport||model.status["state"]!="complete"||model.manifest["classes"].toArray()!=QJsonArray{"ball"})continue;
            const auto completed=completedAt(model);
            if(!newest.isValid()||completed>newest){newest=completed;selected=model.manifestPath;description="Latest completed ball model";}
        }
    }
    const auto manifest=read(selected);
    if(manifest["classes"].toArray()!=QJsonArray{"ball"}){if(!forceLatest){recoveryInfo_->setText("Gap fill: choose a trained ball model in Build on.");recoveryInfo_->setToolTip({});}return {};}
    if(!forceLatest){recoveryInfo_->setText(QString("Gap fill: %1 | version %2 | %3").arg(QFileInfo(selected).completeBaseName()).arg(manifest["model_version"].toInt(1)).arg(description));recoveryInfo_->setToolTip(selected);}return selected;
}
void PitchStudio::offerFrame(const cv::FrameResult& frame){if(!isVisible()||frame.previewJpeg.isEmpty()||liveClock_.elapsed()<100)return;liveClock_.restart();live_=QImage::fromData(frame.previewJpeg,"JPEG");if(editMode_||pitch_.isEmpty()){loading_=true;canvas_->refreshImage(live_);loading_=false;}}
void PitchStudio::editRegion(int mode){if(busy()||collecting_)return;saveFrame();replay_.stop();if(mode&&!live_.isNull()){loading_=true;canvas_->setFrame(live_,{});loading_=false;}editMode_=mode;canvas_->setDetectionWindow(mode!=0);if(mode){canvas_->setDetectionLabel(mode==1?"Game strike zone":"Ball flight window");canvas_->setDetectionRegion(normalizedRect(mode==1?zone_:flight_));canvas_->setEditingDetectionArea(true);canvas_->fitToView();}else{canvas_->finishAreaEditing();if(frameRow_>=0)showFrame(frameRow_);}updateControls();saveConfig();}
void PitchStudio::collect(){if(root_.isEmpty()||busy()||!onCaptureCommand)return;editRegion(0);saveConfig();const QJsonObject config{{"operation","start"},{"project",root_},{"zone",zone_},{"flight",flight_},{"session",session_->text()},{"split",QStringList{"train","valid","test"}[split_->currentIndex()]},{"storage_gb",storage_->value()}};if(!onCaptureCommand(config)){status_->setText("Start capture first, then calibrate while the game strike zone is visible.");return;}collectionRequestedMs_=QDateTime::currentMSecsSinceEpoch();collecting_=true;queued_=false;status_->setText("Calibrating the current game rectangle. Keep the strike zone visible briefly, then take pitches.");updateControls();}
void PitchStudio::stopCollection(){if(onCaptureCommand)onCaptureCommand({{"operation","stop"}});collecting_=false;queued_=autoLabel_->isChecked();status_->setText("Collection stopped. Select each recording, set its start and end, then click Label queued ranges.");updateControls();}
void PitchStudio::poll(){if(root_.isEmpty())return;const auto state=read(root_+"/capture-status.json");if(collecting_ && (state["updated"].toDouble()*1000 >= collectionRequestedMs_ || QDateTime::currentMSecsSinceEpoch()-collectionRequestedMs_>5000)){const auto age=QDateTime::currentMSecsSinceEpoch()/1000.-state["updated"].toDouble();if(state["state"]=="error"||state["state"]=="stopped"||age>5){collecting_=false;status_->setText(state["message"].toString("Collection stopped or capture unavailable. Saved pitches are retained."));updateControls();}else status_->setText(QString("Collecting: %1 | Zone match %2% | %3 dropped frames | %4 pitches saved").arg(state["phase"].toString()).arg(int(state["zone_score"].toDouble()*100)).arg(state["dropped"].toInt()).arg(state["saved"].toInt()));}
    if(!busy())refreshPitches();if(queued_&&!collecting_&&!busy()&&(!canProcess||canProcess())&&state["state"]!="collecting"){queued_=false;run("annotate");}}
void PitchStudio::refreshBatchHistory(){
    submittedPitches_.clear();QDir history(root_+"/training-batches");
    for(const auto& name:history.entryList({"*.json"},QDir::Files,QDir::Name)){
        const auto record=read(history.filePath(name));if(record["schema"]!="apollo.pitch-training-batch/1")continue;
        auto state=record["state"].toString();
        if(state=="training"){
            auto status=read(record["run"].toString()+"/final-status.json");if(status.isEmpty())status=read(record["run"].toString()+"/status.json");
            if(status["state"]=="complete")state="trained";
            else if(status["state"]=="error"||status["state"]=="cancelled"||savedTrainingProcessEnded(record))continue;
        }
        if(state!="training"&&state!="trained")continue;
        for(const auto& entry:record["pitches"].toArray())submittedPitches_[entry.toObject()["id"].toString()]=state=="trained"?"Trained":"In training";
    }
}
void PitchStudio::refreshPitches(){const auto selected=pitches_->currentItem()?pitches_->currentItem()->data(Qt::UserRole).toString():QString{};refreshBatchHistory();int approved=0,frames=0,ready=0,waiting=0,number=0,archived=0;
    struct Entry {QString folder,text;int number;};std::vector<Entry> entries;
    QDir dir(root_+"/pitches");for(const auto& name:dir.entryList(QDir::Dirs|QDir::NoDotAndDotDot,QDir::Name)){++number;const auto folder=dir.filePath(name);const auto stamp=QString::number(QFileInfo(folder+"/pitch.json").lastModified().toMSecsSinceEpoch())+":"+QString::number(QFileInfo(folder+"/labels.json").lastModified().toMSecsSinceEpoch());
        auto cached=pitchSummaries_.value(folder);
        if(cached["stamp"]!=stamp){const auto data=read(folder+"/pitch.json");if(data.isEmpty())continue;const auto labels=read(folder+"/labels.json");const bool draft=labels.isEmpty()||labels["prelabel"].toBool();const auto retained=data["retained_range"].toArray();const auto state=labels["review"]=="approved"?"Approved":labels["review"]=="skipped"?"Excluded":draft?(rangeReady(labels)?"Ready to label":"Set range"):"Review labels";
            cached={{"stamp",stamp},{"count",retained.size()==2?retained[1].toInt()-retained[0].toInt()+1:data["frames"].toArray().size()},{"session",data["session"]},{"state",state},{"range_ready",rangeReady(labels)}};pitchSummaries_[folder]=cached;}
        const bool submitted=submittedPitches_.contains(name);archived+=submitted;frames+=cached["count"].toInt();
        const auto state=submitted?submittedPitches_[name]:cached["state"].toString();approved+=state=="Approved";ready+=state=="Ready to label";waiting+=state=="Set range";
        if(submitted&&!showPastBatches_->isChecked())continue;
        entries.push_back({folder,QString("Pitch %1 · %2\n%3 frames · %4").arg(number).arg(state).arg(cached["count"].toInt()).arg(cached["session"].toString()),number});}
    // Polling must not rebuild an unchanged model: doing so resets scroll,
    // selection and in-progress wheel gestures. Update status text in place.
    bool same=entries.size()==size_t(pitches_->count());
    for(int i=0;same&&i<pitches_->count();++i)same=pitches_->item(i)->data(Qt::UserRole).toString()==entries[i].folder;
    const QSignalBlocker blocker(pitches_);
    if(!same){
        static_cast<SmoothListWidget*>(pitches_)->stopScrolling();
        const int scroll=pitches_->verticalScrollBar()->value();
        auto* top=pitches_->itemAt(QPoint(1,1));
        const auto anchor=top?top->data(Qt::UserRole).toString():QString{};
        const int offset=top?pitches_->visualItemRect(top).top():0;
        pitches_->clear();QListWidgetItem* anchorItem=nullptr;
        for(const auto& entry:entries){auto* item=new QListWidgetItem(entry.text,pitches_);item->setData(Qt::UserRole,entry.folder);item->setData(Qt::UserRole+1,entry.number);if(entry.folder==selected)pitches_->setCurrentItem(item);if(entry.folder==anchor)anchorItem=item;}
        pitches_->doItemsLayout();
        if(anchorItem){pitches_->scrollToItem(anchorItem,QAbstractItemView::PositionAtTop);pitches_->verticalScrollBar()->setValue(pitches_->verticalScrollBar()->value()-offset);}
        else pitches_->verticalScrollBar()->setValue(scroll);
    }else for(int i=0;i<pitches_->count();++i){auto* item=pitches_->item(i);const auto& entry=entries[i];if(item->text()!=entry.text)item->setText(entry.text);if(item->data(Qt::UserRole+1).toInt()!=entry.number)item->setData(Qt::UserRole+1,entry.number);}
    if(!pitchFolder_.isEmpty()&&submittedPitches_.contains(QFileInfo(pitchFolder_).fileName())&&!showPastBatches_->isChecked()){
        replay_.stop();play_->setText("Play replay");pitchFolder_.clear();pitch_={};labels_={};frameRow_=-1;dirty_=false;loading_=true;canvas_->setFrame({},{});loading_=false;
        flags_->clear();flags_->hide();frameInfo_->clear();reviewSummary_->setText("Submitted pitches moved to past batches. Collect more pitches for the next batch.");status_->setText("Your saved frames and reviews are kept. Only new approved pitches will be submitted next time.");
    }
    summary_->setText(QString("%1 pitches | %2 approved for next batch | %3 ready to label | %4 need a range | %5 saved frames%6").arg(number-archived).arg(approved).arg(ready).arg(waiting).arg(frames).arg(archived?QString(" | %1 in past batches").arg(archived):QString{}));updateControls();}
void PitchStudio::loadPitch(int row){if(collecting_||busy()||row<0||row>=pitches_->count())return;if(!saveFrame())return;replay_.stop();play_->setText("Play replay");const auto folder=pitches_->item(row)->data(Qt::UserRole).toString();const bool same=folder==pitchFolder_;if(!same)recoveryTimer_.stop();pitchFolder_=folder;pitch_=read(folder+"/pitch.json");labels_=read(folder+"/labels.json");const auto frames=pitch_["frames"].toArray();if(frames.isEmpty()){frameRow_=-1;loading_=true;canvas_->setFrame({},{});loading_=false;refreshReview();status_->setText("This pitch was interrupted or is still recording. Label queued ranges to recover completed journal frames, then select the recovered pitch.");return;}
    const auto retained=pitch_["retained_range"].toArray();const int low=retained.size()==2?retained[0].toInt():0,high=retained.size()==2?retained[1].toInt():frames.size()-1;
    if(low<0||high>=frames.size()||low>high){status_->setText("Invalid retained frame range.");return;}
    if(labels_.isEmpty()){QJsonArray rows;for(const auto& frame:frames)rows.append(QJsonObject{{"sequence",frame.toObject()["sequence"]},{"boxes",QJsonArray{}},{"flags",QJsonArray{}},{"source","unlabeled"},{"review","pending"}});labels_={{"schema","apollo.pitch-labels/1"},{"review","pending"},{"prelabel",true},{"first",low},{"last",high},{"frames",rows}};}
    refreshReview();const QSignalBlocker blocker(timeline_);timeline_->setRange(low,high);showFrame(std::clamp(same?frameRow_:labels_["first"].toInt(),low,high));updateControls();}
void PitchStudio::showFrame(int row){if(row<0||row>=pitch_["frames"].toArray().size())return;if(row!=frameRow_&&!saveFrame())return;const auto frame=pitch_["frames"].toArray()[row].toObject();if(frame["discarded"].toBool())return;frameRow_=row;QImage image(QDir(pitchFolder_).filePath(frame["image"].toString()));auto rows=labels_["frames"].toArray();auto label=row<rows.size()?rows[row].toObject():QJsonObject{};
    // Keep the review image untouched: a trail through previous box centers can
    // cover the baseball and resemble captured motion blur while editing labels.
    loading_=true;canvas_->setDetectionWindow(false);canvas_->setFrame(image,label["boxes"].toArray());loading_=false;dirty_=false;{QSignalBlocker block(timeline_);timeline_->setValue(row);}
    const QString source=label["source"]=="frame_suggestion"?(label["suggestion"].toObject()["engine"]=="sam3"?"SAM 3 suggestion":"Model suggestion"):label["source"]=="current_model"?"Model suggestion":label["source"]=="manual"?"Your edit":label["source"]=="sam3"?"SAM 3":"Not labeled";
    frameInfo_->setText(QString("Frame %1 / %2 | %3 | %4 | Selected range %5-%6%7").arg(row+1).arg(pitch_["frames"].toArray().size()).arg(source).arg(label["review"].toString("pending")).arg(labels_["first"].toInt()+1).arg(labels_["last"].toInt()+1).arg(row<labels_["first"].toInt()||row>labels_["last"].toInt()?" (outside range)":""));
    for(int i=0;i<flags_->count();++i)if(flags_->item(i)->data(Qt::UserRole).toInt()==row){flags_->setCurrentRow(i);break;}
    updateControls();
}
bool PitchStudio::saveFrame(bool accept,bool exclude,bool empty){if(frameRow_<0||labels_.isEmpty()||(!dirty_&&!accept&&!exclude))return true;auto rows=labels_["frames"].toArray();if(frameRow_>=rows.size())return false;auto row=rows[frameRow_].toObject();auto boxes=empty?QJsonArray{}:canvas_->boxes();if(boxes.size()>1){status_->setText("Keep one baseball box, or confirm no ball.");return false;}if(accept&&!empty&&boxes.isEmpty()){status_->setText("Draw a box around the baseball, or use No ball & next check if it is not visible.");return false;}if(dirty_||empty){row["boxes"]=boxes;row["source"]="manual";}row["review"]=exclude?"skipped":accept?"approved":"pending";row["flags"]=accept||exclude?QJsonArray{}:QJsonArray{"edited_check"};rows[frameRow_]=row;auto updated=labels_;updated["frames"]=rows;updated["review"]="pending";if(!write(pitchFolder_+"/labels.json",updated)){status_->setText("Could not save review. Your frame remains open.");return false;}labels_=updated;dirty_=false;refreshReview();return true;}
void PitchStudio::refreshReview(){
    flags_->clear();const auto rows=labels_["frames"].toArray();int missing=0,suggestions=0,checks=0;
    const int first=std::max(0,labels_["first"].toInt()),last=std::min(int(rows.size())-1,labels_["last"].toInt());
    if(labels_["prelabel"].toBool()){
        flags_->hide();nextMissing_->setText("Next missing");nextCheck_->setText("Next check");
        const auto instruction=labels_["review"]=="skipped"?"Pitch excluded.":rangeReady(labels_)?"Ready. Check the range, then Label queued ranges.":"Use Find pitch ranges, or set both boundaries manually.";
        reviewSummary_->setText(QString("%1-%2: %3 of %4 frames selected. %5 %6").arg(first+1).arg(last+1).arg(last-first+1).arg(rows.size()).arg(instruction).arg(discardOutside_->isChecked()?"Outside images will be deleted after labels save.":"Full recording will be kept."));updateControls();return;
    }
    for(bool missingPass:{true,false})for(int i=first;i<=last;++i){const auto row=rows[i].toObject();if(!needsCheck(row)||missingBox(row)!=missingPass)continue;
        ++checks;missing+=missingPass;suggestions+=row["flags"].toArray().contains("recovered_box_check")||row["flags"].toArray().contains("single_frame_box_check");QStringList reasons;
        if(missingPass)reasons<<"Missing ball box";
        for(const auto& flag:row["flags"].toArray())if(flag!="missing_box")reasons<<reviewReason(flag.toString());
        auto* item=new QListWidgetItem(QString("Frame %1: %2").arg(i+1).arg(reasons.join(", ")),flags_);item->setData(Qt::UserRole,i);
    }
    flags_->setVisible(checks>0);
    const auto next=labels_["review"]=="approved"?". Pitch approved and saved.":labels_["review"]=="skipped"?". Pitch excluded from training.":checks?"":". Replay the pitch, then Approve pitch.";
    reviewSummary_->setText(labels_.isEmpty()?"Select a recording, set its start and end, then Label queued ranges.":QString("Selected range: %1-%2 | %3 missing boxes | %4 model suggestions | %5 checks left%6%7").arg(first+1).arg(last+1).arg(missing).arg(suggestions).arg(checks).arg(next).arg(pitch_.contains("retained_range")?" | Outside frames deleted; original frame numbers kept.":""));
    nextMissing_->setText(QString("Next missing (%1)").arg(missing));nextCheck_->setText(QString("Next check (%1)").arg(checks));updateControls();
}
void PitchStudio::advanceCheck(bool missingOnly,bool includeCurrent){
    if(!saveFrame())return;replay_.stop();play_->setText("Play replay");const auto rows=labels_["frames"].toArray();
    const int first=std::max(0,labels_["first"].toInt()),last=std::min(int(rows.size())-1,labels_["last"].toInt());
    const int count=last-first+1;if(count<=0)return;const int origin=frameRow_<first||frameRow_>last?first:frameRow_;
    const int offset=(includeCurrent||frameRow_<first||frameRow_>last)?0:1;
    for(bool missingPass:{true,false}){if(!missingPass&&missingOnly)break;
        for(int step=0;step<count;++step){const int i=first+(origin-first+offset+step)%count;const auto row=rows[i].toObject();
            if(needsCheck(row)&&missingBox(row)==missingPass){showFrame(i);return;}
        }
    }
    status_->setText(missingOnly?"No missing boxes in the selected range. Use Next check to review model suggestions and other warnings.":"All checks in this range are resolved. Replay the pitch, then click Approve pitch.");
}
void PitchStudio::finishFrame(bool exclude,bool empty){if(!saveFrame(!exclude,exclude,empty))return;refreshPitches();refreshReview();advanceCheck();showFrame(frameRow_);}
void PitchStudio::scheduleRecovery(){
    recoveryTimer_.stop();if(!autoRecover_->isChecked()||labels_["prelabel"].toBool()||labels_["review"]!="pending"||!labels_["range_start_set"].toBool()||!labels_["range_end_set"].toBool())return;
    const auto rows=labels_["frames"].toArray();for(int i=labels_["first"].toInt();i<=labels_["last"].toInt()&&i<rows.size();++i){const auto row=rows[i].toObject();if(missingBox(row)&&row["source"]!="manual"){status_->setText("Pitch range saved. Checking missing boxes with the trained ball model...");recoveryTimer_.start();return;}}
}
void PitchStudio::setBoundary(bool first){
    if(frameRow_<0||labels_.isEmpty()||!saveFrame())return;
    auto value=labels_;value[first?"first":"last"]=frameRow_;value[first?"range_start_set":"range_end_set"]=true;value["range_edited"]=true;
    if(value["first"].toInt()>value["last"].toInt()){status_->setText("The start must come before the end.");return;}
    value["review"]="pending";
    if(!write(pitchFolder_+"/labels.json",value)){status_->setText("Could not save the pitch range. Please retry.");return;}
    labels_=value;pitchSummaries_.remove(pitchFolder_);refreshPitches();refreshReview();showFrame(frameRow_);
    status_->setText(QString("Pitch %1 saved at frame %2. %3").arg(first?"start":"end").arg(frameRow_+1).arg(value[first?"range_end_set":"range_start_set"].toBool()?(value["prelabel"].toBool()?"Ready for Label queued ranges.":"Selected range saved."):first?"Set the pitch end next.":"Set the pitch start next."));
    if(!first&&value["range_start_set"].toBool()){
        recoveryTimer_.stop();
        if(advanceRange())return;
        status_->setText("Pitch range saved. No more pitches need a range. Click Label queued ranges when ready.");
    }
    scheduleRecovery();
}
bool PitchStudio::advanceRange(){
    const int current=pitches_->currentRow(),count=pitches_->count();
    if(current<0)return false;
    for(int step=1;step<count;++step){
        const int next=(current+step)%count;auto* item=pitches_->item(next);
        const auto folder=item->data(Qt::UserRole).toString();
        const auto summary=pitchSummaries_.value(folder);const auto state=summary["state"].toString();
        if(summary["count"].toInt()<=0||summary["range_ready"].toBool()||state=="Approved"||state=="Excluded"||submittedPitches_.contains(QFileInfo(folder).fileName()))continue;
        pitches_->setCurrentRow(next);pitches_->scrollToItem(item);
        status_->setText(QString("Range saved. Opened pitch %1: set its start, then its end.").arg(item->data(Qt::UserRole+1).toInt()));return true;
    }
    return false;
}
void PitchStudio::approvePitch(bool approve){
    if(labels_.isEmpty()||!saveFrame())return;
    auto value=labels_;auto rows=value["frames"].toArray();
    if(approve)for(int i=value["first"].toInt();i<=value["last"].toInt();++i){
        auto row=rows[i].toObject();if(row["review"]=="skipped")continue;
        if(!row["flags"].toArray().isEmpty()||(row["boxes"].toArray().isEmpty()&&row["review"]!="approved")){
            status_->setText("Resolve the flagged frames first: accept/correct a box, confirm no ball, or exclude that frame.");showFrame(i);return;
        }
        row["review"]="approved";rows[i]=row;
    }
    value["frames"]=rows;value["review"]=approve?"approved":"skipped";value["reviewed_at"]=QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
    if(!write(pitchFolder_+"/labels.json",value)){status_->setText("Could not save the pitch review. Your pitch remains open; please retry.");return;}
    recoveryTimer_.stop();labels_=value;pitchSummaries_.remove(pitchFolder_);refreshPitches();refreshReview();showFrame(frameRow_);
    if(!approve){status_->setText("Pitch excluded; recording retained.");return;}
    const int current=pitches_->currentRow(),count=pitches_->count();
    for(int step=1;step<count;++step){
        const int next=(current+step)%count;
        const auto folder=pitches_->item(next)->data(Qt::UserRole).toString();
        const auto summary=pitchSummaries_.value(folder);const auto state=summary["state"].toString();
        if(summary["count"].toInt()<=0||state=="Approved"||state=="Excluded"||submittedPitches_.contains(QFileInfo(folder).fileName()))continue;
        pitches_->setCurrentRow(next);pitches_->scrollToItem(pitches_->item(next));
        status_->setText(QString("Pitch approved and saved. Opened pitch %1, next in the review queue.").arg(pitches_->item(next)->data(Qt::UserRole+1).toInt()));return;
    }
    status_->setText("Pitch approved and saved. No more pitches in the review queue.");
}
void PitchStudio::run(const QString& action,bool selectedRange){
    if(root_.isEmpty()||busy()||collecting_||editMode_)return;
    if(canProcess&&!canProcess()){status_->setText("Stop live vision or the current Dataset Studio job first. Capture can stay open.");return;}
    if(!saveFrame())return;
    if(selectedRange&&(pitch_.isEmpty()||labels_["review"]!="pending")){status_->setText("Choose a pitch that still needs review. Approved and excluded pitches are kept.");return;}
    const bool suggest=action=="suggest",useBallModel=action=="recover"||action=="ranges"||(suggest&&suggestEngine_->currentData().toString()=="model");
    if(!suggest&&!releaseSuggestionModel()){status_->setText("Wait for the frame suggestion to finish first.");return;}
    if(suggest&&!suggest_->isEnabled()){status_->setText("Choose a missing, unreviewed frame. Existing edits and accepted frames are kept.");return;}
    const auto model=useBallModel?recoveryModel(suggest):parentPath_;
    if(useBallModel&&model.isEmpty()){status_->setText("Choose a completed ball model in Build on before filling gaps.");return;}
    saveConfig();replay_.stop();play_->setText("Play replay");
    QSettings annotation(directory_+"/annotation.ini",QSettings::IniFormat),cv(directory_+"/cv.ini",QSettings::IniFormat);
    const auto python=useBallModel?cv.value("python",resource("python-runtime/Scripts/python.exe",".deps/ApolloPython/Scripts/python.exe")).toString():annotation.value("python",resource("annotation-runtime/Scripts/python.exe",".deps/ApolloAnnotation/Scripts/python.exe")).toString();
    const auto worker=resource("annotation/pitch_worker.py","tools/annotation/pitch_worker.py");
    if(!QFileInfo(python).isFile()||worker.isEmpty()){status_->setText("Pitch processing tools or Python environment are missing.");return;}
    action_=action;requestPath_=root_+"/job-"+QUuid::createUuid().toString(QUuid::Id128)+".json";cancelPath_=requestPath_+".cancel";jobResult_={};terminal_=false;output_.clear();errors_.clear();
    rangeRecovery_=(action=="recover"||action=="recover_sam")&&selectedRange;
    QJsonObject request{{"model",sam_->text()},{"parent",model},{"threshold",confidence_->value()/100.},{"prompt","baseball in flight"},{"streak",streak_->value()},{"gap_ms",gap_->value()},{"destination",exportPath_},{"recovery_mode","range"},{"recovery_confidence",recoveryConfidence_->value()/100.},{"require_ranges",true},{"discard_outside",discardOutside_->isChecked()}};
    request["adaptive_recovery"]=true;request["recovery_floor"]=recoveryFloor_->value()/100.;request["range_preroll"]=rangePreroll_->value();
    if(rangeRecovery_)request["pitch_id"]=pitch_["id"];
    if(suggest){request["suggestion_id"]=QFileInfo(requestPath_).fileName();request["pitch_id"]=pitch_["id"];request["frame_index"]=frameRow_;request["sequence"]=pitch_["frames"].toArray()[frameRow_].toObject()["sequence"];request["suggestion_engine"]=suggestEngine_->currentData().toString();request["suggestion_confidence"]=suggestConfidence_->value()/100.;}
    if(!write(requestPath_,request)){status_->setText("Could not save job request.");action_.clear();return;}
    if(suggest){startSuggestion(python,worker);return;}
    process_.setProgram(python);process_.setArguments({"-I","-u",worker,action,"--project",root_,"--request",requestPath_,"--cancel",cancelPath_});process_.start();status_->setText(action=="export"?"Exporting approved batch before training...":"Preparing pitch processing...");progress_->setRange(0,0);updateControls();if(onBusyChanged)onBusyChanged();}

bool PitchStudio::releaseSuggestionModel(){
    if(suggestionActive_)return false;
    suggestionReusable_=false;
    if(suggestionProcess_.state()==QProcess::NotRunning)return true;
    suggestionProcess_.write("{\"command\":\"shutdown\"}\n");suggestionProcess_.closeWriteChannel();
    if(!suggestionProcess_.waitForFinished(2000)){suggestionProcess_.kill();suggestionProcess_.waitForFinished(2000);}
    return suggestionProcess_.state()==QProcess::NotRunning;
}

void PitchStudio::startSuggestion(const QString& python,const QString& worker){
    const auto engine=suggestEngine_->currentData().toString();
    const bool reuse=suggestionProcess_.state()==QProcess::Running&&suggestionReusable_&&suggestionPython_==python&&suggestionEngineRunning_==engine;
    if(!reuse&&!releaseSuggestionModel()){action_.clear();status_->setText("Could not release the previous frame model. Please retry.");return;}
    suggestionRequestId_=QFileInfo(requestPath_).fileName();suggestionActive_=true;suggestionReusable_=true;
    const auto message=reuse?"Processing this frame with the loaded model...":"Loading frame model; the first frame takes longer...";
    status_->setText(message);recoveryInfo_->setText(message);recoveryInfo_->setToolTip(message);progress_->setRange(0,0);
    if(reuse){
        const QJsonObject command{{"command","suggest"},{"request",requestPath_},{"cancel",cancelPath_}};
        suggestionProcess_.write(QJsonDocument(command).toJson(QJsonDocument::Compact)+'\n');
    }else{
        suggestionOutput_.clear();suggestionErrors_.clear();suggestionPython_=python;suggestionEngineRunning_=engine;
        suggestionProcess_.setProgram(python);suggestionProcess_.setArguments({"-I","-u",worker,"suggest","--project",root_,"--request",requestPath_,"--cancel",cancelPath_,"--keep-alive"});suggestionProcess_.start();
    }
    updateControls();if(onBusyChanged)onBusyChanged();
}

void PitchStudio::readSuggestionOutput(){
    suggestionOutput_+=suggestionProcess_.readAllStandardOutput();if(suggestionOutput_.size()>1024*1024)suggestionOutput_=suggestionOutput_.right(1024*1024);
    int n;while((n=suggestionOutput_.indexOf('\n'))>=0){
        const auto value=QJsonDocument::fromJson(suggestionOutput_.left(n)).object();suggestionOutput_.remove(0,n+1);
        if(!suggestionActive_||value["request_id"].toString()!=suggestionRequestId_)continue;
        const auto message=value["message"].toString();
        if(!message.isEmpty()){status_->setText(message);recoveryInfo_->setText(message);recoveryInfo_->setToolTip(message);}
        const auto state=value["state"].toString();
        if(state!="complete"&&state!="error"&&state!="cancelled")continue;
        jobResult_=value["result"].toObject();suggestionActive_=false;suggestionReusable_=state=="complete";action_.clear();
        refreshPitches();loadPitch(pitches_->currentRow());
        if(!message.isEmpty()){status_->setText(message);recoveryInfo_->setText(message);recoveryInfo_->setToolTip(message);}
        updateControls();if(onBusyChanged)onBusyChanged();
    }
}
void PitchStudio::readOutput(){
    output_+=process_.readAllStandardOutput();if(output_.size()>1024*1024)output_=output_.right(1024*1024);
    int n;while((n=output_.indexOf('\n'))>=0){
        auto value=QJsonDocument::fromJson(output_.left(n)).object();output_.remove(0,n+1);if(value.isEmpty())continue;
        if(value.contains("message")){
            const auto message=value["message"].toString();status_->setText(message);
            // Keep frame retry feedback beside its controls, even when the
            // panel footer is below the viewport on a smaller display.
            if(action_=="suggest"){recoveryInfo_->setText(message);recoveryInfo_->setToolTip(message);}
        }
        if(value["total"].toInt()>0){progress_->setRange(0,value["total"].toInt());progress_->setValue(value["done"].toInt());if(value.contains("remaining_seconds"))status_->setText(status_->text()+QString(" | About %1 s left").arg(int(value["remaining_seconds"].toDouble())));}
        if(value["state"]=="complete"||value["state"]=="error"||value["state"]=="cancelled"){terminal_=true;jobResult_=value["result"].toObject();}
    }
}
void PitchStudio::trainBatch(){
    if(busy()||collecting_)return;
    if(canProcess&&!canProcess()){status_->setText("Stop live vision or the current Dataset Studio job before training.");return;}
    if(!saveFrame())return;
    refreshTrainingModels();const auto* model=selectedTrainingModel();
    if(!model){status_->setText("Choose a completed ball model in Build on before training.");return;}
    if(QMessageBox::question(this,"Train approved pitch batch",QString("Build a new version from:\n%1\n\nAdd approved pitches to this model's retained training data. Keep its validation data.\n\n%2 epochs. Watch progress on the Train tab. Your current model stays available.").arg(ballModelTitle(*model)).arg(epochs_->value()))!=QMessageBox::Yes)return;
    exportPath_=root_+"/exports/batch-"+QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss")+"-"+QUuid::createUuid().toString(QUuid::Id128).left(6);QDir().mkpath(root_+"/exports");run("export");
}
void PitchStudio::updateControls(){const bool work=busy(),project=!root_.isEmpty(),browse=project&&!work&&!collecting_&&!labels_.isEmpty()&&!editMode_,review=browse&&!labels_["prelabel"].toBool();setup_->setEnabled(!work&&!collecting_);collect_->setEnabled(project&&!work&&!collecting_);stopCollect_->setEnabled(collecting_);label_->setEnabled(project&&!work&&!collecting_&&!editMode_);editZone_->setEnabled(!work&&!collecting_);editFlight_->setEnabled(!work&&!collecting_);doneRegion_->setVisible(editMode_!=0);pitches_->setEnabled(!work&&!collecting_&&!editMode_);canvas_->setEnabled(!work&&!collecting_);for(auto* button:{acceptFrame_,skipFrame_,emptyFrame_,approve_})button->setEnabled(review);exclude_->setEnabled(browse);train_->setEnabled(project&&!work&&!collecting_);play_->setEnabled(browse);timeline_->setEnabled(browse);first_->setEnabled(browse);last_->setEnabled(browse);stopJob_->setVisible(work);progress_->setVisible(work);
    trainingModelControls_->setEnabled(!work&&!collecting_&&!editMode_);
    findRanges_->setEnabled(project&&!work&&!collecting_&&!editMode_);
    recoverAll_->setEnabled(project&&!work&&!collecting_&&!editMode_);
    showPastBatches_->setEnabled(!work&&!collecting_&&!editMode_);
    const bool archived=submittedPitches_.contains(pitch_["id"].toString());
    if(archived){canvas_->setEnabled(false);for(auto* button:{acceptFrame_,skipFrame_,emptyFrame_,approve_,exclude_,first_,last_})button->setEnabled(false);}
    bool missing=false,recoverable=false;const auto rows=labels_["frames"].toArray();for(int i=std::max(0,labels_["first"].toInt());i<=labels_["last"].toInt()&&i<rows.size();++i){const auto row=rows[i].toObject();missing|=missingBox(row);recoverable|=missingBox(row)&&row["source"]!="manual";}
    nextMissing_->setEnabled(review&&!archived&&missing);nextCheck_->setEnabled(review&&!archived&&flags_->count()>0);recover_->setEnabled(review&&!archived&&recoverable&&labels_["review"]=="pending");
    const auto current=frameRow_>=0&&frameRow_<rows.size()?rows[frameRow_].toObject():QJsonObject{};
    suggest_->setEnabled(review&&!archived&&labels_["review"]=="pending"&&frameRow_>=labels_["first"].toInt()&&frameRow_<=labels_["last"].toInt()&&current["review"]=="pending"&&(current["boxes"].toArray().isEmpty()||current["source"]=="frame_suggestion"));
    suggest_->setText(work&&action_=="suggest"?"Finding box...":"Suggest this frame");
    suggestEngine_->setEnabled(!work&&!collecting_);suggestConfidence_->setEnabled(!work&&!collecting_);
}
void PitchStudio::stopForClose(){closing_=true;queued_=false;recoveryTimer_.stop();poll_.stop();replay_.stop();saveFrame();saveConfig();if(collecting_)stopCollection();queued_=false;if(busy()){QFile f(cancelPath_);if(f.open(QIODevice::WriteOnly))f.close();}
    if(process_.state()!=QProcess::NotRunning&&!process_.waitForFinished(2000)){process_.kill();process_.waitForFinished(1000);}
    if(suggestionActive_&&!suggestionProcess_.waitForFinished(2000)){suggestionProcess_.kill();suggestionProcess_.waitForFinished(1000);}
    releaseSuggestionModel();
}
}
