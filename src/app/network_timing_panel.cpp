#include "network_timing_panel.h"
#include <QCryptographicHash>
#include <QDateTime>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHeaderView>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSaveFile>
#include <QTableWidget>
#include <QVBoxLayout>

namespace apollo::app {
NetworkTimingPanel::NetworkTimingPanel(const QString& directory,QWidget* parent)
    :QWidget(parent),settings_(directory+"/netx.ini",QSettings::IniFormat) {
    setObjectName("networkTimingPanel");setMinimumWidth(330);
    auto* layout=new QVBoxLayout(this);layout->setContentsMargins(12,12,12,12);layout->setSpacing(12);
    auto label=[&](const QString& text,const char* id){auto* v=new QLabel(text);v->setObjectName(id);v->setWordWrap(true);layout->addWidget(v);return v;};
    auto* title=label("NetX · Network timing","netxHeading");title->setProperty("role","heading");
    label("Measure network conditions and compare timings you have tested. Suggestions never change Green Meter automatically.","netxIntro");
    auto* form=new QFormLayout;layout->addLayout(form);
    target_=new QLineEdit(settings_.value("target","1.1.1.1").toString());target_->setObjectName("netxTarget");
    target_->setPlaceholderText("IPv4 address");target_->setMaximumWidth(240);
    target_->setToolTip("One ICMP echo per second from this PC. 1.1.1.1 is a general internet check, not the game server. You can enter your router or a known responding endpoint.");
    form->addRow("Probe destination",target_);
    auto* buttons=new QHBoxLayout;layout->addLayout(buttons);
    start_=new QPushButton("Start monitoring");start_->setObjectName("netxStart");buttons->addWidget(start_);
    stop_=new QPushButton("Stop");stop_->setObjectName("netxStop");buttons->addWidget(stop_);buttons->addStretch();
    status_=label("Stopped. No measurements yet.","netxStatus");
    auto* metrics=new QGroupBox("Last 60 seconds");auto* rows=new QFormLayout(metrics);layout->addWidget(metrics);
    auto metric=[&](const QString& text,const char* id){auto* v=new QLabel("—");v->setObjectName(id);rows->addRow(text,v);return v;};
    rtt_=metric("Median round trip","netxRtt");variation_=metric("RTT variation (p95 − median)","netxVariation");
    unanswered_=metric("Unanswered probes","netxUnanswered");
    quality_=label("", "netxQuality");
    label("These are PC-to-destination probes, not PS5 game latency. Unanswered probes can mean filtering or rate limiting. They do not prove game-packet loss.","netxScope");
    auto* group=new QGroupBox("Green Meter timing suggestions");auto* calibration=new QVBoxLayout(group);layout->addWidget(group);
    auto* hint=new QLabel("After several good shots, mark the current timing as good. Repeat under different network conditions using the same shot and game settings.");hint->setWordWrap(true);calibration->addWidget(hint);
    auto* profileForm=new QFormLayout;calibration->addLayout(profileForm);
    profile_=new QLineEdit(settings_.value("profile","Default shot").toString());profile_->setObjectName("netxProfile");profile_->setMaxLength(80);
    profileForm->addRow("Shot profile",profile_);
    timing_=new QLabel;timing_->setObjectName("netxCurrentTiming");timing_->setWordWrap(true);calibration->addWidget(timing_);
    record_=new QPushButton("Mark current timing as good");record_->setObjectName("netxRecordTiming");calibration->addWidget(record_);
    pointsTable_=new QTableWidget(0,2);pointsTable_->setObjectName("netxCalibrations");
    pointsTable_->setHorizontalHeaderLabels({"Median RTT","Good timing"});pointsTable_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    pointsTable_->verticalHeader()->hide();pointsTable_->setEditTriggers(QAbstractItemView::NoEditTriggers);pointsTable_->setMaximumHeight(135);pointsTable_->setMinimumHeight(85);calibration->addWidget(pointsTable_);
    suggestion_=new QLabel; suggestion_->setObjectName("netxSuggestion");suggestion_->setWordWrap(true);calibration->addWidget(suggestion_);
    clear_=new QPushButton("Clear this calibration");clear_->setObjectName("netxClearCalibration");calibration->addWidget(clear_);
    export_=new QPushButton("Export recent measurements...");export_->setObjectName("netxExport");layout->addWidget(export_,0,Qt::AlignLeft);layout->addStretch();
    const auto saved=QJsonDocument::fromJson(settings_.value("calibrations").toByteArray()).array();
    for(const auto& v:saved){if(points_.size()>=100)break;const auto p=v.toObject();
        const auto r=p.value("rtt_ms");const auto t=p.value("timing_ms");
        if(p.value("key").isString()&&r.isDouble()&&t.isDouble()&&std::isfinite(r.toDouble())&&r.toDouble()>=0&&r.toDouble()<=750&&t.toInt()==t.toDouble()&&t.toInt()>=-350&&t.toInt()<=250)points_.append(p);
    }
    connect(start_,&QPushButton::clicked,this,[this]{
        const auto address=network::LatencyMonitor::validateTarget(target_->text());
        if(address.isEmpty()){status_->setText("Enter a single IPv4 address, for example 1.1.1.1.");return;}
        if(monitor_.start(address)){target_->setText(address);settings_.setValue("target",address);settings_.sync();}refresh();
    });
    connect(stop_,&QPushButton::clicked,this,[this]{stop();refresh();});
    connect(target_,&QLineEdit::textChanged,this,[this]{refresh();});
    connect(profile_,&QLineEdit::textChanged,this,[this]{settings_.setValue("profile",profile_->text());refresh();});
    connect(record_,&QPushButton::clicked,this,&NetworkTimingPanel::recordTiming);
    connect(clear_,&QPushButton::clicked,this,[this]{
        const auto context=meterContext?meterContext():std::nullopt;if(!context)return;
        const auto key=profileKey(*context);QJsonArray keep;
        for(const auto& p:points_)if(p.toObject().value("key").toString()!=key)keep.append(p);
        points_=keep;savePoints();refresh();
    });
    connect(export_,&QPushButton::clicked,this,&NetworkTimingPanel::exportSamples);
    refreshTimer_.setInterval(500);connect(&refreshTimer_,&QTimer::timeout,this,&NetworkTimingPanel::refresh);refreshTimer_.start();refresh();
}
QString NetworkTimingPanel::profileKey(const MeterTimingContext& context)const {
    const auto identity=QJsonDocument(QJsonArray{network::LatencyMonitor::validateTarget(target_->text()),profile_->text().trimmed(),context.profile}).toJson(QJsonDocument::Compact);
    return QString::fromLatin1(QCryptographicHash::hash(identity,QCryptographicHash::Sha256).toHex());
}
void NetworkTimingPanel::savePoints(){settings_.setValue("calibrations",QJsonDocument(points_).toJson(QJsonDocument::Compact));settings_.sync();}
void NetworkTimingPanel::recordTiming(){
    const auto snapshot=monitor_.snapshot();const auto s=network::summarize(snapshot.samples,network::LatencyMonitor::nowMs());
    const auto context=meterContext?meterContext():std::nullopt;
    if(!snapshot.running||snapshot.stopping||!s.reliable||!context||profile_->text().trimmed().isEmpty()||points_.size()>=100)return;
    points_.append(QJsonObject{{"key",profileKey(*context)},{"target",snapshot.target},{"shot_profile",profile_->text().trimmed()},
        {"rtt_ms",*s.medianMs},{"timing_ms",context->timingMs},{"time",QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)}});
    savePoints();refresh();
}
void NetworkTimingPanel::refresh(){
    const auto snapshot=monitor_.snapshot();const auto s=network::summarize(snapshot.samples,network::LatencyMonitor::nowMs());
    const bool active=snapshot.running&&!snapshot.stopping;
    start_->setEnabled(!snapshot.running);stop_->setEnabled(active);target_->setEnabled(!snapshot.running);
    export_->setEnabled(!snapshot.samples.empty());
    if(snapshot.running)status_->setText(QString("%1 · PC → %2\n%3").arg(snapshot.stopping?"Stopping":"Monitoring",snapshot.target,snapshot.detail));
    else if(!snapshot.samples.empty())status_->setText("Stopped. Values below are the last recording.");
    auto ms=[](const std::optional<double>& v){return v?QString::number(*v,'f',1)+" ms":QString("—");};
    rtt_->setText(ms(s.medianMs));variation_->setText(ms(s.variationMs));
    unanswered_->setText(s.unansweredPercent?QString("%1% (%2 / %3)").arg(*s.unansweredPercent,0,'f',1).arg(s.unanswered).arg(s.attempts):"—");
    quality_->setText(active?QString::fromStdString(s.reason):"Start monitoring to collect fresh measurements.");
    const auto context=meterContext?meterContext():std::nullopt;
    timing_->setText(context?QString("Current Green Meter timing: %1 ms").arg(context->timingMs):"Select Green Meter in Python to record or compare shot timings. Monitoring works with any script.");
    record_->setEnabled(active&&s.reliable&&context.has_value()&&!profile_->text().trimmed().isEmpty()&&points_.size()<100);
    std::vector<network::CalibrationPoint> selected;const auto key=context?profileKey(*context):QString{};
    for(const auto& v:points_){const auto p=v.toObject();if(!key.isEmpty()&&p.value("key").toString()==key)selected.push_back({p.value("rtt_ms").toDouble(),p.value("timing_ms").toInt()});}
    const auto tableKey=key+"/"+QString::number(points_.size());
    if(tableKey_!=tableKey) {
        tableKey_=tableKey;pointsTable_->setRowCount(static_cast<int>(selected.size()));
        for(int row=0;row<static_cast<int>(selected.size());++row){
            pointsTable_->setItem(row,0,new QTableWidgetItem(QString::number(selected[row].rttMs,'f',1)+" ms"));
            pointsTable_->setItem(row,1,new QTableWidgetItem(QString::number(selected[row].timingMs)+" ms"));
        }
    }
    clear_->setEnabled(!selected.empty());
    if(!context)suggestion_->setText("No timing suggestion. Green Meter is not selected.");
    else if(!active)suggestion_->setText("No live suggestion while monitoring is stopped.");
    else {
        const auto result=network::suggest(s,selected,context->timingMs);
        if(result.timingMs){const int delta=*result.timingMs-context->timingMs;
            suggestion_->setText(QString("Suggested timing to test: %1 ms (%2 ms %3).%4\n%5\nYour timing has not been changed.")
                .arg(*result.timingMs).arg(std::abs(delta)).arg(delta<0?"earlier":delta>0?"later":"change")
                .arg(result.limited?" Limited to a 25 ms adjustment.":"").arg(QString::fromStdString(result.reason)));
        }else suggestion_->setText(QString::fromStdString(result.reason));
    }
}
void NetworkTimingPanel::exportSamples(){
    const auto snapshot=monitor_.snapshot();if(snapshot.samples.empty())return;
    const auto path=QFileDialog::getSaveFileName(this,"Export network timing","apollo-network-timing.csv","CSV (*.csv)");if(path.isEmpty())return;
    QByteArray csv="probe_target,age_ms,result,rtt_ms\r\n";const auto now=network::LatencyMonitor::nowMs();
    for(const auto& sample:snapshot.samples)csv+=QString("%1,%2,%3,%4\r\n").arg(snapshot.target).arg(now>=sample.atMs?now-sample.atMs:0)
        .arg(sample.state==network::ProbeState::Reply?"reply":sample.state==network::ProbeState::Unanswered?"unanswered":"probe_error")
        .arg(sample.state==network::ProbeState::Reply?QString::number(sample.rttMs,'f',1):QString{}).toUtf8();
    QSaveFile file(path);
    if(!file.open(QIODevice::WriteOnly)||file.write(csv)!=csv.size()||!file.commit())status_->setText("Could not save the measurements.");
}
}
