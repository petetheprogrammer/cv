#include "app/training_panel.h"
#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFontDatabase>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QProgressBar>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QSlider>
#include <QTemporaryDir>
#include <QThread>
#include <QToolButton>
#include <QTabWidget>
#include <QCheckBox>
#include <QWheelEvent>
#include <iostream>

using apollo::app::TrainingPanel;
namespace {
int checks{};
void check(bool condition,const char* message){++checks;if(!condition){std::cerr<<"FAIL: "<<message<<std::endl;std::exit(1);}}
void write(const QString& path,const QJsonObject& value){QFile file(path);if(!file.open(QIODevice::WriteOnly))std::exit(2);file.write(QJsonDocument(value).toJson());}
QJsonObject read(const QString& path){QFile file(path);if(!file.open(QIODevice::ReadOnly))std::exit(2);return QJsonDocument::fromJson(file.readAll()).object();}
template<class Predicate>bool waitFor(Predicate condition){QElapsedTimer timer;timer.start();while(!condition()&&timer.elapsed()<6000){QApplication::processEvents();QThread::msleep(5);}QApplication::processEvents();return condition();}
}
int main(int argc,char** argv){
    // Fixture process tests the real launch/status/cancel channel, never a GPU model.
    if(argc>2&&QString::fromLocal8Bit(argv[1])=="-u"){
        QCoreApplication app(argc,argv);const auto args=app.arguments();
        const auto value=[&](const QString& key){const int index=args.indexOf(key);return index>=0?args.value(index+1):QString{};};
        if(args[2].endsWith("studio.py")){
            write(QFileInfo(value("--source")).absolutePath()+"/import-options.json",{{"allow_train_only",args.contains("--allow-train-only")}});
            if(value("--source").contains("invalid")){std::cout<<"{\"state\":\"error\",\"message\":\"Invalid labels\"}"<<std::endl;return 1;}
            const QJsonObject result{{"state","imported"},{"data",value("--source")},{"classes",value("--source").contains("ball")?QJsonArray{"ball"}:QJsonArray{"enemy","ally"}},{"images",QJsonObject{{"train",8},{"val",4}}},{"cuda",true},{"gpu","Test GPU"}};
            std::cout<<QJsonDocument(result).toJson(QJsonDocument::Compact).constData()<<std::endl;return 0;
        }
        if(args[2].endsWith("lineage.py")){
            if(value("--action")=="model"){
                const auto data=QFileInfo(value("--source")).absolutePath()+"/data with spaces.yaml";
                QJsonObject original{{"data",data},{"name","BO2 fixture v7"},{"classes",QJsonArray{"enemy","ally"}},{"images",QJsonObject{{"train",8},{"val",4}}}};
                QJsonObject result{{"state","model"},{"checkpoint",value("--source")},{"sha256","fixture"},{"name","bo2"},{"version",1},{"history","legacy"},{"images",QJsonObject{{"train",8},{"val",4}}},{"classes",QJsonArray{"enemy","ally"}},{"original",original},{"target_classes",QJsonArray{"enemy"}}};
                if(value("--source").contains("ball")){original["classes"]=QJsonArray{"ball"};result["original"]=original;result["classes"]=QJsonArray{"ball"};result["target_classes"]=QJsonArray{"ball"};}
                if(value("--source").contains("unknown")){result["history"]="unknown";result["original"]=QJsonValue();result["images"]=QJsonObject{};}
                std::cout<<QJsonDocument(result).toJson(QJsonDocument::Compact).constData()<<std::endl;return 0;
            }
            const auto request=read(value("--request"));const auto root=value("--cache")+"/fixture-combined";QDir().mkpath(root);write(root+"/request.json",request);
            const auto data=root+"/data.yaml";write(data,{});const auto report=root+"/combination.json";auto receipt=request;receipt["duplicates_removed"]=1;receipt["overlap_removed"]=0;receipt["classes"]=QJsonArray{"enemy","ally"};write(report,receipt);
            const QJsonObject result{{"state","prepared"},{"data",data},{"report",report},{"classes",request["parent"].toObject()["classes"].toArray()==QJsonArray{"ball"}?QJsonArray{"ball"}:QJsonArray{"enemy","ally"}},{"images",QJsonObject{{"train",15},{"val",8}}},{"cuda",true},{"gpu","Test GPU"},{"duplicates_removed",1},{"overlap_removed",0}};
            std::cout<<QJsonDocument(result).toJson(QJsonDocument::Compact).constData()<<std::endl;return 0;
        }
        const auto root=value("--output");QDir().mkpath(root);write(root+"/arguments.json",{{"arguments",QJsonArray::fromStringList(args)}});
        for(int i=0;i<80;++i){
            if(QFileInfo::exists(value("--cancel"))){write(root+"/status.json",{{"state","cancelled"},{"message","Fixture stopped"}});return 0;}
            write(root+"/status.json",{{"state","training"},{"epoch",1},{"completed_epochs",0},{"epochs",2},{"batch",i+1},{"batches",80},{"elapsed_seconds",i/20.}});QThread::msleep(25);
        }
        if(value("--model-name")=="failure"){write(root+"/status.json",{{"state","error"},{"message","CUDA out of memory"}});return 1;}
        const auto manifest=root+"/"+value("--model-name")+".json";write(manifest,{{"schema","fixture-only"}});
        write(root+"/final-status.json",{{"state","complete"},{"manifest",manifest},{"elapsed_seconds",2.},{"metrics",QJsonObject{{"metrics/mAP50(B)",.8}}}});return 0;
    }
    qputenv("QT_QPA_PLATFORM","offscreen");QApplication app(argc,argv);app.setStyle("Fusion");
    QFontDatabase::addApplicationFont(QDir(qEnvironmentVariable("WINDIR")).filePath("Fonts/segoeui.ttf"));app.setFont(QFont("Segoe UI",9));
    if(argc>2){QFile theme(QString::fromLocal8Bit(argv[2]));if(theme.open(QIODevice::ReadOnly))app.setStyleSheet(QString::fromUtf8(theme.readAll()));}
    QTemporaryDir temp;const auto data=temp.path()+"/data with spaces.yaml";QFile file(data);if(!file.open(QIODevice::WriteOnly))return 2;file.write("fixture");file.close();
    QSettings settings(temp.path()+"/training.ini",QSettings::IniFormat);settings.setValue("python",QCoreApplication::applicationFilePath());settings.sync();
    TrainingPanel panel(temp.path());panel.resize(500,820);panel.show();
    auto* steps=panel.findChild<QTabWidget*>("trainingSteps");auto* recipe=panel.findChild<QLabel*>("trainingRecipe");
    check(steps&&steps->count()==3&&steps->currentIndex()==0,"Data, setup and progress are separate navigable steps");
    check(panel.findChild<QLabel*>("trainingModeInfo")->text().contains("Earlier Apollo datasets are not added automatically"),"New-model mode explicitly describes which data it will use");
    panel.findChild<QPushButton*>("trainingNextSetup")->click();check(steps->currentIndex()==1,"Data page provides a direct next step to training settings");steps->setCurrentIndex(0);
    auto* family=panel.findChild<QComboBox*>("trainingModelFamily");auto* preset=panel.findChild<QComboBox*>("trainingModel");
    check(family&&family->count()==7&&preset->currentData()=="yolov8n.pt","Legacy Nano setting migrates to the family and size selectors");
    const QStringList families{"v8","11","12","v9","v10","v5u"};int presets=0;
    for(const auto& id:families){family->setCurrentIndex(family->findData(id));check(preset->count()==(id=="v10"?6:5),"Every YOLO family exposes its available detection sizes");presets+=preset->count();}
    check(presets==31,"31 named detection presets are available without entering paths");
    family->setCurrentIndex(family->findData("11"));preset->setCurrentIndex(preset->findData("yolo11x.pt"));
    family->setCurrentIndex(family->findData("12"));check(preset->currentData()=="yolo12x.pt","Changing family preserves size when it exists");
    family->setCurrentIndex(family->findData("custom"));check(preset->currentData()=="custom"&&!preset->isEnabled()&&panel.findChild<QToolButton*>("trainingAdvanced")->isChecked(),"Custom checkpoint remains accessible and reveals its chooser");
    family->setCurrentIndex(family->findData("v8"));preset->setCurrentIndex(preset->findData("yolov8n.pt"));
    auto* start=panel.findChild<QPushButton*>("trainingStart");auto* stop=panel.findChild<QPushButton*>("trainingStop");auto* load=panel.findChild<QPushButton*>("trainingLoad");auto* status=panel.findChild<QLabel*>("trainingStatus");
    check(!start->isEnabled(),"Training requires a validated dataset and selected classes");
    check(panel.importDataset(data),"Import launches using structured arguments with spaces");check(waitFor([&]{return !panel.busy();}),"Import finishes asynchronously");
    check(!read(temp.path()+"/import-options.json")["allow_train_only"].toBool(),"New-model imports require their own validation set");
    auto* classes=panel.findChild<QListWidget*>("trainingClasses");check(classes->count()==2&&classes->item(0)->checkState()==Qt::Checked&&classes->item(1)->checkState()==Qt::Unchecked,"Enemy preselected; ally stays unchecked");
    check(start->isEnabled(),"Validated CUDA dataset enables training");
    check(recipe->text().contains("8 train / 4 validation / 0 test")&&recipe->text().contains("Assist targets: enemy"),"Persistent recipe shows the actual data counts and allowed target classes");
    check(panel.findChild<QListWidget*>("trainingSources")->item(0)->text().contains("Train 8 | Validation 4 | Test 0")&&panel.findChild<QListWidget*>("trainingSources")->item(0)->text().contains("enemy, ally"),"Source cards expose image splits and every learned class before training");
    classes->item(0)->setCheckState(Qt::Unchecked);check(!start->isEnabled(),"No target class disables training");classes->item(0)->setCheckState(Qt::Checked);
    panel.setBlocked(true);check(!start->isEnabled()&&!panel.importDataset(data),"Annotation job blocks imports and training");panel.setBlocked(false);
    panel.startBlockReason=[]{return QString("Vision is running");};start->click();check(!panel.busy()&&status->text()=="Vision is running","Live vision blocks GPU training");panel.startBlockReason={};
    auto* epochs=panel.findChild<QSpinBox*>("trainingEpochs");check(epochs->value()==100,"Default is 100 epochs");
    QWheelEvent wheel(QPointF(5,5),epochs->mapToGlobal(QPoint(5,5)),{},QPoint(0,120),Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);epochs->setFocus();QApplication::sendEvent(epochs,&wheel);check(epochs->value()==100,"Wheel scroll cannot alter epochs");
    auto* resources=panel.findChild<QSlider*>("trainingResources");auto* batch=panel.findChild<QSpinBox*>("trainingBatch");auto* workers=panel.findChild<QSpinBox*>("trainingWorkers");
    check(resources&&resources->value()==0&&batch->value()==8&&workers->value()==0,"Existing resource settings are preserved as Light");
    QApplication::sendEvent(resources,&wheel);check(resources->value()==0&&batch->value()==8,"Wheel scrolling does not change training resources");
    resources->setValue(2);check(batch->value()==32&&workers->value()>0,"Fast increases batch size and parallel image loading");
    batch->setValue(12);check(panel.findChild<QLabel*>("trainingResourceInfo")->text().startsWith("Custom"),"Manual tuning is labeled Custom and is not overwritten");
    resources->setValue(1);check(batch->value()==16&&workers->value()>0&&panel.findChild<QLabel*>("trainingResourceInfo")->text().startsWith("Balanced"),"Balanced sets both resource options");
    epochs->setValue(2);panel.findChild<QLineEdit*>("trainingDestination")->setText(temp.path()+"/model runs");panel.findChild<QLineEdit*>("trainingName")->setText("bo2-detector");
    auto* preserveColors=panel.findChild<QCheckBox*>("trainingPreserveTeamColors");check(preserveColors&&!preserveColors->isChecked(),"Color preservation is an explicit opt-in for existing recipes");preserveColors->setChecked(true);
    check(recipe->text().contains("bo2-detector")&&recipe->text().contains("2 epochs")&&recipe->text().contains("Batch 16"),"Training recipe updates immediately when settings change");
    family->setCurrentIndex(family->findData("11"));preset->setCurrentIndex(preset->findData("yolo11s.pt"));
    QApplication::sendEvent(family,&wheel);QApplication::sendEvent(preset,&wheel);check(family->currentData()=="11"&&preset->currentData()=="yolo11s.pt","Wheel scrolling cannot change model family or size");
    int loaded=0;panel.onLoadModel=[&](const QString& path){++loaded;return QFileInfo::exists(path);};
    start->click();check(panel.busy()&&!start->isEnabled()&&!classes->isEnabled(),"Training locks its input settings");
    check(steps->currentIndex()==2&&steps->isEnabled()&&panel.findChild<QToolButton*>("trainingShowLog")->isEnabled(),"Running training opens progress while navigation and log controls remain usable");
    check(!resources->isEnabled(),"Resource changes wait for the next run instead of pretending to alter a running loader");
    check(waitFor([&]{return status->text().contains("Batch");}),"Batch progress reaches the UI while training runs");
    check(waitFor([&]{return !panel.busy();}),"Training completes without blocking UI");check(load->isEnabled(),"Only a completed run enables loading the model");
    check(panel.findChild<QProgressBar*>("trainingProgress")->value()==100,"Progress reaches 100 only after export completes");
    settings.sync();const auto first=settings.value("lastRun").toString();const auto args=read(first+"/arguments.json")["arguments"].toArray();check(args.contains(data)&&args.contains("bo2-detector")&&args.contains("enemy")&&!args.contains("ally"),"Dataset, name and target selection reach trainer unchanged");
    QStringList actualArgs;for(const auto& arg:args)actualArgs<<arg.toString();
    check(actualArgs.value(actualArgs.indexOf("--batch")+1)=="16"&&actualArgs.value(actualArgs.indexOf("--workers")+1)==QString::number(workers->value()),"Resource slider settings reach the actual training process");
    check(QFileInfo(actualArgs.value(actualArgs.indexOf("--weights")+1)).fileName()=="yolo11s.pt","Selected YOLO11 weights reach the trainer's local cache/download path");
    check(actualArgs.contains("--preserve-team-colors")&&recipe->text().contains("Team colors preserved"),"Color preservation reaches the actual trainer and is shown in the recipe");
    check(read(first+"/status.json")["state"]=="training"&&load->isEnabled(),"Durable terminal record takes precedence over a locked stale progress file");
    load->click();check(loaded==1,"Use model calls Apollo integration with the completed manifest");
    if(argc>1)panel.grab().save(QString::fromLocal8Bit(argv[1])+"-training.png");
    start->click();check(panel.busy()&&!load->isEnabled(),"New run clears previous model loading while active");stop->click();check(waitFor([&]{return !panel.busy();}),"Stop reaches worker and releases GPU job state");check(!load->isEnabled()&&status->text().contains("stopped"),"Cancelled training cannot be loaded as a completed model");
    panel.findChild<QLineEdit*>("trainingName")->setText("failure");start->click();check(waitFor([&]{return !panel.busy();}),"Failed training exits");check(status->text().contains("CUDA out of memory")&&!load->isEnabled(),"Training errors remain visible and cannot load stale output");
    check(panel.importDataset(temp.path()+"/invalid.yaml"),"Invalid import begins validation");check(waitFor([&]{return !panel.busy();}),"Invalid import finishes");check(status->text()=="Invalid labels","Importer error is shown without claiming success");
    panel.stopForClose();
    {TrainingPanel reopened(temp.path());check(reopened.findChild<QComboBox*>("trainingModelFamily")->currentData()=="11"&&reopened.findChild<QComboBox*>("trainingModel")->currentData()=="yolo11s.pt","Model selection persists by filename instead of a changing dropdown index");check(reopened.findChild<QCheckBox*>("trainingPreserveTeamColors")->isChecked(),"Color preservation remains part of the saved recipe");}
    for(int legacy=0;legacy<4;++legacy){QTemporaryDir old;QSettings prior(old.path()+"/training.ini",QSettings::IniFormat);prior.setValue("model",legacy);prior.sync();TrainingPanel migrated(old.path());const QStringList expected{"yolov8n.pt","yolov8s.pt","yolov8m.pt","custom"};check(migrated.findChild<QComboBox*>("trainingModel")->currentData()==expected[legacy],"Existing Nano, Small, Medium and custom settings migrate without changing architecture");}
    {TrainingPanel reopened(temp.path());check(reopened.findChild<QListWidget*>("trainingClasses")->count()==2,"Imported dataset and target selection survive reopening");check(reopened.findChild<QSlider*>("trainingResources")->value()==1,"Resource preset is restored from persisted batch and worker settings");}
    check(QFileInfo::exists(first+"/bo2-detector.json"),"Subsequent runs preserve previous model artifacts");
    const auto checkpoint=temp.path()+"/best.pt";write(checkpoint,{{"fixture",true}});
    check(panel.selectParentModel(checkpoint),"Existing model history loads in a background worker");check(waitFor([&]{return !panel.busy();}),"Model history finishes");
    check(panel.findChild<QComboBox*>("trainingMode")->currentIndex()==1&&!start->isEnabled(),"Improving requires a reviewed data combination");
    auto* sources=panel.findChild<QListWidget*>("trainingSources");auto* review=panel.findChild<QPushButton*>("trainingReviewData");
    check(sources->count()==1&&sources->item(0)->text().contains("Kept from model"),"Original training dataset is retained and clearly labeled");
    check(!panel.findChild<QPushButton*>("trainingRemoveSource")->isEnabled(),"Original data cannot be removed accidentally");
    check(panel.findChild<QLabel*>("trainingHistoryInfo")->text().contains("no image hashes"),"Legacy history does not claim exact original image verification");
    check(panel.importDataset(data),"Re-adding the same data can be checked");check(waitFor([&]{return !panel.busy();}),"Repeat import completes");check(sources->count()==1,"Same source path is not added twice");
    const auto addition=temp.path()+"/extra.yaml";write(addition,{});
    check(panel.importDataset(addition),"New data imports alongside the original");check(waitFor([&]{return !panel.busy();}),"Additional data finishes");
    check(read(temp.path()+"/import-options.json")["allow_train_only"].toBool(),"Improvement additions can reuse validation from the parent");
    check(sources->count()==2&&!start->isEnabled()&&review->isEnabled(),"New data requires a review before training");
    review->click();check(waitFor([&]{return !panel.busy();}),"Combined data review completes");
    check(start->isEnabled()&&start->text().contains("v2"),"Reviewed data enables a separate version 2");
    check(panel.findChild<QLabel*>("trainingReviewInfo")->text().contains("1 duplicate"),"Duplicate removal results are visible before training");
    sources->setCurrentRow(1);panel.findChild<QPushButton*>("trainingRemoveSource")->click();check(sources->count()==1&&!start->isEnabled(),"Removing an addition invalidates the old combination");
    panel.importDataset(addition);check(waitFor([&]{return !panel.busy();}),"Addition can be restored");review->click();check(waitFor([&]{return !panel.busy();}),"Updated combination is reviewed again");
    panel.findChild<QToolButton*>("trainingHistory")->setChecked(true);
    if(argc>1)panel.grab().save(QString::fromLocal8Bit(argv[1])+"-improve.png");
    panel.stopForClose();
    {TrainingPanel reopened(temp.path());check(reopened.findChild<QComboBox*>("trainingMode")->currentIndex()==1&&reopened.findChild<QListWidget*>("trainingSources")->count()==2,"Parent model and pending additions survive reopening");check(reopened.findChild<QPushButton*>("trainingStart")->isEnabled(),"Reviewed state survives reopening");check(reopened.findChild<QLabel*>("trainingReviewInfo")->text().contains("1 duplicate")&&reopened.findChild<QLabel*>("trainingReviewInfo")->text().contains("enemy, ally"),"Combined-data exclusions and classes remain visible after reopening");}
    start->click();check(waitFor([&]{return !panel.busy();}),"Version 2 training completes");settings.sync();const auto improved=settings.value("lastRun").toString();
    QStringList improvedArgs;for(const auto& arg:read(improved+"/arguments.json")["arguments"].toArray())improvedArgs<<arg.toString();
    check(improved.contains("-v2-")&&improved!=first&&improvedArgs.value(improvedArgs.indexOf("--weights")+1)==checkpoint&&improvedArgs.contains("--combination"),"New version starts from the selected checkpoint and records the reviewed combination");
    check(read(checkpoint)["fixture"].toBool()&&QFileInfo::exists(first+"/bo2-detector.json"),"Improvement preserves the parent and previous exports");
    const auto unknown=temp.path()+"/unknown.pt";write(unknown,{});panel.selectParentModel(unknown);check(waitFor([&]{return !panel.busy();}),"Unknown history can be inspected");
    check(panel.findChild<QLabel*>("trainingParentInfo")->text().contains("history unknown")&&!review->isEnabled()&&!start->isEnabled(),"Unknown models require the user to locate original data, with no invented history");
    panel.findChild<QComboBox*>("trainingMode")->setCurrentIndex(0);check(sources->count()==0&&recipe->text().contains("New model")&&!recipe->text().contains("New version"),"Switching to a separate new model clears inherited data and updates the recipe");
    {
        QTemporaryDir prepared;QSettings saved(prepared.path()+"/training.ini",QSettings::IniFormat);
        const QJsonArray components{QJsonObject{{"name","Team A"},{"images",QJsonObject{{"train",3},{"val",1}}}},QJsonObject{{"name","Team B"},{"images",QJsonObject{{"train",3},{"val",1}}}},QJsonObject{{"name","Team C"},{"images",QJsonObject{{"train",2},{"val",2}}}}};
        const QJsonObject source{{"data",data},{"name","Combined team data"},{"components",components},{"classes",QJsonArray{"enemy","ally"}},{"images",QJsonObject{{"train",8},{"val",4}}},{"cuda",true}};
        saved.setValue("sources",QJsonDocument(QJsonArray{source}).toJson(QJsonDocument::Compact));saved.setValue("inspection",QJsonDocument(source).toJson(QJsonDocument::Compact));saved.sync();
        TrainingPanel restored(prepared.path());
        check(restored.findChild<QLabel*>("trainingStatus")->text().contains("Training recipe restored")&&restored.findChild<QPushButton*>("trainingStart")->isEnabled(),"A valid staged recipe opens ready instead of asking for another dataset import");
        check(restored.findChild<QLabel*>("trainingRecipe")->text().contains("1 dataset bundle | 3 sources")&&restored.findChild<QLabel*>("trainingRecipe")->text().contains("8 train / 4 validation"),"Bundled input reports its component sources without multiplying final image counts");
        const auto details=restored.findChild<QLabel*>("trainingSourceInfo")->text();check(details.contains("Team A - 3 train / 1 validation")&&details.contains("Team C - 2 train / 2 validation"),"Bundled source details retain each individual dataset count");
    }
    {
        QTemporaryDir exported;QSettings options(exported.path()+"/training.ini",QSettings::IniFormat);
        options.setValue("python",QCoreApplication::applicationFilePath());options.sync();
        TrainingPanel handoff(exported.path());
        auto* go=handoff.findChild<QPushButton*>("trainingStart");
        auto* inputs=handoff.findChild<QListWidget*>("trainingSources");
        check(handoff.selectParentModel(checkpoint)&&waitFor([&]{return !handoff.busy();}),"Export handoff fixture starts with an older parent dataset");
        handoff.findChild<QPushButton*>("trainingReviewData")->click();check(waitFor([&]{return !handoff.busy();})&&go->isEnabled(),"Old dataset was ready to train before the export handoff");
        check(handoff.importExportedDataset(exported.path()+"/invalid.yaml"),"Export handoff validates the requested export");
        check(!go->isEnabled()&&inputs->count()==0,"Export handoff immediately removes the previous dataset from the active recipe");
        check(waitFor([&]{return !handoff.busy();})&&!go->isEnabled(),"Failed exported data cannot fall back to the previous training dataset");
        check(handoff.findChild<QLabel*>("trainingStatus")->text()=="Invalid labels","Export validation errors stay visible");
        handoff.stopForClose();
        {TrainingPanel reopened(exported.path());check(!reopened.findChild<QPushButton*>("trainingStart")->isEnabled()&&reopened.findChild<QListWidget*>("trainingSources")->count()==0,"Restart after a failed export does not restore the stale training recipe");}
        check(handoff.importExportedDataset(data)&&waitFor([&]{return !handoff.busy();}),"Corrected export can be loaded after failure");
        check(go->isEnabled()&&inputs->count()==1&&handoff.findChild<QComboBox*>("trainingMode")->currentIndex()==0,"Corrected export trains alone without inheriting the previous model's dataset");
        check(handoff.findChild<QLabel*>("trainingDatasetInfo")->text().contains("8 training images"),"Export handoff shows only the imported dataset count");
    }
    {
        QTemporaryDir pitchBatch;QSettings options(pitchBatch.path()+"/training.ini",QSettings::IniFormat);options.setValue("python",QCoreApplication::applicationFilePath());options.sync();
        const auto parent=pitchBatch.path()+"/ball.pt",batch=pitchBatch.path()+"/ball.yaml";write(parent,{});write(batch,{});
        write(pitchBatch.path()+"/pitch-export.json",{{"schema","apollo.pitch-export/1"}});
        TrainingPanel pipeline(pitchBatch.path());pipeline.findChild<QLineEdit*>("trainingDestination")->setText(pitchBatch.path()+"/runs");
        check(pipeline.trainPitchBatch(parent,batch,12),"Explicit Train batch starts the parent-model handoff");
        check(waitFor([&]{return pipeline.findChild<QLabel*>("trainingStatus")->text().contains("Training finished");}),"Pitch handoff imports added data, reviews the merge and finishes the fixture training process");
        check(pipeline.findChild<QListWidget*>("trainingSources")->count()==2,"Pitch training retains original and added datasets");
        check(pipeline.findChild<QSpinBox*>("trainingEpochs")->value()==12,"Pitch training uses the requested epochs");
        options.sync();const auto batchRun=options.value("lastRun").toString();
        const auto batchArgs=read(batchRun+"/arguments.json")["arguments"].toArray();bool batchPassed=false;
        for(int i=0;i+1<batchArgs.size();++i)batchPassed|=batchArgs[i]=="--pitch-batch"&&batchArgs[i+1]==batch;
        check(batchPassed,"Training receives the exact submitted export after the dataset preparation stages");
        pipeline.stopForClose();
        TrainingPanel cancelled(pitchBatch.path());check(cancelled.trainPitchBatch(parent,batch,12),"Second fixture handoff starts");cancelled.stopForClose();
        QElapsedTimer elapsed;elapsed.start();while(elapsed.elapsed()<100){QApplication::processEvents();QThread::msleep(5);}
        check(!cancelled.busy(),"Closing during preparation cannot restart a queued training stage");
    }
    std::cout<<checks<<" training interface checks passed\n";
}
