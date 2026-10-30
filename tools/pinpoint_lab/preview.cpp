#include "replay.h"
#include "assisted.h"
#include "titan/native_bridge.h"
#include <QApplication>
#include <QCheckBox>
#include <QCommandLineParser>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QDoubleSpinBox>
#include <QSpinBox>
#include <QFormLayout>
#include <QProcess>
#include <QPushButton>
#include <QSaveFile>
#include <QTimer>
#include <QThread>
#include <QVBoxLayout>
#include <QPixmap>

#ifndef APOLLO_PRIVATE_PINPOINT_PREVIEW
#error This test host must never be built as a customer application.
#endif
using namespace apollo;
int main(int argc,char** argv){
    QApplication app(argc,argv);QCommandLineParser args;args.addHelpOption();
    args.addOptions({{"python","Private Python interpreter","path"},{"reader","Preview reader","path"},
                     {"reports","Local evidence directory","path"},{"smoke-test","Disconnected UI verification"},
                     {"practice-once","Explicitly perform one live practice pitch after reading one timed route"},
                     {"assisted","Prepare capture and Titan for user-triggered R2 / RT assisted pitching"},
                     {"assist-practice","Exercise the assisted cycle with a synthetic button edge; requires practice-once"},
                     {"assist-prepared","Wait for background learning, then test a non-neutral preview start; requires assist-practice"},
                     {"observe-only","Record one timed route; never send right-stick pitching output"},
                     {"select-pitch","Explicit practice selection: cross, circle, triangle, square, r1","button"},
                     {"aim-x","Bounded explicit practice left-stick pulse (-0.6..0.6)","value","0"},
                     {"aim-y","Bounded explicit practice left-stick pulse (-0.6..0.6)","value","0"},
                     {"pitch-name","Local recording label; does not identify the game automatically","label","Current pitch"},
                     {"drawing-scale","Drawing duration multiplier; release deadline stays fixed (0.7..1.4)","value","1"},
                     {"select-four-seam","Send one bounded Cross/A press before the explicit practice test"},
                     {"release-offset-ms","Local release correction; negative is earlier (-200..200)","milliseconds","0"}});args.process(app);
    bool offsetValid=false;const int releaseOffset=args.value("release-offset-ms").toInt(&offsetValid);
    if(!offsetValid||releaseOffset < -200||releaseOffset > 200)return 2;
    bool scaleOk{};const double drawingScale=args.value("drawing-scale").toDouble(&scaleOk);
    if(!scaleOk||!std::isfinite(drawingScale)||drawingScale<.7||drawingScale>1.4)return 2;
    const bool smoke=args.isSet("smoke-test");
    const bool once=args.isSet("practice-once")&&!smoke;
    const bool observeOnly=args.isSet("observe-only")&&!smoke;
    if(once&&observeOnly)return 2;
    const bool automated=once||observeOnly;
    const bool assistedLaunch=args.isSet("assisted")&&!smoke;
    const bool assistPractice=args.isSet("assist-practice")&&once;
    if(args.isSet("assist-practice")&&!once)return 2;
    const bool preparedPractice=args.isSet("assist-prepared");
    if(preparedPractice&&!assistPractice)return 2;
    const QStringList buttons{"cross","circle","triangle","square","r1"};
    int selectedButton=args.isSet("select-four-seam")?1:0;
    if(args.isSet("select-pitch")){selectedButton=buttons.indexOf(args.value("select-pitch"))+1;if(!selectedButton)return 2;}
    bool xOk{},yOk{};const auto aimX=args.value("aim-x").toDouble(&xOk),aimY=args.value("aim-y").toDouble(&yOk);
    if(!xOk||!yOk||!std::isfinite(aimX)||!std::isfinite(aimY)||std::abs(aimX)>.6||std::abs(aimY)>.6||(!automated&&(selectedButton||aimX||aimY)))return 2;
    QWidget window;window.setWindowTitle("Apollo - Pitch preview laboratory (private)");window.resize(1000,760);
    auto* layout=new QVBoxLayout(&window);
    auto* intro=new QLabel("Choose your pitch, aim, then press R2 / RT to lock and throw. You can let go after locking.\nApollo reads one timed route while you aim. R2 / RT confirms the cyan target; no second preview loop is needed. Private practice preview.");intro->setWordWrap(true);layout->addWidget(intro);
    auto* image=new QLabel("Read preview to open the game capture. Stop capture in the main Apollo window first.");image->setAlignment(Qt::AlignCenter);image->setMinimumSize(640,360);layout->addWidget(image,1);
    auto* captureStatus=new QLabel("Capture is off.");captureStatus->setWordWrap(true);layout->addWidget(captureStatus);
    auto* label=new QLineEdit(args.value("pitch-name"));label->setMaxLength(80);label->setPlaceholderText("Pitch / pitcher label for this local recording");layout->addWidget(label);
    auto* tuning=new QFormLayout;
    auto* drawing=new QDoubleSpinBox;drawing->setRange(.7,1.4);drawing->setSingleStep(.05);drawing->setDecimals(2);drawing->setValue(drawingScale);drawing->setSuffix(" x");drawing->setToolTip("Higher values draw more slowly. The final release time stays unchanged.");drawing->setEnabled(!automated);
    auto* release=new QSpinBox;release->setRange(-200,200);release->setSingleStep(10);release->setValue(releaseOffset);release->setSuffix(" ms");release->setToolTip("Negative releases earlier; positive releases later. Tune separately for the current pitch and pitcher.");release->setEnabled(!automated);
    tuning->addRow("Drawing duration",drawing);tuning->addRow("Release correction",release);layout->addLayout(tuning);
    auto* geometryStatus=new QLabel("Release target: waiting. In assisted mode, aim and press R2 / RT to lock, then let go while Apollo reads.");geometryStatus->setWordWrap(true);layout->addWidget(geometryStatus);
    auto* read=new QPushButton("Read pitch preview");layout->addWidget(read);
    auto* connect=new QPushButton("Connect Titan / select installed Pitch Lab slot 1");layout->addWidget(connect);
    auto* assistedMode=new QCheckBox("Manual assisted mode - lock aim with R2 / RT");assistedMode->setChecked(!automated||assistPractice);assistedMode->setEnabled(!automated);layout->addWidget(assistedMode);
    auto* enable=new QCheckBox("Enable pitching");layout->addWidget(enable);
    auto* pitch=new QPushButton(assistedMode->isChecked()?"Lock aim and pitch (R2 / RT)":"Pitch once (R3)");pitch->setEnabled(false);layout->addWidget(pitch);
    auto* stop=new QPushButton("STOP pitching");layout->addWidget(stop);
    auto* status=new QLabel("Output is off. Circle / B or manual right stick stops a pitch.");status->setWordWrap(true);layout->addWidget(status);
    auto* lastAttempt=new QLabel("Last attempt: none this session.");lastAttempt->setWordWrap(true);lastAttempt->setTextFormat(Qt::PlainText);layout->addWidget(lastAttempt);
    titan::NativeBridge bridge;practice::PreviewPitch engine;practice::AssistedPitch assist(engine);practice::ConfirmationTrigger confirmTrigger;QProcess reader;
    QThread diskThread;QObject diskWorker;diskWorker.moveToThread(&diskThread);diskThread.start();
    const auto writeOutput=[&](const QJsonObject& value){
        const auto path=args.value("reports")+"/output-status.json";
        if(args.value("reports").isEmpty())return;
        const auto bytes=QJsonDocument(value).toJson();
        QMetaObject::invokeMethod(&diskWorker,[path,bytes]{QSaveFile file(path);if(file.open(QIODevice::WriteOnly)){file.write(bytes);file.commit();}},Qt::QueuedConnection);
    };
    QByteArray buffer;QJsonObject currentProfile;bool trigger=false,selectSlot=false;quint64 selectingAt{};QImage lastImage;
    bool testStarted=false,testFinished=false,testSawActive=false,replaySignalled=false;quint64 testEnabledAt{};QJsonArray outputTrace,setupTrace;
    bool selectPitch=automated&&selectedButton;quint64 menuStart{},lastCapture{},lastGuide{},selectedAt{},aimStart{},assistCounter{},assistTestAt{},syntheticR2At{};
    QString expectedEpoch;bool profileEpochMatches=false,lockReady=false,prepareAssist=false,guideVisible=false;
    quint64 lockAt{};bool motionEventWritten=false;double motionLatencyMs=-1;
    QJsonArray assistInputTrace;quint64 inputTraceAt{};
    bool aimPending=automated&&(aimX||aimY);
    double initialLeftX{},initialLeftY{};
    const auto expected=[&]()->std::optional<titan::ActiveScriptMetadata>{auto r=bridge.activeScript();return r&&r->slot==1&&r->title=="Apollo Pitch Lab"&&r->author=="Apollo"&&r->majorVersion==1&&r->minorVersion==4?r:std::nullopt;};
    const auto send=[&](const practice::PitchStep& step){
        const auto r=expected();if(!r||step.packet.isEmpty()){bridge.clearFeedback();return false;}
        return bridge.submitFeedback(std::span(reinterpret_cast<const std::uint8_t*>(step.packet.constData()),step.packet.size()),bridge.monotonicNs()+20'000'000,r);
    };
    const auto finishTest=[&](bool complete,const QString& why){
        if(!automated||testFinished)return;testFinished=true;
        QSaveFile f(args.value("reports")+"/practice-result.json");if(f.open(QIODevice::WriteOnly)){
            f.write(QJsonDocument(QJsonObject{{"motionCompleted",once&&complete},{"observationCompleted",observeOnly&&complete},{"pitchLabel",label->text()},{"aimX",aimX},{"aimY",aimY},{"status",why},{"attemptStarted",testStarted},
                {"triggerSource",assistPractice?"synthetic R2 edge / same assisted state machine":"practice command"},{"physicalR2Verified",false},{"lockToMotionMs",motionLatencyMs},
                {"gameplayGradeVerified",false},{"samples",outputTrace},{"setupSamples",setupTrace},{"profile",currentProfile}}).toJson());f.commit();}
        QTimer::singleShot(5000,&app,&QCoreApplication::quit);
    };
    const auto disarm=[&](const QString& why){const bool wasAssisted=assist.running();prepareAssist=false;enable->setChecked(false);assist.enable(false);trigger=false;expectedEpoch.clear();profileEpochMatches=false;bridge.clearFeedback();send(engine.stop(why));status->setText(why);
        if(wasAssisted)lastAttempt->setText("Last attempt stopped: "+why);
        if(replaySignalled||wasAssisted){reader.write("reset\n");replaySignalled=false;}
        if(testStarted&&!testFinished)finishTest(false,why);
        writeOutput({{"active",false},{"status",why},{"atNs",qint64(bridge.monotonicNs())}});};
    const auto retune=[&]{disarm("Tuning changed; output off. Enable deliberately when the preview is ready.");currentProfile={};QString why;engine.configure({},why);};
    QObject::connect(drawing,&QDoubleSpinBox::valueChanged,&window,[&](double){retune();});
    QObject::connect(release,&QSpinBox::valueChanged,&window,[&](int){retune();});
    QObject::connect(label,&QLineEdit::editingFinished,&window,[&]{retune();reader.write("reset\n");});
    QObject::connect(assistedMode,&QCheckBox::toggled,&window,[&](bool on){retune();pitch->setText(on?"Lock aim and pitch (R2 / RT)":"Pitch once (R3)");});
    QObject::connect(read,&QPushButton::clicked,&window,[&]{
        if(smoke)return;disarm("Reading preview; controller output off.");
        if(reader.state()!=QProcess::NotRunning){reader.write("reset\n");currentProfile={};QString e;engine.configure({},e);return;}
        currentProfile={};QString e;engine.configure({},e);buffer.clear();
        QStringList command{"-u",args.value("reader"),"--report-dir",args.value("reports"),"--seconds",automated?"600":"21600"};
        if(automated)command<<"--record-test";
        reader.start(args.value("python"),command);
    });
    QObject::connect(&reader,&QProcess::readyReadStandardOutput,&window,[&]{
        buffer+=reader.readAllStandardOutput();if(buffer.size()>2*1024*1024){disarm("Preview buffer overflow.");reader.write("quit\n");buffer.clear();return;}
        while(buffer.contains('\n')){
            int end=buffer.indexOf('\n');const auto line=buffer.left(end);buffer.remove(0,end+1);
            QJsonParseError error;const auto doc=QJsonDocument::fromJson(line,&error);const auto o=doc.object();
            if(error.error!=QJsonParseError::NoError||o["schema"]!=1||!o["valid"].isBool()){disarm("Invalid preview message.");continue;}
            lastCapture=o["capturedNs"].toInteger();
            guideVisible=o["guideVisible"].toBool();if(guideVisible)lastGuide=lastCapture;
            profileEpochMatches=expectedEpoch.isEmpty()||o["epoch"].toString()==expectedEpoch;
            lockReady=profileEpochMatches&&o["lockReady"].toBool();
            auto p=o["profile"].toObject();
            if(!profileEpochMatches)p={};
            if(!p.isEmpty()){p["releaseOffsetMs"]=release->value();p["drawingScale"]=drawing->value();}
            // Never change a trajectory during a pitch. A changed/removed
            // profile requires deliberate enabling again.
            const bool profileChanged=p!=currentProfile;
            const bool keepAssist=assistedMode->isChecked()&&enable->isChecked()&&assist.phase()!=practice::AssistedPitch::Phase::Pitching;
            if(profileChanged){
                if(!aimPending&&!keepAssist)disarm("Preview profile updated; output off.");
                currentProfile=p;QString why;
                if(!engine.configure(p,why)&&!p.isEmpty()){
                    disarm("Read route rejected: "+why);finishTest(false,"Read route rejected: "+why);
                }
            }
            engine.observeTarget(o["target"].toArray());
            const auto target=o["target"].toArray();
            geometryStatus->setText(target.size()==2?QString("Release target: X %1, Y %2 | Motion %3 | %4").arg(target[0].toDouble(),0,'f',2).arg(target[1].toDouble(),0,'f',2).arg(p["motionId"].toString("learning")).arg(label->text()):"Release target missing or ambiguous; pitching stays off.");
            if(profileChanged&&!p.isEmpty()&&!args.value("reports").isEmpty()){
                const auto id=p["motionId"].toString();
                if(id.size()==12&&std::all_of(id.begin(),id.end(),[](QChar c){return c.isDigit()||(c>='a'&&c<='f');})){
                    const auto dir=args.value("reports")+"/library";QDir().mkpath(dir);
                    auto saved=p;saved["label"]=label->text();QSaveFile file(dir+"/"+id+".json");
                    if(file.open(QIODevice::WriteOnly)){file.write(QJsonDocument(saved).toJson());file.commit();}
                }
            }
            const auto point=o["point"].toArray();const bool neutral=point.size()==2&&std::hypot(point[0].toDouble(2),point[1].toDouble(2))<.12;
            engine.observe(o["capturedNs"].toInteger(),o["sequence"].toInteger(),bridge.monotonicNs(),o["valid"].toBool(),neutral);
            captureStatus->setText(o["status"].toString());
            const auto encoded=o["jpeg"].toString();if(!engine.active()&&!encoded.isEmpty()&&encoded.size()<400000){lastImage=QImage::fromData(QByteArray::fromBase64(encoded.toLatin1()));if(!lastImage.isNull())image->setPixmap(QPixmap::fromImage(lastImage).scaled(image->size(),Qt::KeepAspectRatio,Qt::SmoothTransformation));}
        }
    });
    QObject::connect(&reader,&QProcess::readyReadStandardError,&window,[&]{const auto e=reader.readAllStandardError();if(!e.isEmpty()){
        captureStatus->setText(QString::fromUtf8(e.right(1500)));
        if(!args.value("reports").isEmpty()){QFile file(args.value("reports")+"/reader-error.txt");if(file.open(QIODevice::Append)&&file.size()<65536)file.write(e.left(65536-file.size()));}
    }});
    QObject::connect(&reader,&QProcess::finished,&window,[&](int,QProcess::ExitStatus){disarm("Capture stopped. Read the preview again to resume.");});
    QObject::connect(&reader,&QProcess::errorOccurred,&window,[&](QProcess::ProcessError){disarm("Capture process could not start or stopped unexpectedly.");});
    QObject::connect(connect,&QPushButton::clicked,&window,[&]{if(smoke)return;disarm("Connecting Titan; output off.");bridge.connect();selectSlot=true;selectingAt=bridge.monotonicNs();});
    QObject::connect(enable,&QCheckBox::toggled,&window,[&](bool on){pitch->setEnabled(on);assist.enable(on&&assistedMode->isChecked());if(!on){trigger=false;bridge.clearFeedback();send(engine.stop("Pitching disabled."));}});
    QObject::connect(pitch,&QPushButton::clicked,&window,[&]{if(enable->isChecked())trigger=true;});
    QObject::connect(stop,&QPushButton::clicked,&window,[&]{disarm("Stopped. Enable deliberately for another test.");});
    QTimer timer;timer.setInterval(5);timer.setTimerType(Qt::PreciseTimer);
    QObject::connect(&timer,&QTimer::timeout,&window,[&]{
        const auto physical=bridge.status();const auto input=bridge.controllerInput();const auto now=bridge.monotonicNs();
        if(selectSlot){
            const auto directory=bridge.slotStatus();
            if(now-selectingAt>10'000'000'000){selectSlot=false;status->setText("Titan setup timed out. Prepare Apollo Pitch Lab v1.04 in slot 1.");}
            else if(directory.connected&&!directory.pending&&!directory.directory)(void)bridge.requestSlots();
            else if(directory.directory){const auto& s=(*directory.directory)[0];selectSlot=false;
                if(s.hasScript&&s.title=="Apollo Pitch Lab"&&s.author=="Apollo"&&s.majorVersion==1&&s.minorVersion==4)(void)bridge.activateSlot(1);
                else status->setText("Slot 1 needs the Apollo Pitch Lab v1.04 receiver. No slot was overwritten.");}
        }
        if(prepareAssist&&expected()&&input.connected&&lastCapture&&lastCapture<=now&&now-lastCapture<100'000'000){prepareAssist=false;enable->setChecked(true);}
        bool handsOff=physical.input.buttons==0;
        for(auto value:physical.input.sticks)handsOff=handsOff&&std::isfinite(value)&&std::abs(value)<.15;
        for(auto value:physical.input.triggers)handsOff=handsOff&&std::isfinite(value)&&value<.15;
        const bool preparedForTest=!preparedPractice||(engine.configured()&&!engine.neutralFresh(now));
        if(automated&&(selectPitch||aimPending)&&setupTrace.size()<1000)setupTrace.append(QJsonObject{{"atNs",qint64(now)},{"lx",physical.output.sticks[0]},{"ly",physical.output.sticks[1]},{"buttons",qint64(physical.output.buttons)}});
        if(selectPitch&&!testFinished&&expected()&&input.connected&&lastCapture&&lastCapture<=now&&now-lastCapture<100'000'000&&handsOff){
            if(!menuStart)menuStart=now;
            const auto elapsed=now-menuStart;
            if(!send(engine.menuPacket(elapsed>=90'000'000&&elapsed<190'000'000,selectedButton))){selectPitch=false;finishTest(false,"Pitch selection output rejected.");disarm("Pitch selection stopped.");return;}
            if(elapsed>=190'000'000){selectPitch=false;selectedAt=now;reader.write("reset\n");}
            return;
        }
        if(selectPitch)return;
        if(aimPending&&!testFinished){
            if(!expected()||!input.connected||!handsOff||!lastCapture||lastCapture>now||now-lastCapture>=100'000'000){if(aimStart){disarm("Aim paused; fresh capture and hands-off controller required.");finishTest(false,"Aim readiness lost.");}return;}
            if(selectedAt&&now-selectedAt<600'000'000)return;
            if(!aimStart)aimStart=now;
            const auto elapsed=now-aimStart;
            if(elapsed>29'000'000'000){finishTest(false,"Aim observation timed out after 29 seconds.");disarm("Aim timeout; output off.");return;}
            if(!send(engine.aimPacket(elapsed>=90'000'000,aimX,aimY))){finishTest(false,"Aim output rejected.");disarm("Aim stopped.");return;}
            if(assistPractice){
                if(elapsed>500'000'000&&lastGuide&&lastGuide<=now&&now-lastGuide<100'000'000&&preparedForTest){
                    aimPending=false;enable->setChecked(true);assistTestAt=now;
                }else return;
            }else if(elapsed>300'000'000&&engine.configured()&&engine.neutralFresh(now)){
                aimPending=false;
                if(once){engine.preparedAim();enable->setChecked(true);trigger=true;testStarted=true;}
                else {finishTest(true,"Observed the selected pitch and held location; no pitching output sent.");disarm("Observation complete; output off.");return;}
            }else return;
        }
        if(observeOnly&&!testFinished&&engine.configured()){
            finishTest(true,"One timed preview route recorded; no pitching output sent.");disarm("Observation complete; output off.");return;
        }
        if(assistPractice&&!assistTestAt&&!aimPending&&expected()&&input.connected&&lastGuide&&lastGuide<=now&&now-lastGuide<100'000'000&&preparedForTest){enable->setChecked(true);assistTestAt=now;}
        if(assistedMode->isChecked()&&enable->isChecked()){
            const bool uiIntent=trigger;
            const double rt=physical.input.triggers[1];
            const bool rtValid=practice::ConfirmationTrigger::valid(rt);
            const bool rtPressed=confirmTrigger.update(rt);
            practice::AssistInput request{now,input.receivedNs,lastCapture,lastGuide,input.connected&&expected().has_value(),
                rtPressed||trigger,!rtValid||physical.input.pressed(core::Button::East),profileEpochMatches&&lockReady,
                physical.input.sticks[0],physical.input.sticks[1],physical.input.sticks[2],physical.input.sticks[3],guideVisible};trigger=false;
            if(assistPractice&&assistTestAt){
                if(!syntheticR2At&&now-assistTestAt>=150'000'000&&assist.readyForIntent()&&guideVisible)syntheticR2At=now;
                request.confirm=syntheticR2At&&now-syntheticR2At<50'000'000;
                const bool holding=!syntheticR2At||now-syntheticR2At<60'000'000;
                request.lx=holding?aimX:0;request.ly=holding?aimY:0;request.cancel=request.cancel||!handsOff;
            }
            auto result=assist.tick(request);
            if(result.locked){assistInputTrace={};inputTraceAt=0;lastAttempt->setText("Current attempt: aim locked. Release the left stick and wait for the pitch.");}
            if((assist.running()||result.finished)&&(result.locked||result.finished||now-inputTraceAt>=10'000'000)){
                inputTraceAt=now;
                if(assistInputTrace.size()>=200)assistInputTrace.removeAt(0);
                assistInputTrace.append(QJsonObject{{"atNs",qint64(now)},{"inputNs",qint64(request.inputNs)},
                    {"lx",request.lx},{"ly",request.ly},{"rx",request.rx},{"ry",request.ry},{"rt",rt},
                    {"confirmed",request.confirm},{"cancel",request.cancel},{"profileReady",request.freshProfile},
                    {"locked",result.locked},{"active",result.output.active},{"finished",result.finished}});
            }
            if(result.finished)lastAttempt->setText(result.completed?"Last attempt: pitch motion completed. Check the game's result.":"Last attempt stopped: "+result.output.status);
            if(assist.phase()==practice::AssistedPitch::Phase::Ready&&guideVisible&&!result.output.packet.isEmpty()&&result.output.packet[5]==16)
                result.output.status=engine.configured()?"Pitch ready. Aim, then press R2 / RT to lock and throw.":"Learning this pitch while you aim. R2 / RT locks the position and waits for readiness.";
            // The synthetic test has no physical thumb holding this aim before
            // R2. Preserve its setup output until the simulated lock edge;
            // normal assisted mode continues to pass the user's real stick.
            if(assistPractice&&assistTestAt&&!syntheticR2At&&!result.output.packet.isEmpty()&&
               (result.output.packet[5]==0||result.output.packet[5]==16))result.output=engine.aimPacket(true,aimX,aimY);
            if(result.locked){lockAt=now;motionEventWritten=false;motionLatencyMs=-1;}
            const bool motionStarted=result.output.active&&!motionEventWritten;
            if(motionStarted){motionEventWritten=true;motionLatencyMs=double(now-lockAt)/1e6;}
            if((result.locked||result.finished||motionStarted)&&!args.value("reports").isEmpty()){
                const auto path=args.value("reports")+"/assist-last-event.json";
                const auto bytes=QJsonDocument(QJsonObject{{"atNs",qint64(now)},{"locked",result.locked},{"finished",result.finished},{"completed",result.completed},
                    {"trigger",assistPractice?"synthetic practice input":uiIntent?"preview button":"physical controller / assisted cycle"},
                    {"lockedX",assist.lockedX()},{"lockedY",assist.lockedY()},{"status",result.output.status},
                    {"motionStarted",motionStarted},{"lockToMotionMs",motionLatencyMs},
                    {"inputTrace",assistInputTrace}}).toJson();
                QMetaObject::invokeMethod(&diskWorker,[path,bytes]{QSaveFile f(path);if(f.open(QIODevice::WriteOnly)){f.write(bytes);f.commit();}},Qt::QueuedConnection);
            }
            if(result.locked){expectedEpoch=QString::number(++assistCounter);profileEpochMatches=lockReady=false;currentProfile={};reader.write(("lock:"+expectedEpoch+"\n").toUtf8());}
            else if(result.resetReader){expectedEpoch.clear();profileEpochMatches=lockReady=false;reader.write("reset\n");replaySignalled=false;}
            if(result.freezeReader){reader.write("replay\n");replaySignalled=true;}
            if(!result.output.packet.isEmpty()&&!send(result.output)){disarm("Titan rejected the assisted output; aim released.");finishTest(false,"Assisted output rejected.");return;}
            if(!result.output.status.isEmpty())status->setText(result.output.status);
            if(assistPractice&&!testFinished){
                if(result.output.active)testStarted=true;
                if(testStarted&&outputTrace.size()<1200)outputTrace.append(QJsonObject{{"atNs",qint64(now)},{"active",result.output.active},{"wantedX",result.output.x},{"wantedY",result.output.y},
                    {"actualX",physical.output.sticks[2]},{"actualY",physical.output.sticks[3]},{"actualLeftX",physical.output.sticks[0]},{"actualLeftY",physical.output.sticks[1]},{"outputSequence",qint64(physical.output.sequence)}});
                if(result.finished){finishTest(result.completed,result.output.status);enable->setChecked(false);}
            }
            static quint64 written{};if(now-written>100'000'000||result.finished||result.locked){written=now;writeOutput({{"active",result.output.active},{"aimLocked",assist.running()},{"status",status->text()},{"lastAttempt",lastAttempt->text()},{"lockedX",assist.lockedX()},{"lockedY",assist.lockedY()},{"atNs",qint64(now)}});}
            return;
        }
        if(once&&!assistPractice&&!testStarted&&!testFinished&&engine.configured()&&expected()&&input.connected&&handsOff){
            if(!enable->isChecked()){enable->setChecked(true);testEnabledAt=now;}
            if(now-testEnabledAt>100'000'000&&engine.neutralFresh(now)){trigger=true;testStarted=true;}
        }
        if(!enable->isChecked())return;
        const bool wasActive=engine.active();
        const bool manual=physical.input.pressed(core::Button::East)||std::any_of(physical.input.sticks.begin(),physical.input.sticks.end(),[](float v){return !std::isfinite(v);})||std::abs(physical.input.sticks[2])>.25||std::abs(physical.input.sticks[3])>.25||
            (wasActive&&std::hypot(physical.input.sticks[0]-initialLeftX,physical.input.sticks[1]-initialLeftY)>.2);
        const auto out=engine.step(now,input.connected&&expected().has_value(),true,trigger||physical.input.pressed(core::Button::RightStick),manual);trigger=false;
        if(out.active&&!wasActive){initialLeftX=physical.input.sticks[0];initialLeftY=physical.input.sticks[1];}
        if(out.active&&!replaySignalled){reader.write("replay\n");replaySignalled=true;}
        if(once&&testStarted&&!testFinished&&outputTrace.size()<1200){
            outputTrace.append(QJsonObject{{"atNs",qint64(now)},{"active",out.active},{"wantedX",out.x},{"wantedY",out.y},
                {"actualX",physical.output.sticks[2]},{"actualY",physical.output.sticks[3]},{"outputSequence",qint64(physical.output.sequence)}});
        }
        if(out.packet.isEmpty()||out.packet[5]==8){disarm(out.status);return;}
        if(!send(out)){disarm("Titan rejected output. Reconnect and verify slot 1.");return;}
        status->setText(out.status);
        if(once&&testStarted&&!testFinished){
            testSawActive=testSawActive||out.active;
            if(!out.active){finishTest(testSawActive,out.status);disarm("Practice attempt finished; output off while recording the result.");}
        }
        if(!args.value("reports").isEmpty()){
            static quint64 last{};if(now-last>100'000'000){last=now;writeOutput({{"active",out.active},{"status",out.status},{"x",out.x},{"y",out.y},{"atNs",qint64(now)}});}
        }
    });timer.start();
    QObject::connect(&app,&QCoreApplication::aboutToQuit,&window,[&]{disarm("Closed; output off.");bridge.disconnect();if(reader.state()!=QProcess::NotRunning){reader.write("quit\n");if(!reader.waitForFinished(1500)){reader.kill();reader.waitForFinished(1000);}}
        QMetaObject::invokeMethod(&diskWorker,[]{},Qt::BlockingQueuedConnection);diskThread.quit();diskThread.wait();});
    window.show();if(smoke)QTimer::singleShot(200,&app,&QCoreApplication::quit);
    if(automated||assistedLaunch){
        QDir().mkpath(args.value("reports"));
        QTimer::singleShot(400,&window,[&]{read->click();connect->click();prepareAssist=assistedLaunch;});
        if(automated)QTimer::singleShot(90000,&window,[&]{finishTest(false,"Practice readiness timed out.");disarm("Practice readiness timed out; output off.");});
    }
    return app.exec();
}
