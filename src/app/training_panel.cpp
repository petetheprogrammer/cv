#include "training_panel.h"
#include <utility>
#include "value_controls.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSlider>
#include <QThread>
#include <QStandardPaths>
#include <QToolButton>
#include <QTabWidget>
#include <QCheckBox>
#include <QUuid>
#include <QVBoxLayout>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace apollo::app {
namespace {
QJsonObject readJson(const QString& path) {
#ifdef Q_OS_WIN
    // Permit atomic replacement while the progress UI reads the previous file.
    // QFile's Windows sharing flags do not include FILE_SHARE_DELETE.
    const auto native=QDir::toNativeSeparators(path).toStdWString();
    const HANDLE handle=CreateFileW(native.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(handle==INVALID_HANDLE_VALUE)return {};
    LARGE_INTEGER size{};QByteArray bytes;DWORD read=0;
    if(GetFileSizeEx(handle,&size)&&size.QuadPart>0&&size.QuadPart<=1024*1024){bytes.resize(size.QuadPart);if(!ReadFile(handle,bytes.data(),DWORD(bytes.size()),&read,nullptr))bytes.clear();else bytes.resize(read);}
    CloseHandle(handle);return QJsonDocument::fromJson(bytes).object();
#else
    QFile file(path);if(!file.open(QIODevice::ReadOnly))return {};
    return QJsonDocument::fromJson(file.readAll()).object();
#endif
}
QString duration(double seconds) {
    const int total=std::max(0,int(seconds));
    return total>=3600?QString("%1h %2m").arg(total/3600).arg(total/60%60):QString("%1m %2s").arg(total/60).arg(total%60);
}
QLabel* label(const QString& text,QBoxLayout* layout,const QString& id={}) {
    auto* result=new QLabel(text);result->setWordWrap(true);result->setTextFormat(Qt::PlainText);
    result->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);result->setObjectName(id);layout->addWidget(result);return result;
}
QPushButton* button(const QString& text,const QString& id,QBoxLayout* layout) {
    auto* result=new QPushButton(text);result->setObjectName(id);layout->addWidget(result);return result;
}
}

TrainingPanel::TrainingPanel(const QString& directory,QWidget* parent):QWidget(parent),settings_(std::make_unique<QSettings>(directory+"/training.ini",QSettings::IniFormat)) {
    setObjectName("trainingPanel");
    setStyleSheet(R"(
        QWidget#trainingPanel, QWidget#trainingControls, QWidget#trainingSetup, QWidget#trainingProgressPage { background: #1d2430; color: #edf0f5; }
        QWidget#trainingPanel QLabel#trainingRecipe { background: #263449; color: #e4edff; border: 1px solid #3c506f; border-radius: 7px; padding: 10px; }
        QWidget#trainingPanel QTabWidget::pane { border: 1px solid #303b4b; border-radius: 5px; }
        QWidget#trainingPanel QTabBar::tab { background: #222c3a; color: #b5c3d8; padding: 9px 14px; }
        QWidget#trainingPanel QTabBar::tab:selected { background: #354b6a; color: #ffffff; }
        QWidget#trainingPanel QSpinBox, QWidget#trainingPanel QComboBox { background: #25272b; color: #edf0f5; border: 1px solid #484b52; border-radius: 3px; padding: 5px; min-height: 20px; }
        QWidget#trainingPanel QProgressBar { background: #25272b; color: #edf0f5; border: 1px solid #484b52; border-radius: 3px; text-align: center; min-height: 18px; }
        QWidget#trainingPanel QProgressBar::chunk { background: #476694; }
        QWidget#trainingPanel QPlainTextEdit { background: #25272b; color: #edf0f5; border: 1px solid #484b52; }
        QWidget#trainingPanel QListWidget { background: #25272b; color: #edf0f5; border: 1px solid #484b52; border-radius: 3px; }
        QWidget#trainingPanel QListWidget::item { padding: 7px; }
        QWidget#trainingPanel QListWidget::item:selected { background: #3e587b; color: #ffffff; }
        QWidget#trainingPanel QToolButton { background: transparent; color: #c5d4ea; border: none; padding: 4px 0; text-align: left; }
        QWidget#trainingPanel QToolButton:checked { color: #ffffff; }
    )");
    cachePath_=directory+"/datasets";
    auto* outer=new QVBoxLayout(this);outer->setContentsMargins(10,10,10,10);outer->setSpacing(8);
    label("Train a model",outer)->setStyleSheet("font-weight:600; font-size:16px");
    recipe_=label("Add labeled gameplay to build your training recipe.",outer,"trainingRecipe");
    tabs_=new QTabWidget;tabs_->setObjectName("trainingSteps");outer->addWidget(tabs_,1);
    const auto page=[&](const QString& name,const QString& title){
        auto* scroll=new QScrollArea;scroll->setWidgetResizable(true);scroll->setFrameShape(QFrame::NoFrame);scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        auto* body=new QWidget;body->setObjectName(name);scroll->setWidget(body);tabs_->addTab(scroll,title);return body;
    };
    controls_=page("trainingControls","1  Data");setupControls_=page("trainingSetup","2  Training setup");
    auto* progressPage=page("trainingProgressPage","3  Progress and result");
    auto* content=new QVBoxLayout(controls_);content->setContentsMargins(2,2,8,2);content->setSpacing(9);
    mode_=new ValueComboBox;mode_->setObjectName("trainingMode");mode_->addItems({"New model - use only the datasets below","Improve a model - keep its data and add more"});content->addWidget(mode_);
    modeInfo_=label({},content,"trainingModeInfo");
    parentBox_=new QWidget;auto* parentLayout=new QVBoxLayout(parentBox_);parentLayout->setContentsMargins(0,0,0,0);parentLayout->setSpacing(7);
    auto* parentRow=new QHBoxLayout;recentModel_=button("Use last trained model","trainingRecentModel",parentRow);auto* chooseParent=button("Choose model...","trainingChooseParent",parentRow);parentLayout->addLayout(parentRow);
    parentInfo_=label("Choose the model you want to improve.",parentLayout,"trainingParentInfo");
    auto* history=new QToolButton;history->setObjectName("trainingHistory");history->setText("Data used by this model");history->setCheckable(true);history->setArrowType(Qt::RightArrow);history->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);parentLayout->addWidget(history);
    historyInfo_=label({},parentLayout,"trainingHistoryInfo");historyInfo_->hide();
    connect(history,&QToolButton::toggled,this,[this,history](bool shown){historyInfo_->setVisible(shown);history->setArrowType(shown?Qt::DownArrow:Qt::RightArrow);});
    locateOriginal_=new QPushButton("Locate original dataset...");locateOriginal_->setObjectName("trainingLocateOriginal");parentLayout->addWidget(locateOriginal_);locateOriginal_->hide();
    content->addWidget(parentBox_);parentBox_->hide();
    label("Datasets in this recipe",content)->setStyleSheet("font-weight:600");
    label("Add each dataset you want to combine. Train images teach the model; validation and test images are held aside to measure accuracy.",content);
    auto* importRow=new QHBoxLayout;
    auto* import=button("+ Add ZIP or YAML...","trainingImport",importRow);
    auto* folder=button("+ Add folder...","trainingImportFolder",importRow);content->addLayout(importRow);
    sourcesList_=new QListWidget;sourcesList_->setObjectName("trainingSources");sourcesList_->setMinimumHeight(108);sourcesList_->setMaximumHeight(280);sourcesList_->setWordWrap(true);sourcesList_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);content->addWidget(sourcesList_);
    sourceInfo_=label("Add a labeled YOLO dataset to begin. Existing annotations are used directly.",content,"trainingSourceInfo");
    auto* sourceRow=new QHBoxLayout;openSource_=button("Open dataset images","trainingViewImages",sourceRow);removeSource_=button("Remove dataset","trainingRemoveSource",sourceRow);content->addLayout(sourceRow);
    review_=new QPushButton("Check and combine datasets");review_->setObjectName("trainingReviewData");content->addWidget(review_);
    reviewInfo_=label({},content,"trainingReviewInfo");
    data_=new QLineEdit;data_->setObjectName("trainingData");data_->setReadOnly(true);data_->setMinimumWidth(0);data_->hide();content->addWidget(data_);
    datasetInfo_=label("No training data selected.",content,"trainingDatasetInfo");
    label("Classes the assist may target",content)->setStyleSheet("font-weight:600");
    classes_=new QListWidget;classes_->setObjectName("trainingClasses");classes_->setFixedHeight(58);content->addWidget(classes_);
    label("The model learns every class, including teammates. Only checked classes are allowed as assist targets. Class names alone do not verify outline colors; open the images to check.",content);
    content->addStretch();
    auto* nextSetup=button("Next: training setup","trainingNextSetup",content);connect(nextSetup,&QPushButton::clicked,this,[this]{tabs_->setCurrentIndex(1);});
    auto* setup=new QVBoxLayout(setupControls_);setup->setContentsMargins(10,10,10,10);setup->setSpacing(10);
    label("How this model will be trained",setup)->setStyleSheet("font-weight:600; font-size:14px");
    label("Each run saves its own model, settings and data history. Previous models remain available for comparison.",setup);
    auto* form=new QFormLayout;form->setRowWrapPolicy(QFormLayout::WrapLongRows);form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);setup->addLayout(form);
    name_=new QLineEdit(settings_->value("name","detector").toString());name_->setObjectName("trainingName");name_->setMaxLength(64);form->addRow("Model name",name_);
    modelFamilies_=readJson(resource("aim/models.json","tools/aim/models.json"))["families"].toArray();
    family_=new ValueComboBox;family_->setObjectName("trainingModelFamily");
    for(const auto& entry:modelFamilies_){const auto family=entry.toObject();family_->addItem(family["label"].toString(),family["id"].toString());}
    family_->addItem("My checkpoint (.pt)","custom");form->addRow("Starting model",family_);
    model_=new ValueComboBox;model_->setObjectName("trainingModel");form->addRow("Model size",model_);
    modelInfo_=new QLabel;modelInfo_->setObjectName("trainingModelInfo");modelInfo_->setWordWrap(true);modelInfo_->setTextFormat(Qt::PlainText);modelInfo_->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);form->addRow(modelInfo_);
    const QStringList legacyWeights{"yolov8n.pt","yolov8s.pt","yolov8m.pt","custom"};
    const auto chosen=settings_->value("modelWeights",legacyWeights[std::clamp(settings_->value("model",0).toInt(),0,3)]).toString();
    int chosenFamily=family_->findData("custom");
    for(int i=0;i<modelFamilies_.size();++i)for(const auto& variant:modelFamilies_[i].toObject()["variants"].toArray())if(variant.toObject()["weights"]==chosen)chosenFamily=i;
    family_->setCurrentIndex(chosenFamily);selectModelFamily();const int chosenSize=model_->findData(chosen);if(chosenSize>=0)model_->setCurrentIndex(chosenSize);showModelChoice();
    const auto spin=[&](const QString& title,const QString& key,int lower,int upper,int fallback){
        auto* value=new ValueSpinBox;value->setObjectName("training"+key);value->setRange(lower,upper);value->setValue(settings_->value(key,fallback).toInt());value->setKeyboardTracking(false);form->addRow(title,value);return value;
    };
    epochs_=spin("Epochs","Epochs",1,1000,100);epochs_->setToolTip("Number of passes through the training images. Default: 100. Early stopping is off by default.");
    batch_=spin("Batch size","Batch",1,64,8);batch_->setToolTip("Images processed together. Larger batches need more GPU memory. Lower this if CUDA runs out of memory.");
    auto* resourceBox=new QWidget;auto* resourceLayout=new QVBoxLayout(resourceBox);resourceLayout->setContentsMargins(0,0,0,0);resourceLayout->setSpacing(4);
    resources_=new ValueSlider(Qt::Horizontal);resources_->setObjectName("trainingResources");resources_->setAccessibleName("Training resources");resources_->setRange(0,2);resources_->setSingleStep(1);resources_->setPageStep(1);resources_->setTickInterval(1);resources_->setTickPosition(QSlider::TicksBelow);resources_->setMinimumHeight(28);resourceLayout->addWidget(resources_);
    resources_->setToolTip("Light: batch 8, no loading workers. Balanced: batch 16, up to 2 workers. Fast: batch 32, up to 4 workers. Larger batches use more GPU memory. Applies when a run starts; this is not a GPU utilization percentage.");
    auto* resourceEnds=new QHBoxLayout;resourceEnds->addWidget(new QLabel("Light"));resourceEnds->addStretch();resourceEnds->addWidget(new QLabel("Balanced"));resourceEnds->addStretch();resourceEnds->addWidget(new QLabel("Fast"));resourceLayout->addLayout(resourceEnds);
    resourceInfo_=label({},resourceLayout,"trainingResourceInfo");form->addRow("Training resources",resourceBox);
    preserveTeamColors_=new QCheckBox("Preserve team colors");preserveTeamColors_->setObjectName("trainingPreserveTeamColors");preserveTeamColors_->setChecked(settings_->value("preserveTeamColors",false).toBool());
    preserveTeamColors_->setToolTip("Keeps red enemies and blue teammates from being recolored by hue augmentation or channel shuffling. Use this when class identity depends on the displayed team colors. Applies to the next training run.");form->addRow("Color-based teams",preserveTeamColors_);
    destination_=new QLineEdit(settings_->value("destination",QStandardPaths::writableLocation(QStandardPaths::DesktopLocation)+"/Apollo models").toString());destination_->setObjectName("trainingDestination");destination_->setMinimumWidth(0);
    auto* destinationRow=new QHBoxLayout;destinationRow->addWidget(destination_,1);auto* browseDestination=button("Browse...","trainingBrowseDestination",destinationRow);form->addRow("Save models in",destinationRow);
    label("Missing base weights download when training starts. The saved recipe records the starting weights, input size and training settings.",setup);
    auto* advanced=new QToolButton;advanced->setObjectName("trainingAdvanced");advanced->setText("Advanced settings and file locations");advanced->setCheckable(true);advanced->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);advanced->setArrowType(Qt::RightArrow);setup->addWidget(advanced);
    auto* detail=new QWidget;auto* extra=new QFormLayout(detail);extra->setContentsMargins(0,0,0,0);extra->setRowWrapPolicy(QFormLayout::WrapAllRows);
    size_=new ValueComboBox;size_->setObjectName("trainingSize");for(int size:{320,416,512,640,800,960})size_->addItem(QString::number(size)+" px",size);size_->setCurrentIndex(std::max(0,size_->findData(settings_->value("size",640).toInt())));extra->addRow("Model input size",size_);
    preprocessing_=new ValueComboBox;preprocessing_->setObjectName("trainingPreprocessing");preprocessing_->addItem("Letterbox - preserve proportions","letterbox");preprocessing_->addItem("Stretch - match a stretched dataset","stretch");preprocessing_->setCurrentIndex(settings_->value("preprocessing").toString()=="stretch"?1:0);extra->addRow("Image resizing",preprocessing_);
    workers_=new ValueSpinBox;workers_->setObjectName("trainingWorkers");workers_->setRange(0,16);workers_->setValue(settings_->value("workers",0).toInt());workers_->setToolTip("Loads and augments images in parallel so the GPU can work while the next batch is prepared. More workers use additional RAM. The resource slider sets this automatically; you can also tune it manually.");extra->addRow("Image loading workers",workers_);
    patience_=new ValueSpinBox;patience_->setObjectName("trainingPatience");patience_->setRange(0,1000);patience_->setSpecialValueText("Off - run every epoch");patience_->setValue(settings_->value("patience",0).toInt());extra->addRow("Stop after epochs without improvement",patience_);
    checkpoint_=new QLineEdit(settings_->value("checkpoint").toString());checkpoint_->setObjectName("trainingCheckpoint");checkpoint_->setMinimumWidth(0);
    auto* checkpointRow=new QHBoxLayout;checkpointRow->addWidget(checkpoint_,1);auto* browseCheckpoint=button("Choose .pt...","trainingBrowseCheckpoint",checkpointRow);extra->addRow("Custom starting checkpoint",checkpointRow);
    python_=new QLineEdit(settings_->value("python",resource("training-runtime/Scripts/python.exe",".deps/ApolloTraining/Scripts/python.exe")).toString());python_->setObjectName("trainingPython");python_->setMinimumWidth(0);
    auto* pythonRow=new QHBoxLayout;pythonRow->addWidget(python_,1);auto* browsePython=button("Browse...","trainingBrowsePython",pythonRow);extra->addRow("GPU training Python",pythonRow);
    detail->hide();setup->addWidget(detail);setup->addStretch();
    connect(advanced,&QToolButton::toggled,this,[detail,advanced](bool value){detail->setVisible(value);advanced->setArrowType(value?Qt::DownArrow:Qt::RightArrow);});
    connect(family_,&QComboBox::currentIndexChanged,this,[this,advanced](int){selectModelFamily();if(family_->currentData()=="custom")advanced->setChecked(true);});
    connect(model_,&QComboBox::currentIndexChanged,this,[this]{showModelChoice();});
    if(family_->currentData()=="custom")advanced->setChecked(true);
    connect(resources_,&QSlider::valueChanged,this,&TrainingPanel::applyResources);
    connect(resources_,&QSlider::sliderReleased,this,[this]{applyResources(resources_->value());});
    connect(batch_,&QSpinBox::valueChanged,this,[this]{showResources();});
    connect(workers_,&QSpinBox::valueChanged,this,[this]{showResources();});showResources();
    auto* progressContent=new QVBoxLayout(progressPage);progressContent->setContentsMargins(10,10,10,10);progressContent->setSpacing(10);
    label("Training progress & saved result",progressContent)->setStyleSheet("font-weight:600; font-size:14px");
    gpu_=label("GPU is checked when you import a dataset.",progressContent,"trainingGpu");
    progress_=new QProgressBar;progress_->setObjectName("trainingProgress");progress_->setRange(0,100);progress_->setValue(0);outer->addWidget(progress_);
    status_=label("Import a labeled dataset to get started.",outer,"trainingStatus");
    timing_=label({},progressContent,"trainingTiming");metrics_=label({},progressContent,"trainingMetrics");
    throughput_=label({},progressContent,"trainingThroughput");
    label("Precision: how often detections are correct. Recall: how many labeled objects are found. Compare models on the same unseen gameplay; scores from different validation sets are not a fair head-to-head test.",progressContent);
    auto* logToggle=new QToolButton;logToggle->setText("Detailed training log");logToggle->setObjectName("trainingShowLog");logToggle->setCheckable(true);progressContent->addWidget(logToggle);
    log_=new QPlainTextEdit;log_->setObjectName("trainingLog");log_->setReadOnly(true);log_->setMaximumBlockCount(400);log_->setMinimumHeight(160);log_->hide();progressContent->addWidget(log_,1);connect(logToggle,&QToolButton::toggled,log_,&QWidget::setVisible);
    auto* actions=new QHBoxLayout;start_=button("Start GPU training","trainingStart",actions);start_->setProperty("studioPrimary",true);stop_=button("Stop","trainingStop",actions);outer->addLayout(actions);
    auto* resultRow=new QHBoxLayout;folder_=button("Open saved model folder","trainingOpenRun",resultRow);load_=button("Equip trained model","trainingLoad",resultRow);progressContent->addLayout(resultRow);progressContent->addStretch();
    connect(import,&QPushButton::clicked,this,[this]{const auto path=QFileDialog::getOpenFileName(this,"Import labeled YOLO dataset",data_->text(),"YOLO dataset (*.zip *.yaml *.yml)");if(!path.isEmpty())importDataset(path);});
    connect(folder,&QPushButton::clicked,this,[this]{const auto path=QFileDialog::getExistingDirectory(this,"Choose folder containing data.yaml",data_->text());if(!path.isEmpty())importDataset(path);});
    connect(browseDestination,&QPushButton::clicked,this,[this]{const auto path=QFileDialog::getExistingDirectory(this,"Save training runs in",destination_->text());if(!path.isEmpty())destination_->setText(path);});
    connect(browseCheckpoint,&QPushButton::clicked,this,[this]{const auto path=QFileDialog::getOpenFileName(this,"Starting detection checkpoint",checkpoint_->text(),"YOLO detection checkpoint (*.pt)");if(!path.isEmpty()){checkpoint_->setText(path);family_->setCurrentIndex(family_->findData("custom"));}});
    connect(browsePython,&QPushButton::clicked,this,[this]{const auto path=QFileDialog::getOpenFileName(this,"GPU training Python",python_->text(),"Python (python.exe)");if(!path.isEmpty())python_->setText(path);});
    connect(chooseParent,&QPushButton::clicked,this,[this]{const auto path=QFileDialog::getOpenFileName(this,"Choose model to improve",runPath_,"Apollo model or checkpoint (*.pt *.json)");if(!path.isEmpty())selectParentModel(path);});
    connect(recentModel_,&QPushButton::clicked,this,[this]{selectParentModel(completedRun_);});
    connect(locateOriginal_,&QPushButton::clicked,this,[this]{const auto path=QFileDialog::getOpenFileName(this,"Locate original labeled data",{},"YOLO dataset (*.zip *.yaml *.yml)");if(!path.isEmpty())importDataset(path,true);});
    connect(review_,&QPushButton::clicked,this,&TrainingPanel::reviewData);
    connect(removeSource_,&QPushButton::clicked,this,[this]{const int row=sourcesList_->currentRow();if(row>=0&&sources_[row].toObject()["role"]!="original"){sources_.removeAt(row);invalidateCombination();refreshSources();saveSettings();}});
    connect(openSource_,&QPushButton::clicked,this,[this]{const int row=sourcesList_->currentRow();if(row>=0){const auto data=sources_[row].toObject()["data"].toString();const auto root=QFileInfo(data).absolutePath();QString path=root+"/train/images";if(!QFileInfo(path).isDir())path=root+"/images/train";if(!QFileInfo(path).isDir())path=root;QDesktopServices::openUrl(QUrl::fromLocalFile(path));}});
    connect(sourcesList_,&QListWidget::currentRowChanged,this,[this](int row){
        if(row>=0&&row<sources_.size()){const auto source=sources_[row].toObject();const auto counts=source["images"].toObject();QStringList classes;for(const auto& name:source["classes"].toArray())classes<<name.toString();
            QStringList lines;lines<<QString("Selected: %1\n%2 training | %3 validation | %4 test\nClasses: %5").arg(source["name"].toString(QFileInfo(source["data"].toString()).dir().dirName())).arg(counts["train"].toInt()).arg(counts["val"].toInt()).arg(counts["test"].toInt()).arg(classes.join(", "));
            QStringList components;for(const auto& part:source["components"].toArray()){const auto component=part.toObject();const auto totals=component["images"].toObject();components<<QString("  %1 - %2 train / %3 validation / %4 test").arg(component["name"].toString("Labeled dataset")).arg(totals["train"].toInt()).arg(totals["val"].toInt()).arg(totals["test"].toInt());}if(!components.isEmpty())lines<<"Included datasets:\n"+components.join("\n");
            const auto original=source["source_classes"].toArray();QStringList mappings;for(int i=0;i<original.size()&&i<classes.size();++i)if(original[i].toString()!=classes[i])mappings<<original[i].toString()+" -> "+classes[i];if(!mappings.isEmpty())lines<<"Class names normalized: "+mappings.join(", ");
            sourceInfo_->setText(lines.join("\n"));sourceInfo_->setToolTip(source["data"].toString());}
        updateControls();
    });
    connect(mode_,&QComboBox::currentIndexChanged,this,[this,form,extra,checkpointRow](int index){
        parentBox_->setVisible(index==1);parentModel_={};sources_={};combination_.clear();inspection_={};data_->clear();classes_->clear();parentInfo_->setText("Choose the model you want to improve.");historyInfo_->clear();locateOriginal_->hide();
        lastStatus_={};timing_->clear();metrics_->clear();throughput_->clear();status_->setText(index==1?"Choose the model you want to improve.":"Add a labeled dataset to begin.");
        family_->setEnabled(index==0);model_->setEnabled(index==0&&family_->currentData()!="custom");checkpoint_->setEnabled(index==0);invalidateCombination();refreshSources();saveSettings();
        form->setRowVisible(family_,index==0);form->setRowVisible(model_,index==0);form->setRowVisible(modelInfo_,index==0);extra->setRowVisible(checkpointRow,index==0);
    });
    connect(start_,&QPushButton::clicked,this,&TrainingPanel::startTraining);connect(stop_,&QPushButton::clicked,this,&TrainingPanel::stop);
    connect(folder_,&QPushButton::clicked,this,[this]{QDesktopServices::openUrl(QUrl::fromLocalFile(runPath_));});
    connect(load_,&QPushButton::clicked,this,[this]{if(!busy()&&onLoadModel&&onLoadModel(manifestPath_))status_->setText("Model selected for Aim Engine. Running vision reloads automatically; stopped vision stays stopped.");else status_->setText("Could not select the model. Wait for any capture/script change and check that its JSON and ONNX files still exist.");});
    connect(classes_,&QListWidget::itemChanged,this,[this]{updateControls();});
    connect(name_,&QLineEdit::textChanged,this,[this]{updateControls();});
    for(auto* value:{epochs_,batch_,workers_,patience_})connect(value,&QSpinBox::valueChanged,this,[this]{showRecipe();});
    for(auto* value:{family_,model_,size_,preprocessing_})connect(value,&QComboBox::currentIndexChanged,this,[this]{showRecipe();});
    connect(checkpoint_,&QLineEdit::textChanged,this,[this]{showRecipe();});
    connect(preserveTeamColors_,&QCheckBox::toggled,this,[this]{showRecipe();});
    process_.setProcessChannelMode(QProcess::MergedChannels);
#ifdef Q_OS_WIN
    process_.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* args){args->flags|=CREATE_NO_WINDOW;});
#endif
    connect(&process_,&QProcess::readyReadStandardOutput,this,&TrainingPanel::readOutput);
    connect(&process_,&QProcess::finished,this,[this](int code,QProcess::ExitStatus exit){
        readOutput();timer_.stop();pollStatus();
        const auto batchStage=std::exchange(pitchBatchStage_,0);
        const bool batchSuccess=code==0 && exit==QProcess::NormalExit && !stopping_ && receivedImport_;
        if(action_=="train"&&(code!=0||exit!=QProcess::NormalExit||lastStatus_["state"]!="complete")) {
            manifestPath_.clear();status_->setText(stopping_?"Training stopped. Completed checkpoints are kept in the run folder.":"Training did not complete. "+lastStatus_["message"].toString("Open the training log for details; reduce batch size if GPU memory ran out."));
            if(QFileInfo(runPath_).isDir()&&lastStatus_["state"]!="error"&&lastStatus_["state"]!="cancelled") {
                lastStatus_["state"]=stopping_?"cancelled":"error";lastStatus_["message"]=status_->text();
                QSaveFile record(runPath_+"/status.json");if(record.open(QIODevice::WriteOnly)){record.write(QJsonDocument(lastStatus_).toJson());record.commit();}
            }
        }
        if(action_!="train"&&!receivedImport_)status_->setText(stopping_?"Data preparation stopped.":"Data preparation failed. Check the log and training Python environment.");
        QFile::remove(cancelPath_);if(!requestPath_.isEmpty()){QFile::remove(requestPath_);requestPath_.clear();}action_.clear();stopping_=false;saveSettings();updateControls();if(onBusyChanged)onBusyChanged();
        if(batchSuccess && batchStage) QTimer::singleShot(0,this,[this,batchStage,generation=pitchBatchGeneration_]{
            if(generation!=pitchBatchGeneration_ || busy() || blocked_)return;
            if(batchStage==1) {
                if(parentModel_["classes"].toArray()!=QJsonArray{"ball"} || !parentModel_["original"].isObject()) {
                    status_->setText("Pitch batch needs a ball-only parent with its original dataset available. Choose it in Data and history.");return;
                }
                if(importDataset(pitchBatchData_))pitchBatchStage_=2;
            } else if(batchStage==2) {
                bool added=false;for(const auto& source:sources_)added|=source.toObject()["role"]=="added";
                if(added){reviewData();if(busy())pitchBatchStage_=3;}
            } else if(batchStage==3 && !combination_.isEmpty()) startTraining();
        });
    });
    connect(&process_,&QProcess::errorOccurred,this,[this](QProcess::ProcessError error){if(error==QProcess::FailedToStart){timer_.stop();status_->setText("Could not start GPU training Python: "+process_.errorString());action_.clear();updateControls();if(onBusyChanged)onBusyChanged();}});
    timer_.setInterval(750);connect(&timer_,&QTimer::timeout,this,&TrainingPanel::pollStatus);
    const auto saved=QJsonDocument::fromJson(settings_->value("inspection").toByteArray()).object();if(QFileInfo(saved["data"].toString()).isFile())showInspection(saved);
    completedRun_=settings_->value("lastCompletedRun").toString();runPath_=settings_->value("lastRun").toString();if(!runPath_.isEmpty()){
        pollStatus();const auto state=lastStatus_["state"].toString();
        if(state=="error")status_->setText("Previous training failed: "+lastStatus_["message"].toString());
        else if(state=="cancelled")status_->setText("Previous training was stopped. Completed checkpoints are kept in its run folder.");
        else if(state!="complete")status_->setText("Previous run is unfinished. Its files are available in Open run folder.");
        logPath_=runPath_+".log";QFile log(logPath_);if(log.open(QIODevice::ReadOnly)){log.seek(std::max<qint64>(0,log.size()-65536));auto text=QString::fromUtf8(log.readAll());text.remove(QRegularExpression("\\x1B\\[[0-?]*[ -/]*[@-~]"));text.replace('\r','\n');log_->setPlainText(text);}
    }
    sources_=QJsonDocument::fromJson(settings_->value("sources").toByteArray()).array();
    if(sources_.isEmpty()&&!inspection_.isEmpty())sources_.append(inspection_);
    parentModel_=QJsonDocument::fromJson(settings_->value("parentModel").toByteArray()).object();
    {const QSignalBlocker blocker(mode_);mode_->setCurrentIndex(settings_->value("mode",0).toInt()==1?1:0);}
    parentBox_->setVisible(mode_->currentIndex()==1);family_->setEnabled(mode_->currentIndex()==0);model_->setEnabled(mode_->currentIndex()==0&&family_->currentData()!="custom");checkpoint_->setEnabled(mode_->currentIndex()==0);
    if(mode_->currentIndex()==1&&!parentModel_.isEmpty()){
        const auto savedName=name_->text();const auto savedSize=size_->currentIndex();const auto savedResize=preprocessing_->currentIndex();
        showParent(parentModel_);name_->setText(savedName);size_->setCurrentIndex(savedSize);preprocessing_->setCurrentIndex(savedResize);
    }
    form->setRowVisible(family_,mode_->currentIndex()==0);form->setRowVisible(model_,mode_->currentIndex()==0);form->setRowVisible(modelInfo_,mode_->currentIndex()==0);extra->setRowVisible(checkpointRow,mode_->currentIndex()==0);
    combination_=settings_->value("combination").toString();if(!QFileInfo::exists(combination_))combination_.clear();
    if(mode_->currentIndex()==1&&!parentModel_.isEmpty()&&QFileInfo(completedRun_).canonicalFilePath()==QFileInfo(parentModel_["run"].toString()).canonicalFilePath()){
        lastStatus_={};timing_->clear();metrics_->clear();throughput_->clear();status_->setText(combination_.isEmpty()?"Add labeled data, then review the combination.":"Combination reviewed. Ready to train a new version.");
    }
    refreshSources();updateControls();
    if(runPath_.isEmpty()&&!inspection_.isEmpty()){
        const bool requiresReview=mode_->currentIndex()==1||sources_.size()>1;
        status_->setText(requiresReview&&combination_.isEmpty()?"Data restored. Check and combine the datasets before training.":"Training recipe restored. Review Training setup, then start GPU training.");
    }
}
TrainingPanel::~TrainingPanel(){stopForClose();}
bool TrainingPanel::trainPitchBatch(const QString& parent,const QString& data,int epochs) {
    if(busy()||blocked_||epochs<1||epochs>1000)return false;
    if(startBlockReason&&!startBlockReason().isEmpty())return false;
    pitchBatchData_=data;epochs_->setValue(epochs);
    ++pitchBatchGeneration_;
    if(!selectParentModel(parent))return false;
    pitchBatchStage_=1;return true;
}
QString TrainingPanel::resource(const QString& installed,const QString& source) const {
    const auto deployed=QDir(QCoreApplication::applicationDirPath()).filePath(installed);if(QFileInfo::exists(deployed))return deployed;
    QDir root(QCoreApplication::applicationDirPath());for(int i=0;i<5;++i){const auto path=root.filePath(source);if(QFileInfo::exists(path))return path;if(!root.cdUp())break;}return {};
}
void TrainingPanel::setBlocked(bool value){blocked_=value;updateControls();}
bool TrainingPanel::importExportedDataset(const QString& path) {
    if(busy()||blocked_)return false;
    // Export -> Train means this export, not a previously selected model's
    // datasets. Clear and persist the old recipe before asynchronous validation
    // so failure (or restarting Apollo) cannot train stale inputs.
    mode_->setCurrentIndex(0);parentModel_={};sources_={};
    invalidateCombination();refreshSources();
    manifestPath_.clear();runPath_.clear();lastStatus_={};
    timing_->clear();metrics_->clear();throughput_->clear();
    tabs_->setCurrentIndex(0);saveSettings();updateControls();
    return importDataset(path);
}
bool TrainingPanel::importDataset(const QString& path,bool original) {
    if(busy()||blocked_)return false;
    if(mode_->currentIndex()==1&&parentModel_.isEmpty()){status_->setText("Choose the existing model first, then add data.");return false;}
    if(!QFileInfo(python_->text()).isFile()){status_->setText("Choose the Python executable from your CUDA training environment under Advanced settings.");return false;}
    const auto script=resource("aim/studio.py","tools/aim/studio.py");if(script.isEmpty()){status_->setText("Dataset importer is missing from this Apollo installation.");return false;}
    action_="import";receivedImport_=false;importingOriginal_=original;status_->setText("Checking images, labels and GPU...");
    QStringList arguments{"--source",path,"--cache",cachePath_};
    if(mode_->currentIndex()==1&&!original)arguments<<"--allow-train-only";
    launch(script,arguments);return true;
}
void TrainingPanel::launch(const QString& script,const QStringList& arguments) {
    output_.clear();log_->clear();stopping_=false;
    if(action_!="train"){lastStatus_={};timing_->clear();metrics_->clear();throughput_->clear();}
    cancelPath_=QStandardPaths::writableLocation(QStandardPaths::TempLocation)+"/apollo-training-"+QUuid::createUuid().toString(QUuid::Id128)+".cancel";
    process_.setProgram(python_->text());process_.setArguments(QStringList{"-u",script}+arguments+QStringList{"--cancel",cancelPath_});
    auto env=QProcessEnvironment::systemEnvironment();env.insert("PYTHONUNBUFFERED","1");env.insert("PYTHONIOENCODING","utf-8");process_.setProcessEnvironment(env);
    process_.start();progress_->setRange(0,0);saveSettings();updateControls();if(action_=="train")tabs_->setCurrentIndex(2);if(onBusyChanged)onBusyChanged();
    if(action_=="train")timer_.start();
}
void TrainingPanel::showInspection(const QJsonObject& info) {
    inspection_=info;data_->setText(info["data"].toString());data_->setToolTip(data_->text());classes_->clear();
    const auto names=info["classes"].toArray();const auto selected=info["selected"].toArray();
    classes_->setFixedHeight(std::clamp(int(names.size())*26+8,44,95));
    for(const auto& name:names){auto* item=new QListWidgetItem(name.toString(),classes_);item->setFlags(item->flags()|Qt::ItemIsUserCheckable);item->setCheckState((info.contains("selected")?selected.contains(name):names.size()==1||name.toString().compare("enemy",Qt::CaseInsensitive)==0)?Qt::Checked:Qt::Unchecked);}
    const auto counts=info["images"].toObject();datasetInfo_->setText(QString("%1 training images | %2 validation | %3 test | %4 classes").arg(counts["train"].toInt()).arg(counts["val"].toInt()).arg(counts["test"].toInt()).arg(names.size()));
    gpu_->setText(info["cuda"].toBool()?"GPU: "+info["gpu"].toString():"CUDA is unavailable. Select a CUDA-enabled training Python environment and import again.");
}
void TrainingPanel::startTraining() {
    if(busy()||blocked_)return;
    if(startBlockReason){const auto reason=startBlockReason();if(!reason.isEmpty()){status_->setText(reason);return;}}
    QStringList targets;for(int i=0;i<classes_->count();++i)if(classes_->item(i)->checkState()==Qt::Checked)targets<<classes_->item(i)->text();
    static const QRegularExpression safe("^[A-Za-z0-9][A-Za-z0-9_-]{0,63}$");
    if(targets.isEmpty()||!safe.match(name_->text()).hasMatch()){status_->setText("Choose at least one target class and a model name using letters, digits, hyphens or underscores.");return;}
    if(!QFileInfo(python_->text()).isFile()||!QFileInfo(data_->text()).isFile()){status_->setText("Choose an existing dataset and training Python executable.");return;}
    if((mode_->currentIndex()==1||sources_.size()>1)&&combination_.isEmpty()){status_->setText("Review combined data before starting this version.");return;}
    QString weights=mode_->currentIndex()==1?"custom":model_->currentData().toString();
    if(weights=="custom"){weights=mode_->currentIndex()==1?parentModel_["checkpoint"].toString():checkpoint_->text();if(!QFileInfo(weights).isFile()){status_->setText("Choose an existing starting .pt checkpoint.");return;}}
    else {const auto local=resource("aim/models/"+weights,".deps/ApolloTraining/models/"+weights);if(!local.isEmpty())weights=local;
        else {const auto models=QDir(cachePath_).absoluteFilePath("../base-models");if(!QDir().mkpath(models)){status_->setText("Could not create the base-model cache.");return;}weights=QDir(models).filePath(weights);}}
    const auto script=resource("aim/train.py","tools/aim/train.py");if(script.isEmpty()){status_->setText("Training tools are missing from this Apollo installation.");return;}
    if(destination_->text().trimmed().isEmpty()||!QDir().mkpath(destination_->text())){status_->setText("Choose a writable folder for training results.");return;}
    const auto version=mode_->currentIndex()==1?QString("-v%1").arg(parentModel_["version"].toInt()+1):QString{};
    runPath_=QDir(destination_->text()).absoluteFilePath(name_->text()+version+"-"+QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss")+"-"+QUuid::createUuid().toString(QUuid::Id128).left(6));
    logPath_=runPath_+".log";manifestPath_.clear();lastStatus_={};metrics_->clear();throughput_->clear();timing_->setText("Elapsed: 0m 0s | ETA after the first epoch");
    QStringList args{"--data",data_->text(),"--output",runPath_,"--model-name",name_->text(),"--weights",weights,"--epochs",QString::number(epochs_->value()),"--batch",QString::number(batch_->value()),"--size",size_->currentData().toString(),"--workers",QString::number(workers_->value()),"--patience",QString::number(patience_->value()),"--mosaic","0","--preprocessing",preprocessing_->currentData().toString()};
    for(const auto& target:targets)args<<"--target-class"<<target;
    if(preserveTeamColors_->isChecked())args<<"--preserve-team-colors";
    if(!combination_.isEmpty())args<<"--combination"<<combination_;
    for(const auto& value:sources_){const auto source=value.toObject();const auto data=source["data"].toString();
        if(source["role"]=="added"&&QFileInfo::exists(QFileInfo(data).absolutePath()+"/pitch-export.json"))args<<"--pitch-batch"<<data;
    }
    action_="train";status_->setText("Preparing dataset and loading the starting model...");launch(script,args);
}
void TrainingPanel::readOutput() {
    const auto bytes=process_.readAllStandardOutput();
    if(action_=="train"&&!bytes.isEmpty()){QFile file(logPath_);if(file.open(QIODevice::WriteOnly|QIODevice::Append))file.write(bytes);}
    auto text=QString::fromUtf8(bytes);text.remove(QRegularExpression("\\x1B\\[[0-?]*[ -/]*[@-~]"));text.replace('\r','\n');if(!text.trimmed().isEmpty())log_->appendPlainText(text.trimmed());
    if(action_=="train")return;
    output_+=bytes;if(output_.size()>4*1024*1024){output_.clear();return;}
    int newline;while((newline=output_.indexOf('\n'))>=0){const auto event=QJsonDocument::fromJson(output_.left(newline)).object();output_.remove(0,newline+1);if(event.isEmpty())continue;
        if(event["state"]=="imported"){
            receivedImport_=true;auto source=event;source["role"]=importingOriginal_?"original":"added";
            bool duplicate=false;for(const auto& existing:sources_)duplicate|=existing.toObject()["data"]==source["data"];
            if(duplicate){status_->setText("That dataset is already listed.");continue;}
            if(importingOriginal_)for(int i=int(sources_.size())-1;i>=0;--i)if(sources_[i].toObject()["role"]=="original")sources_.removeAt(i);
            if(importingOriginal_)sources_.prepend(source);else sources_.append(source);
            invalidateCombination();if(mode_->currentIndex()==0&&sources_.size()==1)showInspection(event);refreshSources();
            status_->setText(mode_->currentIndex()==0&&sources_.size()==1?"Dataset ready. Choose targets and Start GPU training.":"Data added. Review the combination to check images and class mappings.");
        }
        else if(event["state"]=="model"){receivedImport_=true;sources_={};inspection_={};classes_->clear();data_->clear();showParent(event);if(event["original"].isObject()){auto original=event["original"].toObject();original["role"]="original";sources_.append(original);}invalidateCombination();refreshSources();status_->setText("Model selected. Add labeled data, then review the combination.");}
        else if(event["state"]=="prepared"){
            receivedImport_=true;combination_=event["report"].toString();auto info=event;if(!parentModel_["target_classes"].toArray().isEmpty())info["selected"]=parentModel_["target_classes"];showInspection(info);refreshSources();
            showReviewSummary();
            if(!readJson(combination_).contains("duplicates_removed"))reviewInfo_->setText(QString("Ready: %1 duplicate images removed; %2 images excluded because they crossed data splits.").arg(event["duplicates_removed"].toInt()).arg(event["overlap_removed"].toInt()));
            status_->setText(mode_->currentIndex()==1?"Combination checked. Start training to save a new model version.":"Combination checked. Ready to train.");
        }
        else if(event["state"]=="checking")status_->setText(event["message"].toString());
        else if(event["state"]=="error"||event["state"]=="cancelled"){receivedImport_=true;status_->setText(event["message"].toString());}
    }
}
void TrainingPanel::pollStatus() {
    if(runPath_.isEmpty()||(!action_.isEmpty()&&action_!="train"))return;
    auto current=readJson(runPath_+"/final-status.json");if(current.isEmpty())current=readJson(runPath_+"/status.json");if(current.isEmpty())return;lastStatus_=current;
    const auto state=current["state"].toString();const int completed=current["completed_epochs"].toInt();const int epochs=current["epochs"].toInt(epochs_->value());
    timing_->setText("Elapsed: "+duration(current["elapsed_seconds"].toDouble())+(state=="training"?(completed>0?" | Estimated training remaining: "+duration(current["elapsed_seconds"].toDouble()/completed*std::max(0,epochs-completed)):" | ETA after the first epoch"):""));
    if(state=="training") {
        const double fraction=current["batches"].toInt()>0?double(current["batch"].toInt())/current["batches"].toInt():0;
        progress_->setRange(0,1000);progress_->setValue(std::min(999,int(1000*(completed+fraction)/std::max(1,epochs))));
        status_->setText(QString("Epoch %1 of %2%3").arg(current["epoch"].toInt()).arg(epochs).arg(current.contains("batch")?QString(" | Batch %1 of %2").arg(current["batch"].toInt()).arg(current["batches"].toInt()):" complete"));
    } else if(state=="complete") {
        completedRun_=runPath_;
        manifestPath_=current["manifest"].toString();progress_->setRange(0,100);progress_->setValue(100);status_->setText("Training finished. The best model is exported and ready to use.");
    } else if(state=="error"||state=="cancelled")status_->setText(current["message"].toString());
    else {progress_->setRange(0,0);status_->setText(state=="evaluating"?"Evaluating the best checkpoint...":state=="exporting"?"Exporting the model for Apollo...":"Preparing training...");}
    if(stopping_)status_->setText("Stopping... completed epoch checkpoints will be kept.");
    if(current.contains("gpu"))gpu_->setText("GPU: "+current["gpu"].toString());
    if(current.contains("images_per_second"))throughput_->setText(QString("Training: %1 images/s | Batch %2 | %3 loading workers | GPU memory reserved: %4 GiB").arg(current["images_per_second"].toDouble(),0,'f',0).arg(current["batch_size"].toInt()).arg(current["workers"].toInt()).arg(current["gpu_memory_gib"].toDouble(),0,'f',1));
    const auto metrics=current["metrics"].toObject();if(metrics.contains("metrics/mAP50(B)"))metrics_->setText(QString("Detection mAP@50: %1% | Precision: %2% | Recall: %3%").arg(metrics["metrics/mAP50(B)"].toDouble()*100,0,'f',1).arg(metrics["metrics/precision(B)"].toDouble()*100,0,'f',1).arg(metrics["metrics/recall(B)"].toDouble()*100,0,'f',1));
    timing_->setVisible(!timing_->text().isEmpty());metrics_->setVisible(!metrics_->text().isEmpty());throughput_->setVisible(!throughput_->text().isEmpty());
}
void TrainingPanel::updateControls() {
    const bool active=busy();controls_->setEnabled(!active&&!blocked_);setupControls_->setEnabled(!active&&!blocked_);
    bool selected=false;for(int i=0;i<classes_->count();++i)selected|=classes_->item(i)->checkState()==Qt::Checked;
    const bool improve=mode_->currentIndex()==1;
    const bool reviewed=!(improve||sources_.size()>1)||!combination_.isEmpty();
    start_->setText(improve?QString("Train new version (v%1)").arg(parentModel_["version"].toInt()+1):"Start GPU training");
    start_->setEnabled(!active&&!blocked_&&selected&&inspection_["cuda"].toBool()&&reviewed&&(!improve||!parentModel_.isEmpty()));stop_->setVisible(active);stop_->setEnabled(active&&!stopping_);
    const int row=sourcesList_->currentRow();const bool chosen=row>=0&&row<sources_.size();
    removeSource_->setEnabled(chosen&&sources_[row].toObject()["role"]!="original");openSource_->setEnabled(chosen);
    bool original=false;for(const auto& source:sources_)original|=source.toObject()["role"]=="original";
    review_->setEnabled(!sources_.isEmpty()&&(!improve||(!parentModel_.isEmpty()&&original)));
    recentModel_->setEnabled(QFileInfo(completedRun_+"/training/weights/best.pt").isFile());
    locateOriginal_->setVisible(improve&&!parentModel_.isEmpty()&&!original);
    load_->setEnabled(!active&&!blocked_&&!manifestPath_.isEmpty()&&QFileInfo(manifestPath_).isFile());folder_->setEnabled(QFileInfo(runPath_).isDir());
    folder_->setToolTip(runPath_);load_->setToolTip(manifestPath_);
    progress_->setVisible(active||(!runPath_.isEmpty()&&!lastStatus_.isEmpty()));timing_->setVisible(!timing_->text().isEmpty());metrics_->setVisible(!metrics_->text().isEmpty());
    throughput_->setVisible(!throughput_->text().isEmpty());
    if(!active&&progress_->maximum()==0){progress_->setRange(0,100);progress_->setValue(0);}
    showRecipe();
}
void TrainingPanel::saveSettings() {
    settings_->setValue("modelWeights",model_->currentData());
    settings_->setValue("preserveTeamColors",preserveTeamColors_->isChecked());
    settings_->setValue("lastCompletedRun",completedRun_);
    settings_->setValue("mode",mode_->currentIndex());settings_->setValue("parentModel",QJsonDocument(parentModel_).toJson(QJsonDocument::Compact));settings_->setValue("sources",QJsonDocument(sources_).toJson(QJsonDocument::Compact));settings_->setValue("combination",combination_);
    settings_->setValue("python",python_->text());settings_->setValue("name",name_->text());settings_->setValue("model",model_->currentIndex());settings_->setValue("Epochs",epochs_->value());settings_->setValue("Batch",batch_->value());settings_->setValue("size",size_->currentData());settings_->setValue("workers",workers_->value());settings_->setValue("patience",patience_->value());settings_->setValue("checkpoint",checkpoint_->text());settings_->setValue("preprocessing",preprocessing_->currentData());settings_->setValue("destination",destination_->text());settings_->setValue("lastRun",runPath_);
    auto info=inspection_;QJsonArray selected;for(int i=0;i<classes_->count();++i)if(classes_->item(i)->checkState()==Qt::Checked)selected.append(classes_->item(i)->text());info["selected"]=selected;settings_->setValue("inspection",QJsonDocument(info).toJson(QJsonDocument::Compact));settings_->sync();
}
void TrainingPanel::selectModelFamily() {
    const auto previous=model_->currentData(Qt::UserRole+1).toString();
    const QSignalBlocker blocker(model_);model_->clear();
    if(family_->currentData()=="custom")model_->addItem("From selected checkpoint","custom");
    else for(const auto& entry:modelFamilies_){const auto family=entry.toObject();if(family["id"]!=family_->currentData().toString())continue;
        for(const auto& value:family["variants"].toArray()){const auto variant=value.toObject();model_->addItem(variant["label"].toString()+" ("+variant["size"].toString()+")",variant["weights"].toString());model_->setItemData(model_->count()-1,variant["size"].toString(),Qt::UserRole+1);}
    }
    const int matching=model_->findData(previous,Qt::UserRole+1);if(matching>=0)model_->setCurrentIndex(matching);
    model_->setEnabled(mode_->currentIndex()==0&&family_->currentData()!="custom");showModelChoice();
}
void TrainingPanel::showModelChoice() {
    if(family_->currentData()=="custom"){modelInfo_->setText("Choose your detection .pt file in Advanced settings.");return;}
    QString description;
    for(const auto& entry:modelFamilies_)if(entry.toObject()["id"]==family_->currentData().toString())description=entry.toObject()["description"].toString();
    modelInfo_->setText(model_->currentData().toString()+" · Downloads when training starts if needed. "+description+" Larger sizes need more GPU memory; reduce batch size if needed.");
}
bool TrainingPanel::selectParentModel(const QString& path) {
    if(busy()||blocked_)return false;
    const auto script=resource("aim/lineage.py","tools/aim/lineage.py");
    if(script.isEmpty()||!QFileInfo(python_->text()).isFile()){status_->setText("Model history tools or the training Python environment are missing.");return false;}
    mode_->setCurrentIndex(1);action_="model";receivedImport_=false;status_->setText("Reading model history and locating the original dataset...");
    launch(script,{"--action","model","--source",path,"--cache",cachePath_});return true;
}
void TrainingPanel::showParent(const QJsonObject& info) {
    parentModel_=info;const auto counts=info["images"].toObject();const auto history=info["history"].toString();
    parentInfo_->setText(history=="unknown"?info["name"].toString()+" | Training history unknown":QString("%1 · version %2\nLearned from %3 training images | %4 validation | %5 test").arg(info["name"].toString()).arg(info["version"].toInt()).arg(counts["train"].toInt()).arg(counts["val"].toInt()).arg(counts["test"].toInt()));
    parentInfo_->setToolTip(info["checkpoint"].toString());
    QStringList lines;
    if(history=="unknown")lines<<"This checkpoint has no matching Apollo training receipt. A .pt file does not contain its original images. Locate the original labeled dataset to continue; earlier history will remain unknown.";
    else {
        lines<<(history=="legacy"?"Recovered from this run's training receipt. This older run recorded dataset names and counts, but no image hashes.":"Training receipt matches this checkpoint. An image and label inventory was saved with the run.");
        for(const auto& entry:info["sources"].toArray()){
            const auto source=entry.toObject();QString name=source["name"].toString(source["project"].toString("Labeled dataset"));
            if(source.contains("version"))name+=" · v"+source["version"].toVariant().toString();
            if(source.contains("images"))name+=QString(" — %1 training, %2 validation, %3 test").arg(source["images"].toObject()["train"].toInt()).arg(source["images"].toObject()["val"].toInt()).arg(source["images"].toObject()["test"].toInt());
            lines<<name;
            for(const auto& part:source["components"].toArray()){const auto component=part.toObject();lines<<"  Includes: "+component["name"].toString();}
        }
        if(!info["ancestors"].toArray().isEmpty()){
            lines<<"Earlier versions:";
            for(const auto& entry:info["ancestors"].toArray()){const auto ancestor=entry.toObject();lines<<QString("%1 · version %2 (%3 training images recorded)").arg(ancestor["name"].toString()).arg(ancestor["version"].toInt()).arg(ancestor["images"].toObject()["train"].toInt());}
        }
        lines<<"Counts above describe this run's inputs. Reused images are not extra unique examples. Validation and test images measure accuracy; they are not used for learning.";
        if(!info["missing_data"].toString().isEmpty())lines<<"Original data could not be found. Locate the original ZIP or YAML below.";
    }
    historyInfo_->setText(lines.join("\n\n"));
    name_->setText(info["name"].toString("detector"));
    size_->setCurrentIndex(std::max(0,size_->findData(info["input_size"].toInt(640))));
    preprocessing_->setCurrentIndex(info["preprocessing"]=="stretch"?1:0);
}
void TrainingPanel::invalidateCombination() {
    combination_.clear();reviewInfo_->setText("Review checks duplicates, overlapping splits and class names before training.");
    inspection_={};data_->clear();classes_->clear();datasetInfo_->setText("Review the data to see the final image counts.");
    if(mode_->currentIndex()==0&&sources_.size()==1)showInspection(sources_[0].toObject());
}
void TrainingPanel::refreshSources() {
    const int selected=sourcesList_->currentRow();sourcesList_->clear();
    for(const auto& entry:sources_){const auto source=entry.toObject();auto name=source["name"].toString();if(name.isEmpty())name=QFileInfo(source["data"].toString()).dir().dirName();
        const auto counts=source["images"].toObject();QStringList classes;for(const auto& value:source["classes"].toArray())classes<<value.toString();
        auto* item=new QListWidgetItem(QString("%1%2\nTrain %3 | Validation %4 | Test %5\nClasses: %6").arg(source["role"]=="original"?"Kept from model: ":"Added: ",name).arg(counts["train"].toInt()).arg(counts["val"].toInt()).arg(counts["test"].toInt()).arg(classes.join(", ")),sourcesList_);item->setToolTip(source["data"].toString());}
    sourcesList_->setMinimumHeight(sources_.size()>1?190:108);
    if(!sources_.isEmpty())sourcesList_->setCurrentRow(std::clamp(selected,0,int(sources_.size())-1));
    else sourceInfo_->setText("Add a labeled YOLO dataset to begin. Existing annotations are used directly.");
    if(!combination_.isEmpty())showReviewSummary();
    else if(!sources_.isEmpty()&&(mode_->currentIndex()==1||sources_.size()>1)){
        reviewInfo_->setText("Review checks duplicates, overlapping splits and class names before training.");
        if(inspection_.isEmpty())datasetInfo_->setText("Review the data to see the final image counts.");
    }
    updateControls();
}
void TrainingPanel::showRecipe() {
    if(!epochs_||!size_||!classes_||!name_)return;
    const bool improve=mode_->currentIndex()==1;
    modeInfo_->setText(improve
        ?"A new version starts from the selected model's weights and combines its available original data with your additions. The previous model is kept. A checkpoint does not contain its training images."
        :"A separate model learns from only the datasets listed below, starting with the weights chosen in Training setup. Earlier Apollo datasets are not added automatically.");
    QStringList lines;
    QString weights=improve?parentModel_["name"].toString("Choose a parent model"):model_->currentData().toString();
    if(weights=="custom")weights=checkpoint_->text().isEmpty()?"Choose a checkpoint":QFileInfo(checkpoint_->text()).fileName();
    lines<<QString("%1: %2").arg(improve?"New version":"New model",name_->text().isEmpty()?"Name your model":name_->text());
    if(sources_.isEmpty())lines<<"No datasets added yet.";
    else {
        auto counts=inspection_["images"].toObject();
        if(inspection_.isEmpty())for(const auto& source:sources_)for(const auto& split:{"train","val","test"})counts[split]=counts[split].toInt()+source.toObject()["images"].toObject()[split].toInt();
        int components=0;bool bundled=false;for(const auto& value:sources_){const int included=value.toObject()["components"].toArray().size();components+=std::max(1,included);bundled|=included>0;}
        const auto sourceSummary=bundled?QString("%1 dataset bundle%2 | %3 source%4").arg(sources_.size()).arg(sources_.size()==1?"":"s").arg(components).arg(components==1?"":"s")
                                        :QString("%1 dataset%2").arg(sources_.size()).arg(sources_.size()==1?"":"s");
        lines<<QString("%1 | %2 train / %3 validation / %4 test%5").arg(sourceSummary).arg(counts["train"].toInt()).arg(counts["val"].toInt()).arg(counts["test"].toInt()).arg(inspection_.isEmpty()?" (before duplicate check)":"");
    }
    lines<<QString("%1 | %2 px | %3 epochs | Batch %4").arg(weights).arg(size_->currentData().toInt()).arg(epochs_->value()).arg(batch_->value());
    if(preserveTeamColors_->isChecked())lines<<"Team colors preserved during training";
    QStringList targets;for(int i=0;i<classes_->count();++i)if(classes_->item(i)->checkState()==Qt::Checked)targets<<classes_->item(i)->text();
    if(!targets.isEmpty())lines<<"Assist targets: "+targets.join(", ");
    recipe_->setText(lines.join("\n"));
}
void TrainingPanel::showReviewSummary() {
    const auto report=readJson(combination_);
    if(report.isEmpty()){reviewInfo_->setText("Combined data is reviewed. Training rechecks the files before using them.");return;}
    QStringList lines;lines<<QString("Ready: %1 duplicate images removed; %2 images excluded because they crossed data splits.").arg(report["duplicates_removed"].toInt()).arg(report["overlap_removed"].toInt());
    QStringList classes;for(const auto& name:report["classes"].toArray())classes<<name.toString();if(!classes.isEmpty())lines<<"Combined classes: "+classes.join(", ");
    if(!report["new_classes"].toArray().isEmpty())lines<<"New classes were added. Review the assist target selection below.";
    lines<<"Original datasets are kept. Training checks that the reviewed files have not changed.";
    reviewInfo_->setText(lines.join("\n"));
}
void TrainingPanel::reviewData() {
    if(busy()||blocked_||sources_.isEmpty())return;
    const auto script=resource("aim/lineage.py","tools/aim/lineage.py");
    if(script.isEmpty()||!QFileInfo(python_->text()).isFile()){status_->setText("Choose a training Python environment in Advanced settings.");return;}
    requestPath_=QStandardPaths::writableLocation(QStandardPaths::TempLocation)+"/apollo-combination-"+QUuid::createUuid().toString(QUuid::Id128)+".json";
    QSaveFile file(requestPath_);if(!file.open(QIODevice::WriteOnly)){status_->setText("Could not save the data review request.");return;}
    file.write(QJsonDocument(QJsonObject{{"parent",mode_->currentIndex()==1?parentModel_:QJsonObject{}},{"sources",sources_}}).toJson());
    if(!file.commit()){status_->setText("Could not save the data review request.");return;}
    combination_.clear();action_="prepare";receivedImport_=false;status_->setText("Checking and combining data. Originals stay in their existing folders...");
    launch(script,{"--action","prepare","--request",requestPath_,"--cache",cachePath_});
}
void TrainingPanel::applyResources(int preset) {
    const int batches[]{8,16,32}, loaders[]{0,2,4};
    const int cpuLimit=std::max(1,QThread::idealThreadCount()/2);
    {const QSignalBlocker batchBlock(batch_),workerBlock(workers_);batch_->setValue(batches[preset]);workers_->setValue(std::min(loaders[preset],cpuLimit));}
    showResources();
}
void TrainingPanel::showResources() {
    const int batches[]{8,16,32}, loaders[]{0,2,4};const QStringList names{"Light","Balanced","Fast"};QString name="Custom";
    for(int i=0;i<3;++i)if(batch_->value()==batches[i]&&workers_->value()==std::min(loaders[i],std::max(1,QThread::idealThreadCount()/2))){name=names[i];const QSignalBlocker blocker(resources_);resources_->setValue(i);break;}
    resourceInfo_->setText(QString("%1: %2 images per batch, %3 loading workers. Applies to the next run.").arg(name).arg(batch_->value()).arg(workers_->value()));
}
void TrainingPanel::stop() {
    ++pitchBatchGeneration_;
    pitchBatchStage_=0;
    if(!busy())return;QFile file(cancelPath_);if(!file.open(QIODevice::WriteOnly)){status_->setText("Could not write the stop request.");return;}file.close();stopping_=true;status_->setText("Stopping... completed epoch checkpoints will be kept.");updateControls();
    const auto request=cancelPath_;QTimer::singleShot(15000,this,[this,request]{if(busy()&&stopping_&&cancelPath_==request)process_.kill();});
}
void TrainingPanel::stopForClose() {
    ++pitchBatchGeneration_;
    pitchBatchStage_=0;
    if(busy()){stop();if(!process_.waitForFinished(3000)){process_.kill();process_.waitForFinished(2000);}}
    saveSettings();
}
}
