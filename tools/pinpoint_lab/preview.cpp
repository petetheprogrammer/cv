#include "replay.h"
#include "titan/native_bridge.h"
#include <QApplication>
#include <QCheckBox>
#include <QCommandLineParser>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QImage>
#include <QLabel>
#include <QProcess>
#include <QPushButton>
#include <QSaveFile>
#include <QTimer>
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
                     {"practice-once","Explicitly perform one live practice pitch after reading two loops"},
                     {"select-four-seam","Send one bounded Cross/A press before the explicit practice test"},
                     {"release-offset-ms","Local release correction; negative is earlier (-200..200)","milliseconds","0"}});args.process(app);
    bool offsetValid=false;const int releaseOffset=args.value("release-offset-ms").toInt(&offsetValid);
    if(!offsetValid||releaseOffset < -200||releaseOffset > 200)return 2;
    const bool smoke=args.isSet("smoke-test");
    const bool once=args.isSet("practice-once")&&!smoke;
    QWidget window;window.setWindowTitle("Apollo - Pitch preview laboratory (private)");window.resize(1000,760);
    auto* layout=new QVBoxLayout(&window);
    auto* intro=new QLabel("Read the game's animated Pinpoint demonstration, then test one pitch through Titan Two.\nChoose and aim the pitch yourself. Relearn after changing pitch or pitcher. This is an unverified private experiment.");intro->setWordWrap(true);layout->addWidget(intro);
    auto* image=new QLabel("Read preview to open the game capture. Stop capture in the main Apollo window first.");image->setAlignment(Qt::AlignCenter);image->setMinimumSize(640,360);layout->addWidget(image,1);
    auto* captureStatus=new QLabel("Capture is off.");captureStatus->setWordWrap(true);layout->addWidget(captureStatus);
    auto* read=new QPushButton("Read pitch preview");layout->addWidget(read);
    auto* connect=new QPushButton("Connect Titan / select installed Pitch Lab slot 1");layout->addWidget(connect);
    auto* enable=new QCheckBox("Enable private pitching test");layout->addWidget(enable);
    auto* pitch=new QPushButton("Pitch once (R3)");pitch->setEnabled(false);layout->addWidget(pitch);
    auto* stop=new QPushButton("STOP pitching");layout->addWidget(stop);
    auto* status=new QLabel("Output is off. Circle / B or manual right stick stops a pitch.");status->setWordWrap(true);layout->addWidget(status);
    titan::NativeBridge bridge;practice::PreviewPitch engine;QProcess reader;
    QByteArray buffer;QJsonObject currentProfile;bool trigger=false,selectSlot=false;quint64 selectingAt{};QImage lastImage;
    bool testStarted=false,testFinished=false,testSawActive=false,replaySignalled=false;quint64 testEnabledAt{};QJsonArray outputTrace;
    bool selectPitch=once&&args.isSet("select-four-seam");quint64 menuStart{},lastCapture{};
    const auto expected=[&]()->std::optional<titan::ActiveScriptMetadata>{auto r=bridge.activeScript();return r&&r->slot==1&&r->title=="Apollo Pitch Lab"&&r->author=="Apollo"&&r->majorVersion==1&&r->minorVersion==0?r:std::nullopt;};
    const auto send=[&](const practice::PitchStep& step){
        const auto r=expected();if(!r||step.packet.isEmpty()){bridge.clearFeedback();return false;}
        return bridge.submitFeedback(std::span(reinterpret_cast<const std::uint8_t*>(step.packet.constData()),step.packet.size()),bridge.monotonicNs()+20'000'000,r);
    };
    const auto finishTest=[&](bool complete,const QString& why){
        if(!once||testFinished)return;testFinished=true;
        QSaveFile f(args.value("reports")+"/practice-result.json");if(f.open(QIODevice::WriteOnly)){
            f.write(QJsonDocument(QJsonObject{{"motionCompleted",complete},{"status",why},{"attemptStarted",testStarted},
                {"gameplayGradeVerified",false},{"samples",outputTrace},{"profile",currentProfile}}).toJson());f.commit();}
        QTimer::singleShot(5000,&app,&QCoreApplication::quit);
    };
    const auto disarm=[&](const QString& why){enable->setChecked(false);trigger=false;bridge.clearFeedback();send(engine.stop(why));status->setText(why);
        if(replaySignalled){reader.write("reset\n");replaySignalled=false;}
        if(testStarted&&!testFinished)finishTest(false,why);
        if(!args.value("reports").isEmpty()){QSaveFile f(args.value("reports")+"/output-status.json");if(f.open(QIODevice::WriteOnly)){f.write(QJsonDocument(QJsonObject{{"active",false},{"status",why},{"atNs",qint64(bridge.monotonicNs())}}).toJson());f.commit();}}};
    QObject::connect(read,&QPushButton::clicked,&window,[&]{
        if(smoke)return;disarm("Reading preview; controller output off.");
        if(reader.state()!=QProcess::NotRunning){reader.write("reset\n");currentProfile={};QString e;engine.configure({},e);return;}
        currentProfile={};QString e;engine.configure({},e);buffer.clear();
        QStringList command{"-u",args.value("reader"),"--report-dir",args.value("reports"),"--seconds","600"};
        if(once)command<<"--record-test";
        reader.start(args.value("python"),command);
    });
    QObject::connect(&reader,&QProcess::readyReadStandardOutput,&window,[&]{
        buffer+=reader.readAllStandardOutput();if(buffer.size()>2*1024*1024){disarm("Preview buffer overflow.");reader.write("quit\n");buffer.clear();return;}
        while(buffer.contains('\n')){
            int end=buffer.indexOf('\n');const auto line=buffer.left(end);buffer.remove(0,end+1);
            QJsonParseError error;const auto doc=QJsonDocument::fromJson(line,&error);const auto o=doc.object();
            if(error.error!=QJsonParseError::NoError||o["schema"]!=1||!o["valid"].isBool()){disarm("Invalid preview message.");continue;}
            lastCapture=o["capturedNs"].toInteger();
            auto p=o["profile"].toObject();
            if(!p.isEmpty())p["releaseOffsetMs"]=releaseOffset;
            // Never change a trajectory during a pitch. A changed/removed
            // profile requires deliberate enabling again.
            if(p!=currentProfile){disarm("Preview profile updated; output off.");currentProfile=p;QString why;engine.configure(p,why);}
            const auto point=o["point"].toArray();const bool neutral=point.size()==2&&std::hypot(point[0].toDouble(2),point[1].toDouble(2))<.12;
            engine.observe(o["capturedNs"].toInteger(),o["sequence"].toInteger(),bridge.monotonicNs(),o["valid"].toBool(),neutral);
            captureStatus->setText(o["status"].toString());
            const auto encoded=o["jpeg"].toString();if(!encoded.isEmpty()&&encoded.size()<400000){lastImage=QImage::fromData(QByteArray::fromBase64(encoded.toLatin1()));if(!lastImage.isNull())image->setPixmap(QPixmap::fromImage(lastImage).scaled(image->size(),Qt::KeepAspectRatio,Qt::SmoothTransformation));}
        }
    });
    QObject::connect(&reader,&QProcess::readyReadStandardError,&window,[&]{const auto e=reader.readAllStandardError();if(!e.isEmpty()){
        captureStatus->setText(QString::fromUtf8(e.right(1500)));
        if(!args.value("reports").isEmpty()){QFile file(args.value("reports")+"/reader-error.txt");if(file.open(QIODevice::Append)&&file.size()<65536)file.write(e.left(65536-file.size()));}
    }});
    QObject::connect(&reader,&QProcess::finished,&window,[&](int,QProcess::ExitStatus){disarm("Capture stopped. Read the preview again to resume.");});
    QObject::connect(&reader,&QProcess::errorOccurred,&window,[&](QProcess::ProcessError){disarm("Capture process could not start or stopped unexpectedly.");});
    QObject::connect(connect,&QPushButton::clicked,&window,[&]{if(smoke)return;disarm("Connecting Titan; output off.");bridge.connect();selectSlot=true;selectingAt=bridge.monotonicNs();});
    QObject::connect(enable,&QCheckBox::toggled,&window,[&](bool on){pitch->setEnabled(on);if(!on){trigger=false;bridge.clearFeedback();send(engine.stop("Pitching disabled."));}});
    QObject::connect(pitch,&QPushButton::clicked,&window,[&]{if(enable->isChecked())trigger=true;});
    QObject::connect(stop,&QPushButton::clicked,&window,[&]{disarm("Stopped. Enable deliberately for another test.");});
    QTimer timer;timer.setInterval(5);timer.setTimerType(Qt::PreciseTimer);
    QObject::connect(&timer,&QTimer::timeout,&window,[&]{
        const auto physical=bridge.status();const auto input=bridge.controllerInput();const auto now=bridge.monotonicNs();
        if(selectSlot){
            const auto directory=bridge.slotStatus();
            if(now-selectingAt>10'000'000'000){selectSlot=false;status->setText("Titan setup timed out. Prepare Apollo Pitch Lab v1.00 in slot 1.");}
            else if(directory.connected&&!directory.pending&&!directory.directory)(void)bridge.requestSlots();
            else if(directory.directory){const auto& s=(*directory.directory)[0];selectSlot=false;
                if(s.hasScript&&s.title=="Apollo Pitch Lab"&&s.author=="Apollo"&&s.majorVersion==1&&s.minorVersion==0)(void)bridge.activateSlot(1);
                else status->setText("Slot 1 needs the Apollo Pitch Lab v1.00 receiver. No slot was overwritten.");}
        }
        bool handsOff=physical.input.buttons==0;
        for(auto value:physical.input.sticks)handsOff=handsOff&&std::isfinite(value)&&std::abs(value)<.15;
        for(auto value:physical.input.triggers)handsOff=handsOff&&std::isfinite(value)&&value<.15;
        if(selectPitch&&!testFinished&&expected()&&input.connected&&lastCapture&&lastCapture<=now&&now-lastCapture<100'000'000&&handsOff){
            if(!menuStart)menuStart=now;
            const auto elapsed=now-menuStart;
            if(!send(engine.menuPacket(elapsed>=90'000'000&&elapsed<190'000'000))){selectPitch=false;finishTest(false,"Pitch selection output rejected.");disarm("Pitch selection stopped.");return;}
            if(elapsed>=190'000'000){selectPitch=false;reader.write("reset\n");}
            return;
        }
        if(selectPitch)return;
        if(once&&!testStarted&&!testFinished&&engine.configured()&&expected()&&input.connected&&handsOff){
            if(!enable->isChecked()){enable->setChecked(true);testEnabledAt=now;}
            if(now-testEnabledAt>100'000'000&&engine.neutralFresh(now)){trigger=true;testStarted=true;}
        }
        if(!enable->isChecked())return;
        const bool manual=physical.input.pressed(core::Button::East)||!std::isfinite(physical.input.sticks[2])||!std::isfinite(physical.input.sticks[3])||std::abs(physical.input.sticks[2])>.25||std::abs(physical.input.sticks[3])>.25;
        const auto out=engine.step(now,input.connected&&expected().has_value(),true,trigger||physical.input.pressed(core::Button::RightStick),manual);trigger=false;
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
            static quint64 last{};if(now-last>100'000'000){last=now;QSaveFile f(args.value("reports")+"/output-status.json");if(f.open(QIODevice::WriteOnly)){f.write(QJsonDocument(QJsonObject{{"active",out.active},{"status",out.status},{"x",out.x},{"y",out.y},{"atNs",qint64(now)}}).toJson());f.commit();}}
        }
    });timer.start();
    QObject::connect(&app,&QCoreApplication::aboutToQuit,&window,[&]{disarm("Closed; output off.");bridge.disconnect();if(reader.state()!=QProcess::NotRunning){reader.write("quit\n");if(!reader.waitForFinished(1500)){reader.kill();reader.waitForFinished(1000);}}});
    window.show();if(smoke)QTimer::singleShot(200,&app,&QCoreApplication::quit);
    if(once){
        QDir().mkpath(args.value("reports"));
        QTimer::singleShot(400,&window,[&]{read->click();connect->click();});
        QTimer::singleShot(90000,&window,[&]{finishTest(false,"Practice readiness timed out.");disarm("Practice readiness timed out; output off.");});
    }
    return app.exec();
}
