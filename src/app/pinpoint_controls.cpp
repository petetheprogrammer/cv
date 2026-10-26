#include "pinpoint_controls.h"
#include <QCheckBox>
#include <QCloseEvent>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
#include <QVBoxLayout>
#include <algorithm>

namespace apollo::app {
class PinpointCanvas final:public QWidget {
public:
    QImage frame;QRectF region;bool selecting{};QPointF origin;
    explicit PinpointCanvas(QWidget* p):QWidget(p){setMinimumSize(560,280);setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);}
    QRectF imageRect()const {auto size=frame.size();size.scale(this->size(),Qt::KeepAspectRatio);return QRectF((width()-size.width())/2.,(height()-size.height())/2.,size.width(),size.height());}
    QPointF normalized(QPointF p)const {const auto r=imageRect();return {std::clamp((p.x()-r.x())/std::max(1.,r.width()),0.,1.),std::clamp((p.y()-r.y())/std::max(1.,r.height()),0.,1.)};}
    void paintEvent(QPaintEvent*)override {QPainter p(this);p.fillRect(rect(),QColor("#111925"));if(frame.isNull()){p.setPen(Qt::white);p.drawText(rect(),Qt::AlignCenter,"Start capture in Apollo to see your pitching screen.");return;}const auto r=imageRect();p.drawImage(r,frame);p.setPen(QPen(QColor("#56d4c9"),2));p.drawRect(QRectF(r.x()+region.x()*r.width(),r.y()+region.y()*r.height(),region.width()*r.width(),region.height()*r.height()));}
    void mousePressEvent(QMouseEvent* e)override {if(selecting&&!frame.isNull()&&e->button()==Qt::LeftButton){origin=normalized(e->position());region={origin,QSizeF()};update();}}
    void mouseMoveEvent(QMouseEvent* e)override {if(selecting&&(e->buttons()&Qt::LeftButton)){region=QRectF(origin,normalized(e->position())).normalized();update();}}
};
PinpointControls::PinpointControls(const QString& directory,licensing::AccountClient& account,output::Bridge& bridge,QWidget* parent)
    :QDialog(parent),account_(account),bridge_(bridge),settings_(directory+"/pinpoint-practice.ini",QSettings::IniFormat){
    setWindowTitle("Pinpoint practice - MLB The Show 26");resize(780,780);
    auto* layout=new QVBoxLayout(this);
    auto* intro=new QLabel("Four-seam fastball / Titan Two\nChoose Pinpoint in the game, then select and aim your pitch. R3 performs one motion; Circle / B or moving the right stick stops it. Practice calibration is required for your pitcher and capture setup.",this);intro->setWordWrap(true);layout->addWidget(intro);
    auto* setup=new QPushButton("Connect Titan and prepare slot 1",this);setup->setObjectName("pinpointSetup");layout->addWidget(setup);
    canvas_=new PinpointCanvas(this);layout->addWidget(canvas_,1);
    auto* review=new QHBoxLayout;freeze_=new QPushButton("Freeze recent capture",this);freeze_->setObjectName("pinpointFreeze");history_=new QSlider(Qt::Horizontal,this);history_->setEnabled(false);review->addWidget(freeze_);review->addWidget(history_,1);layout->addLayout(review);
    auto* help=new QLabel("While pitching manually, watch the release marker. Freeze the capture, choose the frame at the desired release instant, then drag a small box around that marker. Keep the same pitcher, camera and capture resolution for this practice profile.",this);help->setWordWrap(true);layout->addWidget(help);
    auto* form=new QFormLayout;
    const auto spin=[&](const char* label,int min,int max,int value){auto* box=new QSpinBox(this);box->setRange(min,max);box->setValue(value);box->setSuffix(" ms");form->addRow(label,box);return box;};
    gesture_=spin("Upward gesture",100,1500,350);hold_=spin("Minimum hold",50,1000,100);release_=spin("Downward release",50,250,100);timeout_=spin("Cue timeout",1000,5000,4000);layout->addLayout(form);
    auto* save=new QPushButton("Save selected release cue and timing",this);save->setObjectName("pinpointSave");layout->addWidget(save);saved_=new QLabel(this);saved_->setWordWrap(true);layout->addWidget(saved_);
    arm_=new QCheckBox("Enable Pinpoint practice",this);arm_->setObjectName("pinpointArm");layout->addWidget(arm_);
    auto* actions=new QHBoxLayout;pitch_=new QPushButton("Pitch once (R3)",this);pitch_->setObjectName("pinpointPitch");pitch_->setEnabled(false);auto* stop=new QPushButton("Stop",this);auto* close=new QPushButton("Close pitching",this);actions->addWidget(pitch_);actions->addWidget(stop);actions->addWidget(close);layout->addLayout(actions);
    status_=new QLabel("Pitching is off.",this);status_->setObjectName("pinpointStatus");status_->setWordWrap(true);layout->addWidget(status_);
    profile_=QJsonDocument::fromJson(settings_.value("profile").toByteArray()).object();
    mlb::PinpointProfile checked;QString error;
    if(mlb::PinpointProfile::read({{"pinpoint_profile",profile_}},checked,error)){
        gesture_->setValue(checked.gestureMs);hold_->setValue(checked.minimumHoldMs);release_->setValue(checked.releaseMs);timeout_->setValue(checked.timeoutMs);canvas_->region=checked.cueRect;saved_->setText("Saved practice cue loaded. Confirm the same pitcher and capture setup before enabling.");
    }else{profile_={};saved_->setText("No release cue saved yet.");}
    connect(setup,&QPushButton::clicked,this,[this]{if(!owns_)return;disarm("Preparing Titan slot 1...");preparing_=true;nextPrepare_=0;account_.requestSwingExecution();});
    connect(freeze_,&QPushButton::clicked,this,[this]{disarm("Pitching off while reviewing capture.");frozen_=!frozen_;canvas_->selecting=frozen_;history_->setEnabled(frozen_&&!frames_.empty());freeze_->setText(frozen_?"Return to live capture":"Freeze recent capture");if(frozen_&&!frames_.empty()){history_->setRange(0,int(frames_.size())-1);history_->setValue(history_->maximum());canvas_->frame=QImage::fromData(frames_.back());canvas_->update();}});
    connect(history_,&QSlider::valueChanged,this,[this](int i){if(frozen_&&i>=0&&i<int(frames_.size())){canvas_->frame=QImage::fromData(frames_[i]);canvas_->update();}});
    connect(save,&QPushButton::clicked,this,[this]{saveCue();});
    for(auto* spin:{gesture_,hold_,release_,timeout_})connect(spin,qOverload<int>(&QSpinBox::valueChanged),this,[this]{disarm("Timing changed. Save the practice profile before enabling.");arm_->setEnabled(false);});
    connect(arm_,&QCheckBox::toggled,this,[this](bool on){uiTrigger_=false;pitch_->setEnabled(on);if(on){if(!owns_){disarm("Open pitching with Titan Two selected first.");return;}frozen_=false;canvas_->selecting=false;history_->setEnabled(false);freeze_->setText("Freeze recent capture");configure();}else if(owns_){bridge_.clearFeedback();send(account_.stepPinpoint({bridge_.monotonicNs(),false,false}));}});
    connect(pitch_,&QPushButton::clicked,this,[this]{if(arm_->isChecked())uiTrigger_=true;});
    connect(stop,&QPushButton::clicked,this,[this]{disarm("Stopped. Enable pitching again when ready.");});connect(close,&QPushButton::clicked,this,[this]{reject();});
    timer_.setInterval(8);timer_.setTimerType(Qt::PreciseTimer);connect(&timer_,&QTimer::timeout,this,[this]{tick();});
}
void PinpointControls::configure(){account_.configureSwing({{"pinpoint_profile",profile_}});if(!lastImage_.isNull())account_.observePinpoint(lastImage_,lastImageNs_,previewSequence_);}
void PinpointControls::openPractice(){
    if(owns_){show();raise();return;}
    if(bridge_.remoteSelected()){status_->setText("This Pinpoint preview needs Titan Two. Select Titan Two in Connection first.");show();return;}
    if(takeOutput)takeOutput();owns_=true;uiTrigger_=false;previewSequence_=0;lastImage_={};lastImageNs_=0;frames_.clear();frozen_=false;canvas_->selecting=false;history_->setEnabled(false);freeze_->setText("Freeze recent capture");account_.selectProduct("auto-swing");configure();account_.requestSwingExecution();timer_.start();show();raise();
}
void PinpointControls::done(int result){
    disarm("Pitching off.");preparing_=false;if(cancelSetup)cancelSetup();timer_.stop();const bool restore=owns_;owns_=false;
    if(restore&&returnOutput)returnOutput();QDialog::done(result);
}
void PinpointControls::disarm(const QString& reason){arm_->setChecked(false);pitch_->setEnabled(false);uiTrigger_=false;status_->setText(reason);}
std::optional<titan::ActiveScriptMetadata> PinpointControls::receiver()const{
    if(bridge_.remoteSelected())return {};const auto r=bridge_.activeScript();
    return r&&r->slot==1&&r->title=="Apollo Pinpoint"&&r->author=="Apollo"&&r->majorVersion==1&&r->minorVersion==0?r:std::nullopt;
}
bool PinpointControls::send(const mlb::PinpointOutput& out){
    const auto r=receiver();if(!r||out.packet.isEmpty()){bridge_.clearFeedback();return false;}
    if(!bridge_.submitFeedback(std::span(reinterpret_cast<const std::uint8_t*>(out.packet.constData()),out.packet.size()),bridge_.monotonicNs()+20'000'000ULL,r)){bridge_.clearFeedback();return false;}
    return true;
}
void PinpointControls::offerFrame(const cv::FrameResult& frame){
    if(!owns_||frame.previewJpeg.isEmpty()||frame.previewSequence<=previewSequence_)return;
    previewSequence_=frame.previewSequence;const auto nowMs=cv::WorkerHost::monotonicMs();
    if(!frame.previewCapturedMs||frame.previewCapturedMs>nowMs||nowMs-frame.previewCapturedMs>=150)return;
    const auto image=QImage::fromData(frame.previewJpeg);if(image.isNull())return;
    if(!frozen_){frames_.push_back(frame.previewJpeg);if(frames_.size()>90)frames_.pop_front();canvas_->frame=image;canvas_->update();}
    const auto now=bridge_.monotonicNs();const auto age=(nowMs-frame.previewCapturedMs)*1'000'000ULL;
    if(age<now){lastImage_=image;lastImageNs_=now-age;account_.observePinpoint(image,lastImageNs_,frame.previewSequence);}
}
void PinpointControls::saveCue(){
    if(!owns_)return;
    disarm("Saving practice calibration...");
    if(!frozen_||canvas_->frame.isNull()){status_->setText("Freeze a recent frame and select the release indicator first.");return;}
    const auto r=canvas_->region;const auto& image=canvas_->frame;
    const QRect pixels(int(r.x()*image.width()),int(r.y()*image.height()),int(r.width()*image.width()),int(r.height()*image.height()));
    if(!image.rect().contains(pixels)||pixels.width()<3||pixels.height()<3){status_->setText("Drag a box around the release indicator.");return;}
    const auto cue=image.copy(pixels).scaled(32,32,Qt::IgnoreAspectRatio,Qt::SmoothTransformation).convertToFormat(QImage::Format_RGB888);
    QByteArray rgb;for(int row=0;row<32;++row)rgb.append(reinterpret_cast<const char*>(cue.constScanLine(row)),96);
    QJsonObject p{{"schema",1},{"game","mlb26"},{"pitch","four-seam"},{"transport","titan"},{"gestureMs",gesture_->value()},{"minimumHoldMs",hold_->value()},{"releaseMs",release_->value()},{"timeoutMs",timeout_->value()},{"captureWidth",image.width()},{"captureHeight",image.height()},
        {"cueRect",QJsonArray{r.x(),r.y(),r.width(),r.height()}},{"cueRgb",QString::fromLatin1(rgb.toBase64())}};
    mlb::PinpointProfile checked;QString error;if(!mlb::PinpointProfile::read({{"pinpoint_profile",p}},checked,error)){status_->setText(error);return;}
    profile_=p;settings_.setValue("profile",QJsonDocument(p).toJson(QJsonDocument::Compact));settings_.sync();configure();arm_->setEnabled(true);
    saved_->setText(settings_.status()==QSettings::NoError?"Practice cue and timing saved on this PC.":"Profile works this session but could not be saved to disk.");status_->setText("Return to live capture, prepare Titan, then enable pitching for a practice test.");
}
void PinpointControls::tick(){
    if(!owns_)return;
    if(bridge_.remoteSelected()){disarm("Pinpoint practice requires Titan Two.");return;}
    if(preparing_){
        const auto now=static_cast<qint64>(bridge_.monotonicNs()/1'000'000);if(now<nextPrepare_)return;nextPrepare_=now+200;
        const auto error=account_.swingExecutionError();if(!error.isEmpty()){status_->setText(error);if(!account_.executionPreparing())preparing_=false;return;}
        if(prepareTitan){const auto p=prepareTitan();status_->setText(p.detail);if(p.state!=VisionPreparation::Pending){preparing_=false;if(p.state==VisionPreparation::Ready)status_->setText("Titan is ready. Capture and save your release cue, then enable practice.");}}return;
    }
    if(!arm_->isChecked())return;
    const auto error=account_.swingExecutionError();if(!error.isEmpty()||account_.currentProduct()!="auto-swing"||!account_.swingOutputReady()){disarm(error.isEmpty()?account_.swingConfigurationError():error);return;}
    const auto input=bridge_.controllerInput();const auto r=receiver();
    const auto trigger=bridge_.aimHold(static_cast<unsigned>(core::Button::RightStick));
    const auto cancel=bridge_.aimHold(static_cast<unsigned>(core::Button::East));
    mlb::PinpointInput command{bridge_.monotonicNs(),input.connected&&r.has_value(),true,trigger.held||uiTrigger_,cancel.held,input.sticks[2],input.sticks[3]};uiTrigger_=false;
    const auto out=account_.stepPinpoint(command);const bool queued=send(out);if(out.packet.isEmpty()||static_cast<unsigned char>(out.packet[5])==8)disarm(out.status);
    else if(!queued)disarm("Titan did not accept the command. Check the connection and prepare slot 1 again.");
    else if(status_->text()!=out.status)status_->setText(out.status);
}
}
