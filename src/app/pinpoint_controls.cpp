#include "pinpoint_controls.h"
#include "cv/python_module.h"
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>
namespace apollo::app {
PinpointControls::PinpointControls(const QString& directory,licensing::AccountClient& account,output::Bridge& bridge,QWidget* parent)
 :QDialog(parent),account_(account),bridge_(bridge),settings_(directory+"/assisted-pitching.ini",QSettings::IniFormat),reports_(directory+"/assisted-pitching"){
    setWindowTitle("Apollo | Assisted Pitching");setObjectName("assistedPitching");resize(940,730);
    auto* layout=new QVBoxLayout(this);
    auto* intro=new QLabel("Choose a pitch and aim with the left stick. Press R1 / RB to lock the location and throw. You can let go after locking. R1 again, Circle / B or moving the right stick cancels.",this);intro->setWordWrap(true);layout->addWidget(intro);
    auto* scope=new QLabel("MLB The Show 26 ? Titan Two ? Uses your Auto Swing license",this);layout->addWidget(scope);
    image_=new QLabel("Start Assisted Pitching to read the live preview.",this);image_->setAlignment(Qt::AlignCenter);image_->setMinimumSize(560,315);image_->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Expanding);image_->setStyleSheet("background:#10151d;border-radius:8px;");layout->addWidget(image_,1);
    captureStatus_=new QLabel("Capture is off.",this);captureStatus_->setWordWrap(true);layout->addWidget(captureStatus_);
    auto* tuning=new QFormLayout;
    drawing_=new QDoubleSpinBox(this);drawing_->setObjectName("pitchDrawingScale");drawing_->setRange(.7,1.4);drawing_->setSingleStep(.05);drawing_->setDecimals(2);drawing_->setSuffix(" ?");drawing_->setValue(settings_.value("drawingScale",1.2).toDouble());
    release_=new QSpinBox(this);release_->setObjectName("pitchReleaseOffset");release_->setRange(-200,200);release_->setSingleStep(10);release_->setSuffix(" ms");release_->setValue(settings_.value("releaseOffsetMs",-50).toInt());
    drawing_->setToolTip("Higher draws more slowly without changing the final release time.");release_->setToolTip("Negative releases earlier; positive releases later. Adjust for your pitcher and capture setup.");
    tuning->addRow("Drawing duration",drawing_);tuning->addRow("Release correction",release_);layout->addLayout(tuning);
    auto* actions=new QHBoxLayout;start_=new QPushButton("Start Assisted Pitching",this);start_->setObjectName("pinpointSetup");start_->setAutoDefault(false);
    auto* stop=new QPushButton("Stop",this);stop->setObjectName("pinpointStop");stop->setAutoDefault(false);auto* close=new QPushButton("Close",this);close->setAutoDefault(false);
    actions->addWidget(start_);actions->addWidget(stop);actions->addStretch();actions->addWidget(close);layout->addLayout(actions);
    status_=new QLabel("Pitching is off.",this);status_->setObjectName("pinpointStatus");status_->setWordWrap(true);status_->setTextFormat(Qt::PlainText);layout->addWidget(status_);
    lastAttempt_=new QLabel("Last attempt: none this session.",this);lastAttempt_->setObjectName("pitchLastAttempt");lastAttempt_->setWordWrap(true);lastAttempt_->setTextFormat(Qt::PlainText);layout->addWidget(lastAttempt_);
    connect(start_,&QPushButton::clicked,this,[this]{start();});connect(stop,&QPushButton::clicked,this,[this]{disarm("Stopped. Start Assisted Pitching when ready.");});connect(close,&QPushButton::clicked,this,&QDialog::reject);
    const auto retune=[this]{disarm("Tuning saved. Start Assisted Pitching to use it.");settings_.setValue("drawingScale",drawing_->value());settings_.setValue("releaseOffsetMs",release_->value());settings_.sync();};
    connect(drawing_,&QDoubleSpinBox::valueChanged,this,[retune](double){retune();});connect(release_,&QSpinBox::valueChanged,this,[retune](int){retune();});
    connect(&reader_,&QProcess::readyReadStandardOutput,this,[this]{read();});
    connect(&reader_,&QProcess::readyReadStandardError,this,[this]{const auto e=reader_.readAllStandardError();if(!e.isEmpty())captureStatus_->setText(QString::fromUtf8(e.right(1500)));});
    connect(&reader_,&QProcess::errorOccurred,this,[this](QProcess::ProcessError){if(running_)disarm("Capture could not start. "+reader_.errorString());});
    connect(&reader_,&QProcess::finished,this,[this](int,QProcess::ExitStatus){if(running_)disarm("Capture stopped. Start Assisted Pitching again when ready.");});
    timer_.setInterval(5);timer_.setTimerType(Qt::PreciseTimer);connect(&timer_,&QTimer::timeout,this,[this]{tick();});
}
PinpointControls::~PinpointControls(){disarm("Pitching off.");if(reader_.state()!=QProcess::NotRunning&&!reader_.waitForFinished(1500)){reader_.kill();reader_.waitForFinished(1000);}}
void PinpointControls::openPractice(){
    if(owns_){show();raise();activateWindow();return;}
    if(bridge_.remoteSelected()){status_->setText("Assisted Pitching currently needs Titan Two. Select Titan Two in Connection first.");show();return;}
    owns_=true;if(takeOutput)takeOutput();show();raise();activateWindow();
}
void PinpointControls::done(int result){
    disarm("Pitching off.");const bool restore=owns_;owns_=false;
    if(restore&&returnOutput)returnOutput();QDialog::done(result);
}
void PinpointControls::disarm(const QString& reason){
    const bool attempted=running_;running_=preparing_=haveFrame_=false;timer_.stop();
    if(owns_){account_.stopAssistedPitch();bridge_.clearFeedback();if(cancelSetup)cancelSetup();}
    if(reader_.state()!=QProcess::NotRunning){reader_.write("quit\n");QTimer::singleShot(1500,&reader_,[this]{if(!running_&&reader_.state()!=QProcess::NotRunning)reader_.kill();});}
    buffer_.clear();start_->setEnabled(true);start_->setText("Start Assisted Pitching");status_->setText(reason);
    if(attempted)lastAttempt_->setText("Last session stopped: "+reason);
}
void PinpointControls::start(){
    if(!owns_||bridge_.remoteSelected()){status_->setText("Select Titan Two and reopen Assisted Pitching first.");return;}
    if(reader_.state()!=QProcess::NotRunning){status_->setText("The previous capture is closing. Try Start again in a moment.");return;}
    capture_=captureSetup?captureSetup():PitchCapture{};
    if(capture_.deviceIndex<0||capture_.device.isEmpty()||!cv::pythonModuleFile(capture_.reader)||!QFileInfo::exists(cv::pythonExecutableForModule(capture_.reader,capture_.python))){status_->setText("Select your capture card in Apollo. The pitching capture runtime must be installed.");return;}
    disarm("Checking Auto Swing access...");account_.selectProduct("auto-swing");
    account_.configureSwing({{"assisted_pitch",QJsonObject{{"drawingScale",drawing_->value()},{"releaseOffsetMs",release_->value()}}}});
    account_.requestSwingExecution();preparing_=true;prepareAt_=bridge_.monotonicNs();nextPrepare_=0;
    start_->setEnabled(false);start_->setText("Preparing Assisted Pitching...");timer_.start();
}
std::optional<titan::ActiveScriptMetadata> PinpointControls::receiver()const{
    if(bridge_.remoteSelected())return {};const auto r=bridge_.activeScript();
    return r&&r->slot==1&&r->title=="Apollo Assisted Pitch"&&r->author=="Apollo"&&r->majorVersion==1&&r->minorVersion==5?r:std::nullopt;
}
bool PinpointControls::send(const practice::PitchStep& out){
    const auto r=receiver();if(!r||out.packet.isEmpty())return false;
    return bridge_.submitFeedback(std::span(reinterpret_cast<const std::uint8_t*>(out.packet.constData()),out.packet.size()),bridge_.monotonicNs()+20'000'000ULL,r);
}
void PinpointControls::startReader(){
    QDir().mkpath(reports_);buffer_.clear();haveFrame_=false;readerAt_=bridge_.monotonicNs();running_=true;
    auto args=cv::pythonEntry(capture_.reader);args<<"--device"<<capture_.device<<"--device-index"<<QString::number(capture_.deviceIndex)<<"--width"<<QString::number(capture_.width)<<"--height"<<QString::number(capture_.height)<<"--fps"<<QString::number(capture_.fps)<<"--seconds"<<"21600"<<"--report-dir"<<reports_;
    const auto executable=cv::pythonExecutableForModule(capture_.reader,capture_.python);
    reader_.setWorkingDirectory(QFileInfo(executable).absolutePath());
    auto environment=QProcessEnvironment::systemEnvironment();environment.insert("PYTHONUNBUFFERED","1");reader_.setProcessEnvironment(environment);
    reader_.start(executable,args);status_->setText("Opening capture. Choose a pitch and aim; press R1 / RB when ready.");start_->setText("Assisted Pitching running");
}
void PinpointControls::read(){
    const auto bytes=reader_.readAllStandardOutput();if(!running_)return;buffer_+=bytes;
    if(buffer_.size()>2*1024*1024){disarm("Capture message exceeded its limit.");return;}
    // Use the newest observation, never replay a queue of stale video frames.
    QByteArray line;while(buffer_.contains('\n')){const auto end=buffer_.indexOf('\n');line=buffer_.left(end);buffer_.remove(0,end+1);}
    if(line.isEmpty())return;
    QJsonParseError parse;const auto doc=QJsonDocument::fromJson(line,&parse);
    if(parse.error!=QJsonParseError::NoError||!doc.isObject()){disarm("Invalid pitching capture message.");return;}
    const auto o=doc.object();const auto error=account_.observeAssistedPitch(o);
    if(!error.isEmpty()){disarm(error);return;}haveFrame_=true;captureStatus_->setText(o["status"].toString());
    const auto encoded=o["jpeg"].toString();if(!encoded.isEmpty()&&encoded.size()<400000){const auto frame=QImage::fromData(QByteArray::fromBase64(encoded.toLatin1()));if(!frame.isNull())image_->setPixmap(QPixmap::fromImage(frame).scaled(image_->size(),Qt::KeepAspectRatio,Qt::FastTransformation));}
}
void PinpointControls::tick(){
    if(!owns_)return;
    if(bridge_.remoteSelected()){disarm("Assisted Pitching requires Titan Two.");return;}
    const auto now=bridge_.monotonicNs();
    if(preparing_){
        if(now-prepareAt_>150'000'000'000){disarm("Setup timed out. Check Account and your Titan connection, then try again.");return;}
        if(now<nextPrepare_)return;nextPrepare_=now+200'000'000;
        const auto error=account_.swingExecutionError();
        if(!error.isEmpty()){status_->setText(error);if(!account_.executionPreparing())disarm(error);return;}
        if(!account_.swingOutputReady()){disarm(account_.swingConfigurationError());return;}
        const auto p=prepareTitan?prepareTitan():VisionPreparation{VisionPreparation::Failed,"Titan setup is unavailable."};
        status_->setText(p.detail);if(p.state==VisionPreparation::Failed){disarm(p.detail);return;}
        if(p.state==VisionPreparation::Ready){preparing_=false;startReader();}return;
    }
    if(!running_)return;
    const auto error=account_.swingExecutionError();
    if(!error.isEmpty()||account_.currentProduct()!="auto-swing"||!account_.swingOutputReady()){disarm(error.isEmpty()?"Assisted Pitching access ended. Start again after checking Account.":error);return;}
    if(!haveFrame_){if(now-readerAt_>15'000'000'000)disarm("Capture did not produce a frame. Check the selected card and close other capture apps.");return;}
    const auto input=bridge_.controllerInput();const auto physical=bridge_.status();
    if(!input.connected||!receiver()){disarm("Titan disconnected or its receiver changed. Start again to prepare slot 1.");return;}
    practice::AssistInput in{now,input.receivedNs,0,0,true,physical.input.pressed(core::Button::RightBumper),physical.input.pressed(core::Button::East),false,physical.input.sticks[0],physical.input.sticks[1],physical.input.sticks[2],physical.input.sticks[3],false};
    const auto result=account_.stepAssistedPitch(in);
    if(!result.readerCommand.isEmpty())reader_.write(result.readerCommand.toUtf8());
    if(result.step.locked)lastAttempt_->setText("Current attempt: aim locked. You can release the left stick.");
    if(result.step.finished)lastAttempt_->setText(result.step.completed?"Last attempt: pitch motion completed. Check the game's result.":"Last attempt stopped: "+result.step.output.status);
    if(!result.step.output.packet.isEmpty()&&!send(result.step.output)){disarm("Titan rejected output. Start again to prepare slot 1.");return;}
    if(!result.step.output.status.isEmpty())status_->setText(result.step.output.status);
}
}
