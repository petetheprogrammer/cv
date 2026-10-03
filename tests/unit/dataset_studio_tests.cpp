#include "app/dataset_studio.h"
#include "app/pitch_studio.h"
#include <QApplication>
#include <QAbstractItemModel>
#include <QFile>
#include <QFontDatabase>
#include <QJsonDocument>
#include <QListWidget>
#include <QMouseEvent>
#include <QMessageBox>
#include <QPushButton>
#include <QTemporaryDir>
#include <QDir>
#include <QDialog>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QDropEvent>
#include <QMimeData>
#include <QInputDialog>
#include <QProgressBar>
#include <QLabel>
#include <QLineEdit>
#include <QKeyEvent>
#include <QSettings>
#include <QScrollBar>
#include <QSlider>
#include <QSpinBox>
#include <QTabWidget>
#include <QTimer>
#include <QThread>
#include <QElapsedTimer>
#include <QDateTime>
#include <QWheelEvent>
#include <cstdlib>
#include <iostream>

using namespace apollo::app;
namespace {
int checks{};
void check(bool value,const char* message){++checks;if(!value){std::cerr<<"FAIL: "<<message<<'\n';std::exit(1);}}
void mouse(QWidget& widget,QEvent::Type type,QPointF p,Qt::MouseButton button,Qt::MouseButtons buttons){QMouseEvent e(type,p,widget.mapToGlobal(p.toPoint()),button,buttons,Qt::NoModifier);QApplication::sendEvent(&widget,&e);}
void drag(QWidget& widget,QPointF from,QPointF to){mouse(widget,QEvent::MouseButtonPress,from,Qt::LeftButton,Qt::LeftButton);mouse(widget,QEvent::MouseMove,to,Qt::NoButton,Qt::LeftButton);mouse(widget,QEvent::MouseButtonRelease,to,Qt::LeftButton,Qt::NoButton);}
void write(const QString& path,const QJsonObject& object){QFile f(path);check(f.open(QIODevice::WriteOnly),"Fixture is writable");f.write(QJsonDocument(object).toJson());}
QJsonObject read(const QString& path){QFile f(path);check(f.open(QIODevice::ReadOnly),"Annotation is readable");return QJsonDocument::fromJson(f.readAll()).object();}
}
int main(int argc,char** argv){
    // A separate process exercises the real UI request-file channel without
    // loading a model or touching anything outside the temporary fixture.
    if(argc>2&&(QString::fromLocal8Bit(argv[1])=="-u"||(QString::fromLocal8Bit(argv[1])=="-I"&&QString::fromLocal8Bit(argv[2])=="-u"))) {
        QString requestPath,root,action;
        for(int i=2;i+1<argc;++i){const auto arg=QString::fromLocal8Bit(argv[i]);if(arg=="--request")requestPath=QString::fromLocal8Bit(argv[i+1]);if(arg=="--project")root=QString::fromLocal8Bit(argv[i+1]);}
        for(int i=2;i<argc;++i){const auto arg=QString::fromLocal8Bit(argv[i]);if(arg=="annotate"||arg=="suggest"||arg=="ranges"||arg=="recover_sam")action=arg;}
        if(requestPath.isEmpty()||root.isEmpty())return 2;
        const auto gapRequest=read(requestPath);
        if(action=="ranges"){
            write(root+"/fixture-range-request.json",gapRequest);
            std::cout<<"{\"state\":\"complete\",\"message\":\"Fixture ranges complete\",\"result\":{\"ranges_ready\":0}}"<<std::endl;return 0;
        }
        if(action=="recover_sam"){
            write(root+"/fixture-fallback-request.json",gapRequest);
            std::cout<<"{\"state\":\"complete\",\"message\":\"Fixture fallback complete\",\"result\":{\"remaining\":1}}"<<std::endl;return 0;
        }
        if(action=="suggest"){
            auto current=gapRequest;int jobs=0;
            while(true){
            current["fixture_session"]=QDateTime::currentMSecsSinceEpoch();current["fixture_jobs"]=++jobs;
            write(root+"/fixture-suggestion-request.json",current);
            const auto path=root+"/pitches/"+current["pitch_id"].toString()+"/labels.json";auto labels=read(path);auto rows=labels["frames"].toArray();const auto index=current["frame_index"].toInt();auto row=rows[index].toObject();
            row["boxes"]=QJsonArray{QJsonArray{900.,400.,910.,410.}};row["source"]="frame_suggestion";row["flags"]=QJsonArray{"single_frame_box_check"};row["suggestion"]=QJsonObject{{"engine",gapRequest["suggestion_engine"]}};rows[index]=row;labels["frames"]=rows;write(path,labels);
            const QJsonObject event{{"request_id",current["suggestion_id"]},{"state","complete"},{"message","Fixture suggestion ready"},{"result",QJsonObject{{"found",true}}}};
            std::cout<<QJsonDocument(event).toJson(QJsonDocument::Compact).constData()<<std::endl;
            std::string line;if(!std::getline(std::cin,line))return 0;
            const auto command=QJsonDocument::fromJson(QByteArray::fromStdString(line)).object();
            if(command["command"]=="shutdown"){write(root+"/fixture-suggestion-stopped.json",current);return 0;}
            if(command["command"]!="suggest")return 2;
            current=read(command["request"].toString());
            }
        }
        if(action=="annotate"&&gapRequest["require_ranges"].toBool()){
            write(root+"/fixture-label-request.json",gapRequest);const auto folder=root+"/pitches/one";
            auto labels=read(folder+"/labels.json");auto pitch=read(folder+"/pitch.json");auto rows=labels["frames"].toArray(),frames=pitch["frames"].toArray();
            const int first=labels["first"].toInt(),last=labels["last"].toInt();
            for(int i=0;i<rows.size();++i){if(i>=first&&i<=last){auto row=rows[i].toObject();row["source"]="sam3";row["boxes"]=QJsonArray{QJsonArray{90.,40.,100.,50.}};rows[i]=row;}
                else if(gapRequest["discard_outside"].toBool()){auto frame=frames[i].toObject();frame["discarded"]=true;frames[i]=frame;}}
            labels["frames"]=rows;labels["prelabel"]=false;write(folder+"/labels.json",labels);
            if(gapRequest["discard_outside"].toBool()){pitch["retained_range"]=QJsonArray{first,last};pitch["frames"]=frames;write(folder+"/pitch.json",pitch);}
            std::cout<<"{\"state\":\"complete\",\"message\":\"Fixture labeling complete\",\"result\":{\"labeled_pitches\":1}}"<<std::endl;return 0;
        }
        if(gapRequest["recovery_mode"]=="range"){
            write(root+"/fixture-gap-request.json",gapRequest);
            if(QFileInfo::exists(root+"/fixture-test-fallback.json")){
                std::cout<<"{\"state\":\"complete\",\"message\":\"Fixture gap fill pending fallback\",\"result\":{\"remaining\":1}}"<<std::endl;return 0;
            }
            const auto path=root+"/pitches/"+gapRequest["pitch_id"].toString()+"/labels.json";auto labels=read(path);auto rows=labels["frames"].toArray();
            for(int i=labels["first"].toInt();i<=labels["last"].toInt();++i){auto row=rows[i].toObject();if(row["review"]!="pending"||!row["boxes"].toArray().isEmpty()||row["source"]=="manual")continue;
                row["boxes"]=QJsonArray{QJsonArray{900.,400.,910.,410.}};row["source"]="current_model";row["flags"]=QJsonArray{"recovered_box_check"};rows[i]=row;break;
            }
            labels["frames"]=rows;write(path,labels);
            std::cout<<"{\"state\":\"complete\",\"message\":\"Fixture gap fill complete\",\"result\":{\"recovered\":1}}"<<std::endl;return 0;
        }
        if(read(requestPath).contains("videos")) {
            const auto send=[](const QJsonObject& event){std::cout<<QJsonDocument(event).toJson(QJsonDocument::Compact).constData()<<std::endl;};
            const auto waitStage=[&](int stage){for(int i=0;i<1000;++i){if(read(root+"/fixture-progress.json")["stage"].toInt()>=stage)return true;QThread::msleep(5);}return false;};
            send({{"state","importing"},{"phase","checking"},{"message","Checking video 1 of 1: fixture.avi"},{"done",500},{"total",1000},{"bytes_read",1048576},{"bytes_total",2097152}});
            if(!waitStage(1))return 3;
            send({{"state","importing"},{"phase","frames"},{"message","Loading frames - video 1 of 1: fixture.avi"},{"done",0},{"total",100},{"remaining_seconds",QJsonValue::Null}});
            if(!waitStage(2))return 3;
            send({{"state","importing"},{"phase","frames"},{"message","Loading frames - video 1 of 1: fixture.avi"},{"done",25},{"total",100},{"remaining_seconds",15},{"frames_per_second",5.}});
            if(!waitStage(3))return 3;
            const auto terminal=read(root+"/fixture-progress.json")["terminal"].toString();
            send({{"state",terminal},{"message",terminal=="error"?"Import exceeds 200,000 sampled frames":terminal=="cancelled"?"Import cancelled":"Complete"}});
            return terminal=="complete"?0:terminal=="cancelled"?2:1;
        }
        write(root+"/fixture-initial-options.json",read(requestPath));
        for(int i=0;i<200;++i){const auto request=read(requestPath);if(request["speed"].toInt()==85){write(root+"/fixture-live-options.json",request);std::cout<<"{\"state\":\"complete\",\"message\":\"Fixture complete\"}"<<std::endl;return 0;}QThread::msleep(10);}
        return 3;
    }
    qputenv("QT_QPA_PLATFORM","offscreen");
    QApplication app(argc,argv);app.setStyle("Fusion");
#ifdef Q_OS_WIN
    QFontDatabase::addApplicationFont(QDir(qEnvironmentVariable("WINDIR")).filePath("Fonts/segoeui.ttf"));app.setFont(QFont("Segoe UI",9));
#endif
    if(argc>2){QFile theme(QString::fromLocal8Bit(argv[2]));if(theme.open(QIODevice::ReadOnly))app.setStyleSheet(QString::fromUtf8(theme.readAll()));}
    QTemporaryDir temporary;check(temporary.isValid(),"Temporary directory");
    AnnotationCanvas canvas;canvas.resize(800,500);canvas.show();QApplication::processEvents();
    QImage image(400,200,QImage::Format_RGB32);image.fill(Qt::black);canvas.setFrame(image,{});
    int changed=0;canvas.onChanged=[&]{++changed;};
    // Image fits at (0,50) in the 800x500 viewport, so UI coordinates must
    // invert both the scale and letterbox offset before storing source boxes.
    drag(canvas,{100,100},{300,250});
    auto box=canvas.boxes().first().toArray();check(box==QJsonArray{50.,25.,150.,100.},"Draw converts viewport coordinates to original image pixels");
    drag(canvas,{200,175},{240,195});box=canvas.boxes().first().toArray();
    check(box==QJsonArray{70.,35.,170.,110.},"Move preserves size in original coordinates");
    drag(canvas,{340,270},{400,300});box=canvas.boxes().first().toArray();
    check(box==QJsonArray{70.,35.,200.,125.},"Corner drag resizes a selected box");
    canvas.undo();check(canvas.boxes().first().toArray()==QJsonArray{70.,35.,170.,110.},"Undo restores prior box");
    mouse(canvas,QEvent::MouseButtonPress,{220,170},Qt::LeftButton,Qt::LeftButton);mouse(canvas,QEvent::MouseButtonRelease,{220,170},Qt::LeftButton,Qt::NoButton);canvas.removeSelected();
    check(canvas.boxes().isEmpty(),"Selected box is removable");canvas.undo();check(canvas.boxes().size()==1,"Deletion can be undone");check(changed>=6,"Edits notify review state owner");
    QImage full(1920,1072,QImage::Format_RGB32);full.fill(Qt::black);canvas.setFrame(full,{});canvas.setZoomPercent(100);
    check(std::abs(canvas.zoomPercent()-100)<.01,"100 percent means source pixels at native device resolution");
    check(canvas.viewDescription().contains("1920 x 1072"),"Actual source resolution is shown without inventing 1080 rows");
    const auto dpr=canvas.devicePixelRatioF();
    drag(canvas,{350,200},{450,300});box=canvas.boxes().first().toArray();
    check(std::abs(box[0].toDouble()-(960-50*dpr))<.01 && std::abs(box[1].toDouble()-(536-50*dpr))<.01,"Drawing while zoomed keeps original image coordinates");
    const auto beforePan=canvas.boxes();
    mouse(canvas,QEvent::MouseButtonPress,{400,250},Qt::MiddleButton,Qt::MiddleButton);
    mouse(canvas,QEvent::MouseMove,{500,300},Qt::NoButton,Qt::MiddleButton);
    mouse(canvas,QEvent::MouseButtonRelease,{500,300},Qt::MiddleButton,Qt::NoButton);
    check(canvas.boxes()==beforePan,"Panning never changes annotation boxes");
    canvas.fitToView();check(canvas.boxes()==beforePan,"Fit changes the view without changing source boxes");
    canvas.setIgnoreTopRight(true);check(canvas.ignoresTopRight()&&canvas.boxes()==beforePan,"The ignore-area overlay never modifies annotation boxes");
    AnnotationCanvas regionCanvas;regionCanvas.resize(800,500);regionCanvas.show();regionCanvas.setFrame(image,QJsonArray{QJsonArray{50.,25.,150.,100.}});QApplication::processEvents();
    regionCanvas.setIgnoreTopRight(true);regionCanvas.setIgnoreRegion({.5,.1,.4,.4});regionCanvas.setEditingIgnoreArea(true);
    const auto labelsBeforeRegion=regionCanvas.boxes();int regionChanges=0,labelChanges=0;regionCanvas.onIgnoreRegionChanged=[&]{++regionChanges;};regionCanvas.onChanged=[&]{++labelChanges;};
    drag(regionCanvas,{560,170},{480,210});check(regionCanvas.ignoredImageRect()==QRectF(160,40,160,80),"Dragging an ignore box moves it in original-image coordinates");
    drag(regionCanvas,{640,290},{720,350});check(regionCanvas.ignoredImageRect()==QRectF(160,40,200,110),"Ignore box corners resize independently");
    drag(regionCanvas,{320,240},{280,240});check(regionCanvas.ignoredImageRect()==QRectF(140,40,220,110),"Ignore box edges resize without moving the other edges");
    drag(regionCanvas,{40,90},{180,150});check(regionCanvas.ignoredImageRect()==QRectF(20,20,70,30),"Dragging outside the ignore box draws a replacement");
    drag(regionCanvas,{110,120},{780,490});check(regionCanvas.ignoredImageRect()==QRectF(330,170,70,30),"Moving the ignore box clamps it inside the image");
    const auto committedRegion=regionCanvas.ignoreRegion();
    mouse(regionCanvas,QEvent::MouseButtonPress,{730,420},Qt::LeftButton,Qt::LeftButton);mouse(regionCanvas,QEvent::MouseMove,{500,300},Qt::NoButton,Qt::LeftButton);
    QKeyEvent escape(QEvent::KeyPress,Qt::Key_Escape,Qt::NoModifier);QApplication::sendEvent(&regionCanvas,&escape);
    check(regionCanvas.ignoreRegion()==committedRegion&&!regionCanvas.editingIgnoreArea(),"Escape cancels an unfinished drag and exits ignore-area editing");
    check(regionChanges==5&&labelChanges==0&&regionCanvas.boxes()==labelsBeforeRegion,"Ignore-area gestures never change labels or their approval callback");
    check(!regionCanvas.setIgnoreRegion({-.1,0,.4,.4})&&!regionCanvas.setIgnoreRegion({0,0,0,.4}),"Invalid or empty ignore regions are rejected");
    regionCanvas.setFrame(full,labelsBeforeRegion);regionCanvas.setIgnoreRegion({.45,.45,.1,.1});regionCanvas.setZoomPercent(100);regionCanvas.setEditingIgnoreArea(true);
    mouse(regionCanvas,QEvent::MouseButtonPress,{400,250},Qt::MiddleButton,Qt::MiddleButton);mouse(regionCanvas,QEvent::MouseMove,{500,300},Qt::NoButton,Qt::MiddleButton);mouse(regionCanvas,QEvent::MouseButtonRelease,{500,300},Qt::MiddleButton,Qt::NoButton);
    const auto regionDpr=regionCanvas.devicePixelRatioF();const QPointF regionCenter(400+std::min(100.,(1920/regionDpr-800)/2),250+std::min(50.,(1072/regionDpr-500)/2));
    drag(regionCanvas,regionCenter,regionCenter+QPointF(20,10));
    check(std::abs(regionCanvas.ignoreRegion().x()-(.45+20*regionDpr/1920))<1e-10&&std::abs(regionCanvas.ignoreRegion().y()-(.45+10*regionDpr/1072))<1e-10,"Ignore-area movement accounts for native zoom, panning and device pixel ratio");
    QKeyEvent removeKey(QEvent::KeyPress,Qt::Key_Delete,Qt::NoModifier);QApplication::sendEvent(&regionCanvas,&removeKey);regionCanvas.undo();check(regionCanvas.boxes()==labelsBeforeRegion,"Label deletion and undo are blocked in ignore-area mode");
    regionCanvas.setIgnoreTopRight(false);check(!regionCanvas.editingIgnoreArea(),"Disabling the mask exits its edit mode");
    regionCanvas.setFrame(image,labelsBeforeRegion);regionCanvas.fitToView();regionCanvas.setDetectionWindow(true);regionCanvas.setDetectionRegion({.5,.1,.4,.4});regionCanvas.setEditingDetectionArea(true);
    int detectionChanges=0;regionCanvas.onDetectionRegionChanged=[&]{++detectionChanges;};
    drag(regionCanvas,{560,170},{480,210});check(regionCanvas.detectionImageRect()==QRectF(160,40,160,80),"Detection-window drag maps to source pixels");
    drag(regionCanvas,{640,290},{720,350});check(regionCanvas.detectionImageRect()==QRectF(160,40,200,110),"Detection-window corners resize");
    drag(regionCanvas,{40,90},{180,150});check(regionCanvas.detectionImageRect()==QRectF(20,20,70,30),"Drawing outside replaces the detection window");
    const auto detectionBefore=regionCanvas.detectionRegion();
    mouse(regionCanvas,QEvent::MouseButtonPress,{110,120},Qt::LeftButton,Qt::LeftButton);mouse(regionCanvas,QEvent::MouseMove,{250,250},Qt::NoButton,Qt::LeftButton);
    QApplication::sendEvent(&regionCanvas,&escape);check(regionCanvas.detectionRegion()==detectionBefore&&!regionCanvas.editingArea(),"Escape restores an unfinished detection-window drag");
    regionCanvas.setDetectionRegion({0,0,1,1});regionCanvas.setEditingDetectionArea(true);
    QMouseEvent startCrop(QEvent::MouseButtonPress,QPointF(100,100),regionCanvas.mapToGlobal(QPoint(100,100)),Qt::LeftButton,Qt::LeftButton,Qt::ShiftModifier);QApplication::sendEvent(&regionCanvas,&startCrop);
    mouse(regionCanvas,QEvent::MouseMove,{300,250},Qt::NoButton,Qt::LeftButton);mouse(regionCanvas,QEvent::MouseButtonRelease,{300,250},Qt::LeftButton,Qt::NoButton);
    check(regionCanvas.detectionImageRect()==QRectF(50,25,100,75),"Shift-drag replaces a full-frame detection window");
    QApplication::sendEvent(&regionCanvas,&removeKey);regionCanvas.undo();check(regionCanvas.boxes()==labelsBeforeRegion&&labelChanges==0&&detectionChanges==4,"Detection-window edits never change labels or approvals");
    regionCanvas.setIgnoreTopRight(true);regionCanvas.setEditingIgnoreArea(true);check(!regionCanvas.editingDetectionArea()&&regionCanvas.editingIgnoreArea(),"Rectangle editing modes are mutually exclusive");
    regionCanvas.setEditingDetectionArea(true);regionCanvas.setDetectionWindow(false);check(!regionCanvas.editingArea(),"Disabling detection window exits its edit mode");
    const auto root=temporary.path()+"/project";QDir().mkpath(root+"/frames");QDir().mkpath(root+"/annotations");
    image.save(root+"/frames/frame.jpg");
    const QJsonObject frame{{"id","frame"},{"video_id","video"},{"width",400},{"height",200},{"time_seconds",1.},{"image","frames/frame.jpg"},{"annotation","annotations/frame.json"}};
    write(root+"/project.json",{{"schema","apollo.annotation-project/1"},{"classes",QJsonArray{"enemy"}},{"videos",QJsonArray{QJsonObject{{"id","video"},{"match",QString(180,'A')},{"split","train"},{"path","clip.mp4"}}}},{"frames",QJsonArray{frame}}});
    write(root+"/annotations/frame.json",{{"review","pending"},{"boxes",QJsonArray{QJsonArray{50.,25.,150.,100.}}}});
    DatasetStudio studio(temporary.path());studio.resize(1000,750);studio.show();QApplication::processEvents();
    check(!studio.updateBlocked()&&studio.saveForUpdate(),"Idle studio can save before an application update");
    check(studio.openProject(root),"Project opens in the embedded studio");QApplication::processEvents();
    auto* rows=studio.findChild<QListWidget*>("annotationFrames");check(rows->item(0)->text().contains("SAM not run"),"Unprocessed frames cannot be mistaken for zero SAM detections");
    check(studio.findChild<QPushButton*>("annotationRun")->text().contains("SAM 3"),"The processing action names SAM explicitly");
    auto* workflow=studio.findChild<QTabWidget*>("annotationWorkflow");check(workflow&&workflow->count()==7,"Annotation, training, model history and pitch batches have separate stages");
    check(workflow->currentIndex()==1,"Unprocessed imports open at the labeling step");
    workflow->setCurrentIndex(5);QApplication::processEvents();
    check(studio.findChild<QLabel*>("annotationProject")->isHidden(),"Model history never displays an unrelated annotation project as its training dataset");
    check(studio.findChild<QPushButton*>("annotationNew")->parentWidget()->isHidden(),"Model browsing does not ask users to create an annotation project");
    workflow->setCurrentIndex(1);QApplication::processEvents();
    auto* exportButton=studio.findChild<QPushButton*>("annotationExport");check(!exportButton->isEnabled(),"Export waits for approved frames");
    auto* confidence=studio.findChild<QDoubleSpinBox*>("annotationConfidence");check(confidence->value()==35,"Saved fractional confidence is displayed as a percentage");
    confidence->setFocus();QWheelEvent wheel(QPointF(5,5),confidence->mapToGlobal(QPoint(5,5)),{},QPoint(0,120),Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);
    QApplication::sendEvent(confidence,&wheel);check(confidence->value()==35,"Scrolling over even a focused confidence field does not change it");
    confidence->setValue(45);
    auto* highestOnly=studio.findChild<QCheckBox*>("annotationHighestConfidenceOnly");
    check(highestOnly&&!highestOnly->isChecked(),"Existing multi-object annotation workflows keep their default");
    highestOnly->setChecked(true);
    auto* interval=studio.findChild<QDoubleSpinBox*>("annotationInterval");
    auto* everyFrame=studio.findChild<QCheckBox*>("annotationEveryFrame");
    check(interval&&everyFrame&&!everyFrame->isChecked(),"Existing projects keep interval sampling by default");
    interval->setValue(.01);QApplication::sendEvent(interval,&wheel);check(interval->value()==.01,"Ten millisecond sampling is accepted and wheel scrolling cannot change it");
    everyFrame->setChecked(true);check(!interval->isEnabled(),"Every-frame sampling disables the unused interval");
    everyFrame->setChecked(false);check(interval->isEnabled()&&interval->value()==.01,"Returning to interval sampling preserves the chosen interval");
    everyFrame->setChecked(true);
    auto* speed=studio.findChild<QSlider*>("annotationSpeed");check(speed&&speed->value()==100,"SAM defaults to fastest with no artificial wait");
    QApplication::sendEvent(speed,&wheel);check(speed->value()==100,"Wheel scrolling cannot alter processing speed");
    speed->setValue(50);check(studio.findChild<QLabel*>("annotationSpeedInfo")->text().contains("750 ms"),"The speed control describes its actual pacing instead of promising GPU utilization");
    auto* downtime=studio.findChild<QCheckBox*>("annotationSkipDowntime");
    auto* detectedCount=studio.findChild<QSpinBox*>("annotationDowntimeDetected");
    auto* emptyCount=studio.findChild<QSpinBox*>("annotationDowntimeEmpty");
    auto* skipCount=studio.findChild<QSpinBox*>("annotationDowntimeSkip");
    check(downtime&&!downtime->isChecked()&&detectedCount->value()==30&&emptyCount->value()==10&&skipCount->value()==300,"Downtime skipping is optional with the requested 30/10/300 defaults");
    downtime->setChecked(true);detectedCount->setValue(31);emptyCount->setValue(11);skipCount->setValue(301);
    for(auto* value:{detectedCount,emptyCount,skipCount})QApplication::sendEvent(value,&wheel);
    check(detectedCount->value()==31&&emptyCount->value()==11&&skipCount->value()==301,"Wheel scrolling does not change downtime thresholds");
    workflow->setCurrentIndex(2);QApplication::processEvents();
    check(rows->isHidden(),"The frame list starts collapsed to give the image more space");
    check(!studio.findChild<QPushButton*>("annotationDelete")->isEnabled(),"Remove box waits for a selected box");
    check(!studio.findChild<QPushButton*>("annotationNext")->isEnabled(),"Next is disabled on the last frame");
    auto* approve=studio.findChild<QPushButton*>("annotationApprove");check(approve&&approve->isEnabled(),"Actual frame can be approved");approve->click();
    check(read(root+"/annotations/frame.json")["review"]=="approved","Approval is written durably");
    check(exportButton->isEnabled(),"Approving a frame makes export available");
    check(studio.findChild<QLabel*>("annotationExportSummary")->text().startsWith("1 approved"),"Export shows the approved frame count");
    auto* editor=static_cast<AnnotationCanvas*>(studio.findChild<QWidget*>("annotationCanvas"));editor->setFocus();
    studio.findChild<QPushButton*>("annotationEditIgnore")->click();check(editor->editingIgnoreArea()&&!approve->isEnabled(),"Adjust ignore area enters a dedicated mode and locks review decisions");
    editor->setIgnoreRegion({.1,.2,.3,.5});editor->onIgnoreRegionChanged();
    studio.findChild<QPushButton*>("annotationEditIgnore")->click();check(!editor->editingIgnoreArea()&&approve->isEnabled(),"Done adjusting restores label review");
    check(read(root+"/annotations/frame.json")["review"]=="approved","Saving a new ignore rectangle preserves approval");
    auto* ignore=studio.findChild<QCheckBox*>("annotationIgnoreTopRight");check(ignore&&ignore->isChecked()&&editor->ignoresTopRight(),"The requested kill-feed exclusion is on and visible by default");
    ignore->setChecked(false);check(!editor->ignoresTopRight()&&read(root+"/annotations/frame.json")["review"]=="approved","Toggling the SAM region preserves approved annotations");
    auto* detectionWindow=studio.findChild<QCheckBox*>("annotationDetectionWindow");check(detectionWindow&&!detectionWindow->isChecked(),"Detection window defaults off for existing datasets");
    studio.findChild<QPushButton*>("annotationAdjustDetection")->click();
    check(editor->editingDetectionArea()&&detectionWindow->isChecked()&&!approve->isEnabled(),"Adjust detection opens Review and protects labels");
    editor->setDetectionRegion({.2,.1,.5,.8});editor->onDetectionRegionChanged();
    studio.findChild<QPushButton*>("annotationEditDetection")->click();
    check(!editor->editingArea()&&approve->isEnabled()&&read(root+"/annotations/frame.json")["review"]=="approved","Finishing detection-window editing preserves approved annotations");
    const QJsonArray savedDetection{.2,.1,.7,.9};
    check(read(root+"/detection-window.json")["region"].toArray()==savedDetection,"Detection window is saved with its dataset");
    // Replacing the editor's image is only a fixture setup; real edits trigger
    // onChanged and must revoke approval before export or navigation.
    editor->setFrame(image,{});editor->onChanged();
    check(!exportButton->isEnabled(),"Editing the only approved frame immediately disables export");
    studio.stopForClose();
    QSettings savedSettings(temporary.path()+"/annotation.ini",QSettings::IniFormat);check(std::abs(savedSettings.value("confidence").toDouble()-.45)<.00001,"Percentage confidence persists using the existing fractional format");
    check(savedSettings.value("highestConfidenceOnly").toBool(),"Highest-confidence selection persists");
    check(savedSettings.value("everyFrame").toBool()&&savedSettings.value("interval").toDouble()==.01,"Sampling mode and ten millisecond interval persist independently");
    check(savedSettings.value("speed").toInt()==50&&!savedSettings.value("ignoreTopRight").toBool(),"Annotation speed and ignore-area choices persist");
    check(savedSettings.value("skipDowntime").toBool()&&savedSettings.value("downtimeSkip").toInt()==301,"Downtime choices persist without modifying prediction confidence");
    const auto savedRegion=QJsonDocument::fromJson(savedSettings.value("ignoreRegion").toString().toUtf8()).array();check(savedRegion==QJsonArray{.1,.2,.4,.7},"The ignore rectangle persists as normalized image boundaries");
    {
        DatasetStudio reopened(temporary.path());
        check(reopened.findChild<QCheckBox*>("annotationHighestConfidenceOnly")->isChecked(),"Highest-confidence selection restores on reopen");
        auto* restored=static_cast<AnnotationCanvas*>(reopened.findChild<QWidget*>("annotationCanvas"));
        check(restored->ignoreRegion()==QRectF(QPointF(.1,.2),QPointF(.4,.7)),"The adjusted rectangle survives reopening Dataset Studio");
        check(reopened.findChild<QListWidget*>("annotationFrames")->count()==0,"Startup must not scan the last dataset before Apollo can show its window");
        auto* resume=reopened.findChild<QPushButton*>("annotationResumeProject");
        check(resume&&resume->isEnabled()&&resume->text().contains("project"),"The saved dataset remains available through Continue last dataset");
        check(QSettings(temporary.path()+"/annotation.ini",QSettings::IniFormat).value("project").toString()==root,"Deferring startup preserves the saved project path");
        resume->click();
        check(restored->detectionWindowEnabled()&&restored->detectionRegion()==QRectF(QPointF(.2,.1),QPointF(.7,.9)),"Reopening restores this dataset's detection window");
        check(reopened.findChild<QListWidget*>("annotationFrames")->count()==1&&resume->isHidden(),"Continue loads the existing annotations on demand");
    }
    const auto saved=read(root+"/annotations/frame.json");check(saved["review"]=="pending"&&saved["boxes"].toArray().isEmpty(),"Editing an approved frame revokes approval and saves on close");
    check(!studio.openProject(temporary.path()),"Non-project folders are rejected");
    // Ensure the speed slider stays editable while all prediction settings are
    // locked, and that a change reaches a running process through atomic JSON.
    auto* python=studio.findChild<QLineEdit*>("annotationPython");const auto originalPython=python->text();python->setText(QCoreApplication::applicationFilePath());
    workflow->setCurrentIndex(1);studio.findChild<QPushButton*>("annotationRun")->click();
    check(studio.busy()&&speed->isEnabled()&&!ignore->isEnabled()&&!confidence->isEnabled(),"Running SAM permits speed changes while locking prediction options");
    check(studio.updateBlocked()&&!studio.saveForUpdate(),"Application updates cannot stop a running annotation worker");
    check(!highestOnly->isEnabled(),"Box selection stays fixed for a running annotation job");
    check(!detectionWindow->isEnabled()&&!studio.findChild<QPushButton*>("annotationAdjustDetection")->isEnabled(),"Detection crop cannot change during inference");
    check(!downtime->isEnabled()&&!skipCount->isEnabled(),"A run uses a fixed downtime rule");
    QElapsedTimer wait;wait.start();while(!QFile::exists(root+"/fixture-initial-options.json")&&wait.elapsed()<4000){QApplication::processEvents();QThread::msleep(5);}
    check(QFile::exists(root+"/fixture-initial-options.json"),"Fixture worker received the initial request");
    check(read(root+"/fixture-initial-options.json")["speed"].toInt()==50,"Initial request contains the selected speed");
    check(read(root+"/fixture-initial-options.json")["highest_confidence_only"].toBool(),"The SAM request receives the highest-confidence selection");
    check(read(root+"/fixture-initial-options.json")["detection_region"].toArray()==savedDetection,"Worker receives the selected crop in normalized coordinates");
    const QJsonObject expectedDowntime{{"enabled",true},{"detected_frames",31},{"empty_frames",11},{"skip_frames",301}};
    check(read(root+"/fixture-initial-options.json")["downtime"].toObject()==expectedDowntime,"The worker receives all selected downtime settings");
    speed->setValue(85);wait.restart();while(studio.busy()&&wait.elapsed()<4000){QApplication::processEvents();QThread::msleep(5);}
    check(!studio.busy(),"Fixture worker received the live speed and exited normally");
    const auto live=read(root+"/fixture-live-options.json");check(live["speed"].toInt()==85&&!live["ignore_top_right"].toBool()&&std::abs(live["threshold"].toDouble()-.45)<.00001&&live["ignore_region"].toArray()==savedRegion,"Live speed replacement preserves the adjusted rectangle and prediction settings");
    check(live["downtime"].toObject()==expectedDowntime,"Live speed changes preserve the downtime rule");
    check(live["highest_confidence_only"].toBool(),"Live speed changes preserve highest-confidence selection");
    check(live["detection_region"].toArray()==savedDetection,"Live pacing changes preserve the crop");
    python->setText(originalPython);
    studio.resize(500,820);QApplication::processEvents();
    const auto snapshot=argc>1?QString::fromLocal8Bit(argv[1]):QString{};
    for(int tab=0;tab<5;++tab){
        workflow->setCurrentIndex(tab);QApplication::processEvents();
        const auto page=workflow->currentWidget();
        for(auto* action:page->findChildren<QPushButton*>())if(action->isVisible()){
            const auto bounds=QRect(action->mapTo(&studio,QPoint()),action->size());
            check(bounds.left()>=0&&bounds.right()<studio.width(),"Actions fit the narrow dock without horizontal clipping");
        }
        if(!snapshot.isEmpty())studio.grab().save(snapshot+QString("-tab%1.png").arg(tab));
    }
    workflow->setCurrentIndex(2);QApplication::processEvents();check(editor->width()>400,"Review canvas uses the available width at a 500px dock size");
    const auto protectedAnnotation=read(root+"/annotations/frame.json");
    QTimer::singleShot(0,&studio,[&]{
        auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());check(dialog,"New dataset opens a folder naming dialog");
        auto* name=dialog->findChild<QLineEdit*>("annotationFolderName");auto* parent=dialog->findChild<QLineEdit*>("annotationFolderParent");auto* accept=dialog->findChild<QPushButton*>("annotationFolderAccept");
        parent->setText(temporary.path());name->setText("project");check(!accept->isEnabled(),"New dataset refuses to replace an existing folder");
        name->setText("../outside");check(!accept->isEnabled(),"Dataset names cannot escape the selected parent");
        name->setText("Fresh dataset");check(accept->isEnabled(),"A new dataset name can be created");accept->click();
    });
    studio.findChild<QPushButton*>("annotationNew")->click();
    check(read(temporary.path()+"/Fresh dataset/project.json")["frames"].toArray().isEmpty(),"New dataset creates a valid empty project");
    check(workflow->currentIndex()==0&&!exportButton->isEnabled(),"A new dataset starts at Add videos with no export available");
    check(!detectionWindow->isChecked()&&!editor->detectionWindowEnabled(),"Another dataset does not inherit an unrelated crop");
    check(read(root+"/annotations/frame.json")==protectedAnnotation,"Creating a dataset preserves the prior project's annotations");
    auto automatic=protectedAnnotation;automatic["review"]="skipped";automatic["edited"]=false;automatic.remove("generated_at");automatic["auto_skip"]=QJsonObject{{"reason","pitch_downtime"}};
    write(root+"/annotations/frame.json",automatic);check(studio.openProject(root),"A project with automatic exclusions opens");
    check(rows->item(0)->text().contains("Auto-skipped: downtime")&&studio.findChild<QLabel*>("annotationFrame")->text().contains("not analyzed by SAM"),"Automatic skips cannot be confused with empty SAM detections");
    approve->click();check(!read(root+"/annotations/frame.json").contains("auto_skip"),"Manual review replaces automatic exclusion state");
    // Batch review preserves labels and previous approval states for undo, and
    // never spills into another clip or overwrites subsequent edits.
    const auto batchRoot=temporary.path()+"/batch-project";
    QDir().mkpath(batchRoot+"/frames");QDir().mkpath(batchRoot+"/annotations");image.save(batchRoot+"/frames/image.png");
    QJsonArray batchFrames;QList<QJsonObject> originals;
    for(int i=0;i<9;++i){
        const QString id=QString("batch%1").arg(i);
        batchFrames.append(QJsonObject{{"id",id},{"video_id",i<6?"clip1":"clip2"},{"time_seconds",(i<6?i:i-6)*.25},
            {"width",400},{"height",200},{"image","frames/image.png"},{"annotation","annotations/"+id+".json"}});
        const QJsonObject annotation{{"review",i%3==0?"approved":i%3==1?"pending":"skipped"},
            {"boxes",QJsonArray{QJsonArray{50.,25.,150.,100.}}},{"generated_at","fixture"},{"scores",QJsonArray{.8}},{"edited",false}};
        originals.append(annotation);write(batchRoot+"/annotations/"+id+".json",annotation);
    }
    write(batchRoot+"/project.json",{{"schema","apollo.annotation-project/1"},{"classes",QJsonArray{"enemy"}},
        {"videos",QJsonArray{QJsonObject{{"id","clip1"},{"match","first"},{"interval",.25}},QJsonObject{{"id","clip2"},{"match","second"},{"interval",.25}}}},{"frames",batchFrames}});
    const auto batchSettings=temporary.path()+"/batch-settings";QDir().mkpath(batchSettings);
    {
        DatasetStudio batch(batchSettings);check(batch.openProject(batchRoot),"Batch review fixture opens");
        auto* list=batch.findChild<QListWidget*>("annotationFrames");auto* slider=batch.findChild<QSlider*>("annotationBatchCount");
        int reviewResets=0;QObject::connect(list->model(),&QAbstractItemModel::modelReset,&batch,[&]{++reviewResets;});
        auto* number=batch.findChild<QSpinBox*>("annotationBatchNumber");auto* skipBatch=batch.findChild<QPushButton*>("annotationBatchSkip");
        auto* undoBatch=batch.findChild<QPushButton*>("annotationUndoBatch");auto* hint=batch.findChild<QLabel*>("annotationBatchInfo");
        check(slider&&number&&skipBatch&&undoBatch&&slider->value()==20,"Batch controls default to 20 frames");
        check(!undoBatch->isEnabled(),"Batch undo starts unavailable");list->setCurrentRow(1);slider->setValue(3);
        check(number->value()==3&&skipBatch->text()=="Exclude 3 && next","Slider and button show the exact batch count");
        check(hint->text().contains("0.8 s"),"Batch duration uses source timestamps");
        QWheelEvent batchWheel(QPointF(5,5),slider->mapToGlobal(QPoint(5,5)),{},QPoint(0,120),Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);
        QApplication::sendEvent(slider,&batchWheel);QApplication::sendEvent(number,&batchWheel);
        check(slider->value()==3&&number->value()==3,"Scrolling cannot accidentally change batch size");
        skipBatch->click();check(list->currentRow()==4,"Batch advances past exactly three frames including the current frame");
        check(reviewResets==0,"Batch exclusion updates affected rows without rebuilding the dataset");
        check(batch.findChild<QLabel*>("annotationExportSummary")->text().contains("2 approved")&&batch.findChild<QLabel*>("annotationExportSummary")->text().contains("5 excluded"),"Incremental totals include every changed batch row");
        for(int i=1;i<=3;++i){const auto actual=read(batchRoot+QString("/annotations/batch%1.json").arg(i));check(actual["review"]=="skipped"&&actual["boxes"]==originals[i]["boxes"]&&actual["scores"]==originals[i]["scores"],"Batch preserves boxes and SAM scores");}
        check(read(batchRoot+"/annotations/batch0.json")==originals[0]&&read(batchRoot+"/annotations/batch4.json")==originals[4],"Frames outside the batch are untouched");
        undoBatch->click();check(list->currentRow()==1&&!undoBatch->isEnabled(),"Undo returns to batch start and consumes history");
        check(reviewResets==0&&batch.findChild<QLabel*>("annotationExportSummary")->text().contains("3 approved")&&batch.findChild<QLabel*>("annotationExportSummary")->text().contains("3 excluded"),"Undo restores totals without rereading the full dataset");
        for(int i=1;i<=3;++i)check(read(batchRoot+QString("/annotations/batch%1.json").arg(i))==originals[i],"Undo restores full annotations and mixed review states");
        list->setCurrentRow(4);number->setValue(20);
        check(slider->value()==20&&skipBatch->text()=="Exclude 2 && next","Displayed count clamps at the end of the current clip");
        skipBatch->click();check(list->currentRow()==6&&read(batchRoot+"/annotations/batch6.json")==originals[6],"Batch advances to but does not exclude the next clip");undoBatch->click();
        list->setCurrentRow(8);skipBatch->click();check(list->currentRow()==8&&read(batchRoot+"/annotations/batch8.json")["review"]=="skipped","Last-frame batches stay in bounds");undoBatch->click();
        list->setCurrentRow(1);number->setValue(2);
        auto* batchCanvas=static_cast<AnnotationCanvas*>(batch.findChild<QWidget*>("annotationCanvas"));
        const QJsonArray editedBoxes{QJsonArray{15.,20.,60.,70.}};batchCanvas->setFrame(image,editedBoxes);batchCanvas->onChanged();
        skipBatch->click();undoBatch->click();const auto edited=read(batchRoot+"/annotations/batch1.json");
        check(edited["review"]=="pending"&&edited["boxes"]==editedBoxes,"Unsaved edits survive exclusion and undo");
        number->setValue(3);write(batchRoot+"/annotations/batch2.json",{{"review","pending"}});
        skipBatch->click();check(list->currentRow()==1&&read(batchRoot+"/annotations/batch1.json")==edited&&read(batchRoot+"/annotations/batch3.json")==originals[3],"Invalid annotations abort before changing review states");
        write(batchRoot+"/annotations/batch2.json",originals[2]);list->setCurrentRow(0);skipBatch->click();
        auto external=read(batchRoot+"/annotations/batch1.json");external["review"]="approved";write(batchRoot+"/annotations/batch1.json",external);
        undoBatch->click();check(read(batchRoot+"/annotations/batch1.json")==external&&read(batchRoot+"/annotations/batch0.json")["review"]=="skipped","Undo refuses to overwrite newer edits");
        list->setCurrentRow(6);batch.findChild<QPushButton*>("annotationSkip")->click();
        check(list->currentRow()==7&&read(batchRoot+"/annotations/batch7.json")==originals[7],"Original Exclude and next still changes just one frame");
        check(reviewResets==0,"Single-frame exclusion preserves the loaded frame list");
        auto* approveNext=batch.findChild<QPushButton*>("annotationApprove");
        approveNext->click();check(list->currentRow()==8&&read(batchRoot+"/annotations/batch7.json")["review"]=="approved"&&reviewResets==0,"Approval commits before advancing without rebuilding the list");
        // Unrelated metadata can be unavailable without blocking this frame's
        // approval. A full refresh would lose its cached status/count here.
        const auto unrelatedPath=batchRoot+"/annotations/batch7.json";
        check(QFile::rename(unrelatedPath,unrelatedPath+".held"),"Temporarily hold an unrelated fixture annotation");
        approveNext->click();check(list->currentRow()==8&&list->item(8)->text().contains("Approved")&&list->item(7)->text().contains("Approved")&&reviewResets==0,"Last-frame approval updates its status without reopening unrelated annotations");
        check(QFile::rename(unrelatedPath+".held",unrelatedPath),"Restore unrelated fixture annotation");
        list->setCurrentRow(5);
        const auto failedPath=batchRoot+"/annotations/batch5.json";const auto priorSummary=batch.findChild<QLabel*>("annotationSummary")->text();
        check(QFile::rename(failedPath,failedPath+".held")&&QDir().mkdir(failedPath),"Create a fixture-only annotation write failure");
        approveNext->click();check(list->currentRow()==5&&batch.findChild<QLabel*>("annotationSummary")->text()==priorSummary,"Failed approval does not advance or count an unsaved approval");
        check(QDir().rmdir(failedPath)&&QFile::rename(failedPath+".held",failedPath),"Restore writable fixture annotation");
        slider->setValue(42);batch.stopForClose();
    }
    {DatasetStudio batch(batchSettings);check(batch.findChild<QSlider*>("annotationBatchCount")->value()==42,"Batch size persists across reopening");check(!batch.findChild<QPushButton*>("annotationUndoBatch")->isEnabled(),"Undo history cannot affect another session");batch.findChild<QPushButton*>("annotationResumeProject")->click();check(batch.findChild<QListWidget*>("annotationFrames")->currentRow()==5,"Continuing returns to the saved review position in this project");}
    // Filters operate on cached review metadata and never review hidden frames.
    const auto filterRoot=temporary.path()+"/filter-project";QDir().mkpath(filterRoot+"/frames");QDir().mkpath(filterRoot+"/annotations");image.save(filterRoot+"/frames/frame.png");
    QJsonArray filterFrames;QList<QJsonObject> filterOriginals;
    const QList<int> boxCounts{2,0,2,1,2,0,0,3,2};
    for(int i=0;i<boxCounts.size();++i){
        const auto id=QString("filter%1").arg(i);QJsonArray boxes;
        for(int j=0;j<boxCounts[i];++j)boxes.append(QJsonArray{10.+30*j,10.,25.+30*j,25.});
        QJsonObject item{{"boxes",boxes},{"review",i==2?"approved":i==5||i==7?"skipped":"pending"}};
        if(i!=5&&i!=6)item["generated_at"]="fixture";
        if(i==5)item["auto_skip"]=QJsonObject{{"reason","pitch_downtime"}};
        filterOriginals.append(item);write(filterRoot+"/annotations/"+id+".json",item);
        filterFrames.append(QJsonObject{{"id",id},{"video_id",i<8?"clip1":"clip2"},{"width",400},{"height",200},
            {"time_seconds",i*.25},{"image","frames/frame.png"},{"annotation","annotations/"+id+".json"}});
    }
    write(filterRoot+"/project.json",{{"schema","apollo.annotation-project/1"},{"classes",QJsonArray{"enemy"}},
        {"videos",QJsonArray{QJsonObject{{"id","clip1"},{"interval",.25}},QJsonObject{{"id","clip2"},{"interval",.25}}}},{"frames",filterFrames}});
    const auto filterSettings=temporary.path()+"/filter-settings";QDir().mkpath(filterSettings);
    {
        DatasetStudio filtered(filterSettings);filtered.resize(500,820);filtered.show();check(filtered.openProject(filterRoot),"Review filter fixture opens");
        auto* list=filtered.findChild<QListWidget*>("annotationFrames");auto* boxes=filtered.findChild<QComboBox*>("annotationBoxFilter");auto* state=filtered.findChild<QComboBox*>("annotationStatusFilter");
        auto* info=filtered.findChild<QLabel*>("annotationFilterSummary");auto* forward=filtered.findChild<QPushButton*>("annotationNext");auto* back=filtered.findChild<QPushButton*>("annotationPrevious");
        auto* accept=filtered.findChild<QPushButton*>("annotationApprove");auto* exclude=filtered.findChild<QPushButton*>("annotationSkip");auto* showAll=filtered.findChild<QPushButton*>("annotationResetFilters");
        auto* batchSkip=filtered.findChild<QPushButton*>("annotationBatchSkip");auto* batchUndo=filtered.findChild<QPushButton*>("annotationUndoBatch");
        auto* editor=static_cast<AnnotationCanvas*>(filtered.findChild<QWidget*>("annotationCanvas"));
        int resets=0;QObject::connect(list->model(),&QAbstractItemModel::modelReset,&filtered,[&]{++resets;});
        boxes->setCurrentIndex(3);state->setCurrentIndex(1);
        check(info->text().startsWith("3 matching")&&list->currentRow()==0,"Two-box and Needs review filters combine");
        check(list->item(1)->isHidden()&&list->item(2)->isHidden()&&!list->item(4)->isHidden(),"The frame list hides nonmatching counts and statuses");
        forward->click();check(list->currentRow()==4,"Next skips all nonmatching frames");back->click();check(list->currentRow()==0,"Previous uses the same matching sequence");
        QWheelEvent filterWheel(QPointF(5,5),boxes->mapToGlobal(QPoint(5,5)),{},QPoint(0,120),Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);
        QApplication::sendEvent(boxes,&filterWheel);QApplication::sendEvent(state,&filterWheel);check(boxes->currentIndex()==3&&state->currentIndex()==1,"Wheel scrolling cannot change review filters");
        for(int i=0;i<filterFrames.size();++i)check(read(filterRoot+QString("/annotations/filter%1.json").arg(i))==filterOriginals[i],"Filtering and navigation do not change labels or decisions");
        filtered.findChild<QSpinBox*>("annotationBatchNumber")->setValue(3);batchSkip->click();
        check(list->currentRow()==8&&info->text().startsWith("1 matching"),"Filtered batch stops at its video's end and advances to the next match");
        check(read(filterRoot+"/annotations/filter0.json")["review"]=="skipped"&&read(filterRoot+"/annotations/filter4.json")["review"]=="skipped","Filtered batch excludes only the matching rows");
        for(int i:{1,2,3,5,6,7,8})check(read(filterRoot+QString("/annotations/filter%1.json").arg(i))==filterOriginals[i],"Hidden and next-video annotations stay unchanged during a filtered batch");
        batchUndo->click();check(list->currentRow()==0&&info->text().startsWith("3 matching")&&read(filterRoot+"/annotations/filter4.json")==filterOriginals[4],"Undo restores a nonconsecutive filtered batch and its counts");
        // Correcting two boxes down to one keeps the current image available.
        editor->setFrame(image,QJsonArray{QJsonArray{10.,10.,25.,25.}});editor->onChanged();
        check(list->currentRow()==0&&!list->item(0)->isHidden()&&info->text().contains("Current frame kept"),"Editing a count does not navigate away mid-edit");
        accept->click();check(list->currentRow()==4&&read(filterRoot+"/annotations/filter0.json")["boxes"].toArray().size()==1&&read(filterRoot+"/annotations/filter0.json")["review"]=="approved","Corrected labels save before moving to the next matching frame");
        check(list->item(0)->isHidden(),"The edited nonmatching row hides after navigation");
        exclude->click();check(list->currentRow()==8,"Exclude and next respects both filters");
        batchSkip->click();check(list->currentRow()==-1&&batchUndo->isEnabled()&&!accept->isEnabled()&&!exclude->isEnabled(),"Undo batch stays available after excluding the final matching frame");
        batchUndo->click();check(list->currentRow()==8&&info->text().startsWith("1 matching")&&read(filterRoot+"/annotations/filter8.json")==filterOriginals[8],"Undo from an empty queue restores the last matching frame");
        accept->click();check(list->currentRow()==-1&&info->text().startsWith("0 matching")&&!accept->isEnabled(),"Finishing the filtered queue shows a disabled empty state");
        showAll->click();check(info->text().startsWith("9 matching")&&list->currentRow()==0,"Show all restores the complete review list without changing decisions");
        boxes->setCurrentIndex(1);check(info->text().startsWith("1 matching")&&list->currentRow()==1,"Zero boxes includes analyzed empty frames but not unprocessed or automatic skips");
        boxes->setCurrentIndex(0);state->setCurrentIndex(4);check(info->text().startsWith("1 matching")&&list->currentRow()==5,"Automatic downtime exclusions have their own status filter");
        state->setCurrentIndex(5);check(info->text().startsWith("2 matching"),"Not analyzed includes unknown frames instead of claiming SAM found zero boxes");
        showAll->click();boxes->setCurrentIndex(4);check(info->text().startsWith("1 matching")&&list->currentRow()==7,"Three-plus boxes finds multi-box frames");
        boxes->setCurrentIndex(5);check(info->text().startsWith("6 matching"),"One-plus boxes finds every frame with labels");
        check(resets==0,"Filtering, navigation and review never rebuild the dataset list");
        // Invalid writes prevent filter changes from discarding pending edits.
        showAll->click();list->setCurrentRow(3);editor->setFrame(image,QJsonArray{QJsonArray{15.,15.,30.,30.}});editor->onChanged();
        const auto held=filterRoot+"/annotations/filter3.json";check(QFile::rename(held,held+".held")&&QDir().mkdir(held),"Create a filter-change save failure in the fixture");
        boxes->setCurrentIndex(3);check(boxes->currentIndex()==0&&list->currentRow()==3&&editor->boxes()==QJsonArray{QJsonArray{15.,15.,30.,30.}},"A failed save keeps edits and rolls back the filter change");
        check(QDir().rmdir(held)&&QFile::rename(held+".held",held),"Restore the filter fixture annotation");
        boxes->setCurrentIndex(3);state->setCurrentIndex(2);filtered.stopForClose();
    }
    {DatasetStudio restored(filterSettings);check(restored.findChild<QComboBox*>("annotationBoxFilter")->currentIndex()==3&&restored.findChild<QComboBox*>("annotationStatusFilter")->currentIndex()==2,"Review filters persist across reopening");}
    // Drive the real import request and worker-message path without a video or
    // GPU dependency. Check stages and terminal states in a narrow dock.
    const auto progressRoot=temporary.path()+"/progress-project";QDir().mkpath(progressRoot);
    write(progressRoot+"/project.json",{{"schema","apollo.annotation-project/1"},{"classes",QJsonArray{"enemy"}},{"videos",QJsonArray{}},{"frames",QJsonArray{}}});
    const auto progressSettings=temporary.path()+"/progress-settings";QDir().mkpath(progressSettings);
    {QSettings options(progressSettings+"/annotation.ini",QSettings::IniFormat);options.setValue("python",QCoreApplication::applicationFilePath());}
    DatasetStudio progressStudio(progressSettings);progressStudio.resize(500,820);progressStudio.show();check(progressStudio.openProject(progressRoot),"Progress project opens");
    auto* bar=progressStudio.findChild<QProgressBar*>("annotationProgress");auto* detail=progressStudio.findChild<QLabel*>("annotationProgressDetails");auto* jobPanel=progressStudio.findChild<QWidget*>("annotationJobPanel");
    auto* progressTabs=progressStudio.findChild<QTabWidget*>("annotationWorkflow");
    const auto waitFor=[&](auto predicate){QElapsedTimer timer;timer.start();while(!predicate()&&timer.elapsed()<5000){QApplication::processEvents();QThread::msleep(5);}check(predicate(),"Worker progress reached the expected UI state");};
    for(const auto& terminal:QStringList{"complete","cancelled","error"}) {
        write(progressRoot+"/fixture-progress.json",{{"stage",0},{"terminal",terminal}});
        QTimer::singleShot(0,&progressStudio,[&]{auto* dialog=qobject_cast<QInputDialog*>(QApplication::activeModalWidget());check(dialog,"Dropped video asks for a match name");dialog->setTextValue("Progress fixture");dialog->accept();});
        QMimeData mime;mime.setUrls({QUrl::fromLocalFile(progressRoot+"/fixture.avi")});
        QDragEnterEvent enter(QPoint(10,10),Qt::CopyAction,&mime,Qt::LeftButton,Qt::NoModifier);QApplication::sendEvent(&progressStudio,&enter);
        QDropEvent drop(QPointF(10,10),Qt::CopyAction,&mime,Qt::LeftButton,Qt::NoModifier);QApplication::sendEvent(&progressStudio,&drop);
        waitFor([&]{return bar->maximum()==1000&&bar->value()==500;});
        check(bar->isVisible()&&jobPanel->geometry().bottom()<progressTabs->geometry().top(),"Import progress is visible above the tab contents");
        check(detail->text().contains("1.0 / 2.0 MB"),"File checking shows byte progress rather than pretending frames loaded");
        write(progressRoot+"/fixture-progress.json",{{"stage",1},{"terminal",terminal}});
        waitFor([&]{return bar->maximum()==100&&bar->value()==0;});check(detail->text().contains("Estimating"),"ETA is unknown before enough frames load");
        write(progressRoot+"/fixture-progress.json",{{"stage",2},{"terminal",terminal}});
        waitFor([&]{return bar->value()==25;});
        check(detail->text().contains("25 / 100 frames")&&detail->text().contains("5.0 frames/sec")&&detail->text().contains("15s left in this video"),"Measured counts, throughput and per-video ETA are shown together");
        if(!snapshot.isEmpty())progressStudio.grab().save(snapshot+"-import.png");
        write(progressRoot+"/fixture-progress.json",{{"stage",3},{"terminal",terminal}});waitFor([&]{return !progressStudio.busy();});
        check(bar->isVisible()&&bar->value()==(terminal=="complete"?1:0),"Terminal progress remains visible and only success shows complete");
        check(detail->text().contains(terminal=="complete"?"Import complete":terminal=="cancelled"?"Import stopped":"did not finish"),"Completion, cancellation and errors have distinct explanations");
        if(terminal=="error")check(progressStudio.findChild<QLabel*>("annotationStatus")->text().contains("200,000"),"The actual import error is visible above the tabs");
    }
    {
        QTemporaryDir pitchTemp;const auto root=pitchTemp.path()+"/project",folder=root+"/pitches/one";
        QDir().mkpath(folder+"/frames");
        write(root+"/pitch-project.json",{{"schema","apollo.pitch-project/1"}});
        QImage image(1920,1080,QImage::Format_RGB32);image.fill(QColor(25,35,50));image.save(folder+"/frames/a.jpg");
        QJsonArray frames,labels;
        for(int i=0;i<3;++i){frames.append(QJsonObject{{"sequence",i+1},{"captured_ns",qint64(1000000000+i*10000000)},{"image","frames/a.jpg"}});labels.append(QJsonObject{{"sequence",i+1},{"boxes",QJsonArray{QJsonArray{900.,400.,910.,410.}}},{"flags",i==1?QJsonArray{"recovered_box_check"}:QJsonArray{}},{"source",i==1?"current_model":"sam3"},{"review","pending"}});}
        write(folder+"/pitch.json",{{"schema","apollo.pitch/1"},{"id","one"},{"session","fixture"},{"state","ready"},{"frames",frames}});
        write(folder+"/labels.json",{{"schema","apollo.pitch-labels/1"},{"review","pending"},{"first",0},{"last",2},{"frames",labels}});
        PitchStudio pitch(pitchTemp.path());pitch.resize(1200,960);pitch.show();check(pitch.openProject(root),"Pitch project opens separately from ordinary frame projects");
        auto* list=pitch.findChild<QListWidget*>("pitchList");list->setCurrentRow(0);QApplication::processEvents();
        check(pitch.findChild<QListWidget*>("pitchFlags")->count()==1,"Recovered box appears as a clickable review flag");
        pitch.findChild<QPushButton*>("pitchApprove")->click();
        check(read(folder+"/labels.json")["review"]=="pending","Whole-pitch approval cannot bypass a recovered box check");
        check(pitch.findChild<QSlider*>("pitchTimeline")->value()==1,"Approval navigates to the unresolved frame");
        pitch.findChild<QPushButton*>("pitchAcceptFrame")->click();pitch.findChild<QPushButton*>("pitchApprove")->click();
        check(read(folder+"/labels.json")["review"]=="approved","Accepting the flagged frame permits whole-pitch approval");
        pitch.findChild<QPushButton*>("pitchExclude")->click();check(read(folder+"/labels.json")["review"]=="skipped","Pitch exclusion preserves the recording and saves review state");
        pitch.findChild<QPushButton*>("pitchApprove")->click();
        write(root+"/capture-status.json",{{"state","stopped"},{"updated",1.}});
        QJsonObject command;pitch.onCaptureCommand=[&](const QJsonObject& value){command=value;return true;};
        pitch.findChild<QPushButton*>("pitchCollect")->click();
        check(pitch.collecting()&&command["operation"]=="start"&&command["zone"].toArray().size()==4,"Collection sends the calibrated source region to the capture worker");
        check(!pitch.saveForUpdate(),"Application update is blocked by active pitch collection");
        QElapsedTimer timer;timer.start();while(timer.elapsed()<850){QApplication::processEvents();QThread::msleep(5);}
        check(pitch.collecting(),"A previous stopped status cannot cancel a newly requested recording");
        pitch.findChild<QPushButton*>("pitchStopCollect")->click();check(!pitch.collecting()&&command["operation"]=="stop","Stop collection sends a recorder command without stopping capture");
        pitch.stopForClose();
        if(!snapshot.isEmpty())pitch.grab().save(snapshot+"-pitches.png");
        PitchStudio reopened(pitchTemp.path());check(reopened.openProject(root),"Pitch project reopens");
        check(read(folder+"/labels.json")["review"]=="approved","Pitch approval survives reopening");
        // Exercise queue navigation through the existing durable approval action.
        for(const auto& name:QStringList{"earlier","p2","p3","p4"}){
            const auto next=root+"/pitches/"+name;QDir().mkpath(next+"/frames");image.save(next+"/frames/a.jpg");
            auto metadata=read(folder+"/pitch.json");metadata["id"]=name;write(next+"/pitch.json",metadata);
            auto review=read(folder+"/labels.json");review["review"]=name=="p2"?"approved":name=="p3"?"skipped":"pending";write(next+"/labels.json",review);
        }
        check(reopened.openProject(root),"Reload the queue with finished and unfinished pitches");
        auto* queue=reopened.findChild<QListWidget*>("pitchList");auto* approvePitch=reopened.findChild<QPushButton*>("pitchApprove");queue->setCurrentRow(1);
        approvePitch->click();check(queue->currentRow()==4&&read(folder+"/labels.json")["review"]=="approved","Approval saves first and skips approved/excluded pitches to the next unfinished pitch");
        const auto pending=root+"/pitches/p4/labels.json";check(QFile::rename(pending,pending+".held")&&QDir().mkdir(pending),"Make the pitch approval destination unwritable");
        approvePitch->click();check(queue->currentRow()==4&&reopened.findChild<QLabel*>("pitchStatus")->text().contains("Could not save"),"A failed pitch approval keeps the current pitch open");
        check(QDir().rmdir(pending)&&QFile::rename(pending+".held",pending),"Restore the pending pitch review");
        approvePitch->click();check(queue->currentRow()==0&&read(pending)["review"]=="approved","The queue wraps to earlier unfinished pitches after saving approval");
        approvePitch->click();check(queue->currentRow()==0&&reopened.findChild<QLabel*>("pitchStatus")->text().contains("No more pitches"),"Completing the queue keeps the last approved pitch open with a clear completion message");
        QDir().mkpath(root+"/training-batches");QDir().mkpath(root+"/run");
        QJsonObject submission{{"schema","apollo.pitch-training-batch/1"},{"state","training"},{"run",root+"/run"},{"pid",QCoreApplication::applicationPid()},{"started_unix",QDateTime::currentSecsSinceEpoch()},{"pitches",QJsonArray{QJsonObject{{"id","earlier"}},QJsonObject{{"id","one"}}}}};
        const auto history=root+"/training-batches/submission.json";write(history,submission);
        auto* past=reopened.findChild<QCheckBox*>("pitchShowPastBatches");past->setChecked(true);past->setChecked(false);
        check(queue->count()==3&&queue->item(0)->text().startsWith("Pitch 3")&&!approvePitch->isEnabled(),"Submitted pitches leave the queue and clear the old editor without renumbering remaining pitches");
        past->setChecked(true);queue->setCurrentRow(1);
        check(queue->count()==5&&queue->item(1)->text().contains("In training")&&!approvePitch->isEnabled()&&!reopened.findChild<QWidget*>("pitchCanvas")->isEnabled(),"Past batches remain viewable but cannot be edited or approved as new data");
        write(root+"/run/final-status.json",{{"state","error"}});past->setChecked(false);
        check(queue->count()==5&&queue->item(1)->text().contains("Approved")&&approvePitch->isEnabled(),"A failed run restores its approved pitches to the normal review queue");
        write(root+"/run/final-status.json",{{"state","complete"}});past->setChecked(true);past->setChecked(false);
        check(queue->count()==3,"Completed run status preserves the archive even if the history update was interrupted");
        check(read(folder+"/labels.json")["review"]=="approved","Archiving never changes saved review decisions");
        reopened.stopForClose();
    }
    {
        QTemporaryDir fixture;const auto root=fixture.path()+"/project",folder=root+"/pitches/one";QDir().mkpath(folder+"/frames");
        write(root+"/pitch-project.json",{{"schema","apollo.pitch-project/1"}});write(root+"/setup.json",{{"auto_recover",false}});
        QImage image(1920,1080,QImage::Format_RGB32);image.fill(Qt::black);image.save(folder+"/frames/a.jpg");QJsonArray frames,rows;
        for(int i=0;i<11;++i){const bool missing=i==0||i==2||i==4||i==6||i==7||i==8||i==10;
            frames.append(QJsonObject{{"sequence",i+1},{"captured_ns",qint64(1000000000+i*10000000)},{"image","frames/a.jpg"}});
            rows.append(QJsonObject{{"sequence",i+1},{"boxes",missing?QJsonArray{}:QJsonArray{QJsonArray{900.,400.,910.,410.}}},
                {"flags",i==1?QJsonArray{"recovered_box_check"}:i==5?QJsonArray{"edited_check"}:missing&&i!=6&&i!=7?QJsonArray{"missing_box"}:QJsonArray{}},
                {"source",i==1?"current_model":i==5||i==6?"manual":"sam3"},{"review",i==6?"approved":i==7?"skipped":"pending"}});
        }
        write(folder+"/pitch.json",{{"schema","apollo.pitch/1"},{"id","one"},{"session","fixture"},{"state","ready"},{"frames",frames}});
        write(folder+"/labels.json",{{"schema","apollo.pitch-labels/1"},{"review","pending"},{"first",1},{"last",9},{"frames",rows}});
        PitchStudio pitch(fixture.path());check(pitch.openProject(root),"Gap review fixture opens");pitch.findChild<QListWidget*>("pitchList")->setCurrentRow(0);
        auto* timeline=pitch.findChild<QSlider*>("pitchTimeline");auto* flags=pitch.findChild<QListWidget*>("pitchFlags");auto* accept=pitch.findChild<QPushButton*>("pitchAcceptFrame");
        auto* editor=static_cast<AnnotationCanvas*>(pitch.findChild<QWidget*>("pitchCanvas"));
        check(flags->count()==5&&flags->item(0)->data(Qt::UserRole).toInt()==2,"Only selected-range checks appear, with misses ahead of model suggestions");
        pitch.findChild<QPushButton*>("pitchNextMissing")->click();check(timeline->value()==2,"Next missing skips a model suggestion and ordinary SAM frames");
        editor->setFrame(image,QJsonArray{QJsonArray{902.,401.,912.,411.}});editor->onChanged();accept->click();
        check(timeline->value()==4&&read(folder+"/labels.json")["frames"].toArray()[2].toObject()["review"]=="approved","Accept commits the edited box before jumping to the next missing frame");
        editor->setFrame(image,QJsonArray{QJsonArray{904.,402.,914.,412.}});editor->onChanged();
        const auto labelsPath=folder+"/labels.json";check(QFile::rename(labelsPath,labelsPath+".held")&&QDir().mkdir(labelsPath),"Simulate a pitch review write failure");
        accept->click();check(timeline->value()==4,"A failed pitch save never advances the editor");
        check(QDir().rmdir(labelsPath)&&QFile::rename(labelsPath+".held",labelsPath),"Restore pitch review fixture");accept->click();check(timeline->value()==8,"Retry advances after a successful save");
        accept->click();check(timeline->value()==8&&read(labelsPath)["frames"].toArray()[8].toObject()["review"]=="pending","Accept cannot silently approve an unannotated miss");
        pitch.findChild<QPushButton*>("pitchEmptyFrame")->click();check(timeline->value()==1,"After the last missing frame, continue with model suggestions, wrapping within the range");
        accept->click();check(timeline->value()==5,"Then continue to other unresolved edits");pitch.findChild<QPushButton*>("pitchSkipFrame")->click();
        check(flags->count()==0&&!pitch.findChild<QPushButton*>("pitchNextMissing")->isEnabled()&&!pitch.findChild<QPushButton*>("pitchNextCheck")->isEnabled(),"Completing the queue shows a clear empty state");
        check(pitch.findChild<QLabel*>("pitchStatus")->text().contains("All checks"),"Finishing the queue explains the next step");
        pitch.findChild<QPushButton*>("pitchApprove")->click();const auto result=read(labelsPath);
        check(result["review"]=="approved"&&result["frames"].toArray()[0]==rows[0]&&result["frames"].toArray()[10]==rows[10],"Pitch approval includes reviewed range only and leaves outside annotations untouched");
        pitch.stopForClose();
    }
    {
        QTemporaryDir fixture;const auto root=fixture.path()+"/project",folder=root+"/pitches/one",models=fixture.path()+"/models";QDir().mkpath(folder+"/frames");
        auto model=[&](const QString& name,int version,const QString& state,const QString& target,qint64 when){const auto run=models+"/"+name;QDir().mkpath(run);QFile blob(run+"/model.onnx");check(blob.open(QIODevice::WriteOnly),"Fixture ONNX placeholder");blob.write("fixture");blob.close();
            QFile checkpoint(run+"/best.pt");check(checkpoint.open(QIODevice::WriteOnly),"Fixture checkpoint");checkpoint.write("fixture");checkpoint.close();
            write(run+"/training-receipt.json",{{"images",QJsonObject{{"train",120},{"val",20}}},{"completed_epochs",5}});
            const auto manifest=run+"/ball.json";write(manifest,{{"schema","apollo.aim-model/1"},{"classes",QJsonArray{target}},{"model","model.onnx"},{"model_version",version}});
            write(run+"/final-status.json",{{"state",state},{"manifest",manifest},{"started_unix",double(when)}});QFile status(run+"/final-status.json");check(status.open(QIODevice::ReadWrite)&&status.setFileTime(QDateTime::fromSecsSinceEpoch(when),QFileDevice::FileModificationTime),"Set explicit completion order");return manifest;};
        const auto old=model("a-old",1,"complete","ball",100000),latest=model("b-latest",2,"complete","ball",200000);
        model("c-incomplete",3,"starting","ball",300000);const auto other=model("d-other",4,"complete","enemy",400000);
        {QSettings training(fixture.path()+"/training.ini",QSettings::IniFormat);training.setValue("destination",models);training.setValue("lastCompletedRun",QFileInfo(other).absolutePath());
         QSettings cv(fixture.path()+"/cv.ini",QSettings::IniFormat);cv.setValue("python",QCoreApplication::applicationFilePath());}
        write(root+"/pitch-project.json",{{"schema","apollo.pitch-project/1"}});write(root+"/setup.json",{{"parent",old},{"auto_recover",true}});
        QImage image(1920,1080,QImage::Format_RGB32);image.fill(Qt::black);image.save(folder+"/frames/a.jpg");QJsonArray frames,rows;
        for(int i=0;i<5;++i){frames.append(QJsonObject{{"sequence",i+1},{"captured_ns",qint64(1000000000+i*10000000)},{"image","frames/a.jpg"}});rows.append(QJsonObject{{"sequence",i+1},{"boxes",i==1||i==3?QJsonArray{}:QJsonArray{QJsonArray{900.,400.,910.,410.}}},{"flags",i==1||i==3?QJsonArray{"missing_box"}:QJsonArray{}},{"source","sam3"},{"review","pending"}});}
        write(folder+"/pitch.json",{{"schema","apollo.pitch/1"},{"id","one"},{"session","fixture"},{"state","ready"},{"frames",frames}});
        write(folder+"/labels.json",{{"schema","apollo.pitch-labels/1"},{"review","pending"},{"first",0},{"last",4},{"frames",rows}});
        PitchStudio pitch(fixture.path());check(pitch.openProject(root),"Automatic recovery fixture opens");pitch.findChild<QListWidget*>("pitchList")->setCurrentRow(0);
        auto* modelChoice=pitch.findChild<QComboBox*>("pitchTrainingModel");
        check(modelChoice->currentIndex()==0&&modelChoice->currentData()==latest&&modelChoice->count()==3,"Existing projects default to the latest completed trainable ball model, excluding active runs and other classes");
        check(modelChoice->currentText().contains("Version 2")&&pitch.findChild<QLabel*>("pitchTrainingModelInfo")->text().contains("120 training images"),"The picker identifies version, completion date and recorded dataset size");
        check(read(root+"/setup.json")["parent"]==latest&&read(root+"/setup.json")["latest_training_model"].toBool(),"Automatic model selection is saved for batch training");
        modelChoice->setCurrentIndex(modelChoice->findData(old));
        check(!read(root+"/setup.json")["latest_training_model"].toBool(),"An explicitly selected older version is persisted as manual");
        check(pitch.findChild<QLabel*>("pitchRecoveryInfo")->toolTip()==latest,"Latest completed ball export wins; incomplete and non-ball models are ignored");
        auto pump=[](int ms){QElapsedTimer clock;clock.start();while(clock.elapsed()<ms){QApplication::processEvents();QThread::msleep(5);}};
        auto* timeline=pitch.findChild<QSlider*>("pitchTimeline");timeline->setValue(0);pitch.findChild<QPushButton*>("pitchStartHere")->click();pump(850);
        check(!QFileInfo::exists(root+"/fixture-gap-request.json"),"Setting only the first boundary does not launch recovery");
        timeline->setValue(4);pitch.findChild<QPushButton*>("pitchEndHere")->click();
        QElapsedTimer wait;wait.start();while(wait.elapsed()<7000&&(!QFileInfo::exists(root+"/fixture-gap-request.json")||pitch.busy())){QApplication::processEvents();QThread::msleep(5);}QApplication::processEvents();
        check(QFileInfo::exists(root+"/fixture-gap-request.json")&&!pitch.busy(),"Setting both boundaries automatically runs the worker to completion");
        const auto request=read(root+"/fixture-gap-request.json");check(request["parent"]==latest&&request["pitch_id"]=="one"&&request["recovery_mode"]=="range","Worker receives the latest model and only the selected pitch range");
        check(modelChoice->currentData()==old,"Gap-model selection respects an explicitly selected training version");
        check(timeline->value()==3&&pitch.findChild<QListWidget*>("pitchFlags")->count()==2,"After recovery the editor opens the remaining miss before the model suggestion");
        pitch.findChild<QCheckBox*>("pitchLatestRecovery")->setChecked(false);check(pitch.findChild<QLabel*>("pitchRecoveryInfo")->toolTip()==old,"An explicit option can use the configured starting model instead");
        {QSettings annotation(fixture.path()+"/annotation.ini",QSettings::IniFormat);annotation.setValue("python",QCoreApplication::applicationFilePath());}
        auto* suggest=pitch.findChild<QPushButton*>("pitchSuggest");auto* engine=pitch.findChild<QComboBox*>("pitchSuggestEngine");auto* confidence=pitch.findChild<QSlider*>("pitchSuggestConfidence");
        check(request["adaptive_recovery"].toBool()&&request["recovery_floor"].toDouble()==.01,"Batch recovery enables bounded confidence retries by default");
        write(root+"/fixture-test-fallback.json",{});pitch.findChild<QPushButton*>("pitchRecover")->click();
        wait.restart();while(wait.elapsed()<7000&&(!QFileInfo::exists(root+"/fixture-fallback-request.json")||pitch.busy())){QApplication::processEvents();QThread::msleep(5);}QApplication::processEvents();
        check(QFileInfo::exists(root+"/fixture-fallback-request.json")&&!pitch.busy(),"Unresolved model gaps automatically launch the SAM runtime");
        const auto fallback=read(root+"/fixture-fallback-request.json");check(fallback["pitch_id"]=="one"&&fallback["adaptive_recovery"].toBool(),"SAM fallback retains selected-pitch scope and adaptive thresholds");
        check(read(folder+"/labels.json")["frames"].toArray()[3].toObject()["boxes"].toArray().isEmpty(),"An unresolved fallback cannot manufacture an annotation");
        check(QFile::remove(root+"/fixture-fallback-request.json")&&QFile::remove(root+"/fixture-gap-request.json"),"Clear prior scoped recovery requests");
        auto* recoverAll=pitch.findChild<QPushButton*>("pitchRecoverAll");check(recoverAll&&recoverAll->isEnabled(),"Batch recovery is available beside range finding");recoverAll->click();
        check(!recoverAll->isEnabled(),"Batch recovery is disabled while processing");
        wait.restart();while(wait.elapsed()<7000&&(!QFileInfo::exists(root+"/fixture-fallback-request.json")||pitch.busy())){QApplication::processEvents();QThread::msleep(5);}QApplication::processEvents();
        check(QFileInfo::exists(root+"/fixture-fallback-request.json")&&!pitch.busy(),"Whole-queue model pass automatically launches its SAM pass");
        check(!read(root+"/fixture-gap-request.json").contains("pitch_id")&&!read(root+"/fixture-fallback-request.json").contains("pitch_id"),"Both phases preserve whole-queue scope instead of falling back to the selected pitch");
        check(recoverAll->isEnabled(),"Batch action becomes available again after completion");
        QFile::remove(root+"/fixture-test-fallback.json");
        pitch.findChild<QSpinBox*>("pitchRangePreroll")->setValue(3);pitch.findChild<QSpinBox*>("pitchRecoveryFloor")->setValue(2);
        const auto reviewedBeforeRanges=read(folder+"/labels.json");pitch.findChild<QPushButton*>("pitchFindRanges")->click();
        wait.restart();while(wait.elapsed()<7000&&pitch.busy()){QApplication::processEvents();QThread::msleep(5);}QApplication::processEvents();
        const auto rangeRequest=read(root+"/fixture-range-request.json");
        check(rangeRequest["range_preroll"].toInt()==3&&rangeRequest["recovery_floor"].toDouble()==.02,"Range action passes adjustable padding and recovery minimum");
        check(read(folder+"/labels.json")==reviewedBeforeRanges,"Range action leaves existing reviewed work unchanged");
        check(read(root+"/setup.json")["range_preroll"].toInt()==3&&read(root+"/setup.json")["recovery_floor"].toInt()==2,"Automation settings persist per project");
        timeline->setValue(3);
        check(suggest->isEnabled()&&confidence->minimum()==1&&confidence->maximum()==95,"The current missing frame offers a suggestion at adjustable 1-95 percent confidence");
        const auto before=read(folder+"/labels.json")["frames"].toArray();confidence->setValue(7);suggest->click();
        check(!pitch.releaseSuggestionModel(),"An active suggestion cannot be interrupted by another GPU job");
        auto waitSuggestion=[&]{QElapsedTimer wait;wait.start();while(wait.elapsed()<7000&&pitch.busy()){QApplication::processEvents();QThread::msleep(5);}QApplication::processEvents();check(!pitch.busy(),"Single-frame worker completes");};waitSuggestion();
        auto suggestion=read(root+"/fixture-suggestion-request.json");
        check(suggestion["pitch_id"]=="one"&&suggestion["frame_index"].toInt()==3&&suggestion["sequence"].toInt()==4&&suggestion["parent"]==latest&&suggestion["suggestion_confidence"].toDouble()==.07,"Suggestion targets only this frame and forces latest ball model without changing the training parent");
        const auto proposed=read(folder+"/labels.json")["frames"].toArray();for(int i:{0,1,2,4})check(proposed[i]==before[i],"Frame suggestion leaves every other annotation unchanged");
        check(timeline->value()==3&&suggest->isEnabled()&&proposed[3].toObject()["review"]=="pending","Suggestion remains on the same frame for checking or retry");
        check(pitch.findChild<QLabel*>("pitchRecoveryInfo")->text()=="Fixture suggestion ready","Frame result feedback is displayed beside the suggestion controls");
        suggest->click();waitSuggestion();check(read(root+"/fixture-suggestion-request.json")["fixture_jobs"].toInt()==2,"Another suggestion reuses the resident worker while review stays enabled");
        engine->setCurrentIndex(1);check(confidence->value()==25,"SAM has its own initial confidence");confidence->setValue(11);suggest->click();waitSuggestion();
        suggestion=read(root+"/fixture-suggestion-request.json");check(suggestion["suggestion_engine"]=="sam3"&&suggestion["suggestion_confidence"].toDouble()==.11,"SAM frame suggestion uses its selected confidence");
        check(suggestion["fixture_jobs"].toInt()==1&&read(root+"/fixture-suggestion-stopped.json")["fixture_jobs"].toInt()==2,"Changing engines releases the previous worker before loading the next one");
        check(pitch.releaseSuggestionModel()&&read(root+"/fixture-suggestion-stopped.json")["suggestion_engine"]=="sam3","Training and live vision can explicitly free an idle model");
        engine->setCurrentIndex(0);check(confidence->value()==7,"Switching back restores model confidence");
        pitch.findChild<QPushButton*>("pitchAcceptFrame")->click();check(timeline->value()==1&&!suggest->isEnabled(),"Accept saves the suggested frame then advances to the next unresolved check");
        check(read(folder+"/labels.json")["frames"].toArray()[3].toObject()["review"]=="approved","The suggested box only becomes approved through the review action");
        const auto setup=read(root+"/setup.json");check(setup["suggest_model_confidence"].toInt()==7&&setup["suggest_sam_confidence"].toInt()==11&&setup["confidence"].toInt()==25,"Frame thresholds persist separately from batch SAM confidence");
        const auto newer=model("e-newer",3,"complete","ball",500000);
        const auto unusable=model("f-no-checkpoint",4,"complete","ball",600000);QFile::remove(QFileInfo(unusable).absolutePath()+"/best.pt");
        // A recently copied status file must not override actual training completion time.
        auto oldStatus=read(QFileInfo(old).absolutePath()+"/final-status.json");oldStatus["elapsed_seconds"]=10;write(QFileInfo(old).absolutePath()+"/final-status.json",oldStatus);
        auto newerStatus=read(QFileInfo(newer).absolutePath()+"/final-status.json");newerStatus["elapsed_seconds"]=10;write(QFileInfo(newer).absolutePath()+"/final-status.json",newerStatus);
        pitch.findChild<QPushButton*>("pitchRefreshModels")->click();check(modelChoice->currentData()==old,"A newly completed run does not replace a manually selected version");
        check(modelChoice->findData(unusable)<0,"A completed export without a training checkpoint cannot become the batch parent");
        check(pitch.openProject(root)&&modelChoice->currentData()==old&&modelChoice->currentIndex()>0,"Manual selection survives reopening the project");
        modelChoice->setCurrentIndex(0);check(modelChoice->currentData()==newer,"Returning to automatic mode chooses the newest completed training run");
        const auto newest=model("g-newest",5,"complete","ball",700000);auto newestStatus=read(QFileInfo(newest).absolutePath()+"/final-status.json");newestStatus["elapsed_seconds"]=10;write(QFileInfo(newest).absolutePath()+"/final-status.json",newestStatus);
        bool confirmed=false;QTimer::singleShot(0,&pitch,[&]{auto* dialog=qobject_cast<QMessageBox*>(QApplication::activeModalWidget());check(dialog&&dialog->text().contains("Version 5"),"Batch confirmation names the refreshed version rather than an ambiguous filename");confirmed=true;dialog->done(QMessageBox::No);});
        pitch.findChild<QPushButton*>("pitchTrain")->click();check(confirmed&&modelChoice->currentData()==newest&&!pitch.busy(),"Train batch refreshes the automatic parent before confirmation and does not train after No");
        pitch.stopForClose();
    }
    {
        QTemporaryDir fixture;const auto root=fixture.path()+"/project",folder=root+"/pitches/one";QDir().mkpath(folder+"/frames");
        write(root+"/pitch-project.json",{{"schema","apollo.pitch-project/1"}});
        QImage image(320,180,QImage::Format_RGB32);image.fill(Qt::blue);image.save(folder+"/frames/a.jpg");QJsonArray frames;
        for(int i=0;i<7;++i)frames.append(QJsonObject{{"sequence",i+1},{"captured_ns",qint64(1000000000+i*10000000)},{"image","frames/a.jpg"}});
        write(folder+"/pitch.json",{{"schema","apollo.pitch/1"},{"id","one"},{"session","fixture"},{"state","ready"},{"frames",frames}});
        {QSettings annotation(fixture.path()+"/annotation.ini",QSettings::IniFormat);annotation.setValue("python",QCoreApplication::applicationFilePath());}
        auto pump=[](int ms){QElapsedTimer clock;clock.start();while(clock.elapsed()<ms){QApplication::processEvents();QThread::msleep(5);}};
        {
            PitchStudio pitch(fixture.path());check(pitch.openProject(root),"Unlabeled recording opens for trimming");pitch.findChild<QListWidget*>("pitchList")->setCurrentRow(0);
            auto* timeline=pitch.findChild<QSlider*>("pitchTimeline");auto* start=pitch.findChild<QPushButton*>("pitchStartHere");auto* end=pitch.findChild<QPushButton*>("pitchEndHere");
            check(timeline->isEnabled()&&start->isEnabled()&&end->isEnabled(),"Unlabeled recordings allow timeline scrubbing and both boundaries");
            check(!pitch.findChild<QPushButton*>("pitchAcceptFrame")->isEnabled()&&!pitch.findChild<QPushButton*>("pitchApprove")->isEnabled()&&!pitch.findChild<QPushButton*>("pitchRecover")->isEnabled(),"Review and recovery wait for SAM labels");
            check(pitch.findChild<QListWidget*>("pitchFlags")->count()==0&&!QFileInfo::exists(folder+"/labels.json"),"Opening an unlabeled pitch creates no missing warnings or saved review");
            timeline->setValue(2);start->click();timeline->setValue(4);end->click();pump(900);
            const auto labels=read(folder+"/labels.json");check(labels["prelabel"].toBool()&&labels["first"].toInt()==2&&labels["last"].toInt()==4,"Both boundaries save before SAM starts");
            check(!pitch.busy()&&!QFileInfo::exists(root+"/fixture-gap-request.json"),"Trimming an unlabeled pitch never starts gap recovery");
            check(pitch.findChild<QLabel*>("pitchSummary")->text().contains("1 ready to label")&&pitch.findChild<QLabel*>("pitchReviewSummary")->text().contains("3 of 7"),"Queue and selection counts explain how much will be processed");
            pitch.stopForClose();
        }
        PitchStudio reopened(fixture.path());check(reopened.openProject(root),"Prelabel range can be reopened");reopened.findChild<QListWidget*>("pitchList")->setCurrentRow(0);
        auto* timeline=reopened.findChild<QSlider*>("pitchTimeline");check(timeline->minimum()==0&&timeline->maximum()==6&&timeline->value()==2,"Full recording stays adjustable before labeling");
        check(reopened.findChild<QCheckBox*>("pitchDiscardOutside")->isChecked(),"Storage preference is visible and restored");
        reopened.findChild<QCheckBox*>("pitchAutoRecover")->setChecked(false);reopened.findChild<QPushButton*>("pitchLabel")->click();
        QElapsedTimer wait;wait.start();while(wait.elapsed()<7000&&(!QFileInfo::exists(root+"/fixture-label-request.json")||reopened.busy())){QApplication::processEvents();QThread::msleep(5);}QApplication::processEvents();
        check(QFileInfo::exists(root+"/fixture-label-request.json")&&!reopened.busy(),"Label queued ranges runs its worker");
        const auto request=read(root+"/fixture-label-request.json");check(request["require_ranges"].toBool()&&request["discard_outside"].toBool(),"Worker requires explicit boundaries and receives the deletion preference");
        check(timeline->minimum()==2&&timeline->maximum()==4&&reopened.findChild<QPushButton*>("pitchApprove")->isEnabled(),"After labeling, review enables and deleted frames leave the scrub range");
        timeline->setValue(4);reopened.findChild<QPushButton*>("pitchPlay")->click();pump(160);
        check(timeline->value()==4&&reopened.findChild<QPushButton*>("pitchPlay")->text()=="Play replay","Replay restarts and stops inside the retained range");reopened.stopForClose();
    }
    {
        AnnotationCanvas live;live.resize(500,500);QImage image(500,500,QImage::Format_RGB32);image.fill(Qt::black);live.setFrame(image,{});live.setDetectionWindow(true);live.setDetectionRegion({.6,.6,.2,.2});live.setEditingDetectionArea(true);live.show();QApplication::processEvents();
        mouse(live,QEvent::MouseButtonPress,{50,50},Qt::LeftButton,Qt::LeftButton);mouse(live,QEvent::MouseMove,{150,150},Qt::NoButton,Qt::LeftButton);
        live.refreshImage(image);
        mouse(live,QEvent::MouseMove,{200,200},Qt::NoButton,Qt::LeftButton);mouse(live,QEvent::MouseButtonRelease,{200,200},Qt::LeftButton,Qt::NoButton);
        check(live.detectionRegion()==QRectF(.1,.1,.3,.3),"Incoming live preview frames preserve an in-progress calibration drag");
    }
    {
        QTemporaryDir fixture;const auto root=fixture.path()+"/project";
        QDir().mkpath(root+"/pitches");write(root+"/pitch-project.json",{{"schema","apollo.pitch-project/1"}});
        write(root+"/setup.json",{{"auto_recover",false}});
        QJsonArray frames,rows;
        for(int i=0;i<5;++i){frames.append(QJsonObject{{"sequence",i+1},{"captured_ns",qint64(1'000'000'000+i*10'000'000)},{"image","frames/a.jpg"}});rows.append(QJsonObject{{"sequence",i+1},{"boxes",QJsonArray{}},{"flags",QJsonArray{}},{"review","pending"}});}
        auto folder=[&](int i){return root+QString("/pitches/p%1").arg(i,2,10,QChar('0'));};
        auto add=[&](int i){const auto path=folder(i);QDir().mkpath(path+"/frames");QImage image(96,54,QImage::Format_RGB32);image.fill(Qt::black);image.save(path+"/frames/a.jpg");
            write(path+"/pitch.json",{{"schema","apollo.pitch/1"},{"id",QFileInfo(path).fileName()},{"session","fixture"},{"state","ready"},{"frames",i==7?QJsonArray{}:frames}});
            if(i==0||i==1||i==6||i==7||i==8)return;
            write(path+"/labels.json",{{"schema","apollo.pitch-labels/1"},{"review",i==3?"approved":i==4?"skipped":"pending"},{"prelabel",true},{"range_start_set",true},{"range_end_set",i!=5},{"first",0},{"last",4},{"frames",rows}});
        };
        for(int i=0;i<50;++i)add(i);
        QDir().mkpath(root+"/training-batches");write(root+"/training-batches/submission.json",{{"schema","apollo.pitch-training-batch/1"},{"state","trained"},{"pitches",QJsonArray{QJsonObject{{"id","p05"}}}}});
        PitchStudio pitch(fixture.path());pitch.resize(1100,920);pitch.show();check(pitch.openProject(root),"Large pitch queue opens");
        pitch.findChild<QCheckBox*>("pitchShowPastBatches")->setChecked(true);
        auto* list=pitch.findChild<QListWidget*>("pitchList");auto* bar=list->verticalScrollBar();
        auto* timeline=pitch.findChild<QSlider*>("pitchTimeline");auto* start=pitch.findChild<QPushButton*>("pitchStartHere");auto* end=pitch.findChild<QPushButton*>("pitchEndHere");auto* status=pitch.findChild<QLabel*>("pitchStatus");
        auto pump=[](int ms){QElapsedTimer clock;clock.start();while(clock.elapsed()<ms){QApplication::processEvents();QThread::msleep(5);}};
        list->setCurrentRow(1);pump(50);bar->setValue(0);
        check(list->count()==50&&bar->maximum()>0&&list->verticalScrollMode()==QAbstractItemView::ScrollPerPixel,"Pitch queue scrolls in pixels with enough rows to overflow");
        int scrollChanges=0;QObject::connect(bar,&QScrollBar::valueChanged,&pitch,[&]{++scrollChanges;});
        const auto wheelAt=[&](QPoint pixels,QPoint angle){QWheelEvent event(QPointF(8,8),list->viewport()->mapToGlobal(QPoint(8,8)),pixels,angle,Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);QApplication::sendEvent(list->viewport(),&event);};
        wheelAt({},QPoint(0,-120));pump(220);
        check(bar->value()>0&&scrollChanges>1&&list->currentRow()==1,"Mouse wheel smoothly moves the pitch list without selecting another pitch");
        const int afterWheel=bar->value();wheelAt(QPoint(0,-7),{});
        check(bar->value()==afterWheel+7,"Touchpad pixel scrolling retains its exact movement without a second animation");
        bar->setValue(std::min(240,bar->maximum()));const int heldScroll=bar->value();auto* selected=list->currentItem();
        pump(850);check(bar->value()==heldScroll&&list->currentItem()==selected,"Background polling preserves the actual list items, selection and scroll position");
        const auto oldCount=list->count();const auto anchor=list->itemAt(QPoint(1,1))->data(Qt::UserRole);const int anchorOffset=list->visualItemRect(list->itemAt(QPoint(1,1))).top();
        add(50);pump(850);
        check(list->count()==oldCount+1&&list->currentRow()==1&&list->itemAt(QPoint(1,1))->data(Qt::UserRole)==anchor&&list->visualItemRect(list->itemAt(QPoint(1,1))).top()==anchorOffset,"New recordings preserve the visible scroll anchor and selected pitch");
        timeline->setValue(1);start->click();check(list->currentRow()==1,"Set start stays on the same pitch");timeline->setValue(3);end->click();
        check(list->currentRow()==6&&read(folder(1)+"/labels.json")["last"].toInt()==3,"Set end saves before advancing past ready, approved, excluded and submitted pitches");
        check(read(folder(1)+"/labels.json")["review"]=="pending"&&!pitch.busy(),"Range navigation does not approve or start labeling pitches");
        timeline->setValue(2);start->click();timeline->setValue(1);end->click();
        check(list->currentRow()==6&&status->text().contains("start must come before")&&read(folder(6)+"/labels.json")["last"].toInt()==4,"Invalid end before start neither changes disk nor advances");
        const auto blocked=folder(6)+"/labels.json";check(QFile::rename(blocked,blocked+".held")&&QDir().mkdir(blocked),"Make range save fail");timeline->setValue(3);end->click();
        check(list->currentRow()==6&&status->text().contains("Could not save"),"Failed Set end keeps the current pitch open for retry");
        check(QDir().rmdir(blocked)&&QFile::rename(blocked+".held",blocked),"Restore range save destination");end->click();
        check(list->currentRow()==8&&timeline->value()==0,"Successful retry skips an empty recording and opens the next pitch at its range start");
        timeline->setValue(1);start->click();timeline->setValue(3);end->click();check(list->currentRow()==0,"Range navigation wraps to earlier unfinished pitches");
        timeline->setValue(3);end->click();check(list->currentRow()==0&&status->text().contains("Set the pitch start next"),"End without an explicit start stays on the incomplete pitch");
        timeline->setValue(1);start->click();timeline->setValue(3);end->click();
        check(list->currentRow()==0&&status->text().contains("No more pitches need a range")&&status->text().contains("Label queued ranges"),"Completing all ranges leaves the final pitch open with the next action");
        pitch.stopForClose();
    }
    std::cout<<checks<<" Dataset Studio checks passed\n";
}
