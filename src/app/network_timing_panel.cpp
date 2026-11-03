#include "network_timing_panel.h"
#include <QCryptographicHash>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHeaderView>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QNetworkInterface>
#include <QPushButton>
#include <QSaveFile>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QVBoxLayout>

namespace apollo::app {
NetworkTimingPanel::NetworkTimingPanel(const QString& directory,QWidget* parent,
    network::LatencyMonitor::Probe probe,network::LatencyMonitor::TrafficProbe traffic)
    :QWidget(parent),settings_(directory+"/netx.ini",QSettings::IniFormat),monitor_(std::move(probe),std::move(traffic)) {
    setObjectName("networkTimingPanel");setMinimumWidth(330);
    auto* outer=new QVBoxLayout(this);outer->setContentsMargins(0,0,0,0);
    auto* scroll=new QScrollArea;scroll->setWidgetResizable(true);scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);outer->addWidget(scroll);
    auto* body=new QWidget;scroll->setWidget(body);
    auto* layout=new QVBoxLayout(body);layout->setContentsMargins(12,12,12,12);layout->setSpacing(12);
    auto label=[&](const QString& text,const char* id){auto* v=new QLabel(text);v->setObjectName(id);v->setWordWrap(true);layout->addWidget(v);return v;};
    auto* title=label("NetX · Network timing","netxHeading");title->setProperty("role","heading");
    label("Monitor local traffic and network conditions. Experimental timing adjustments use your known-good shot calibration and stay off until you enable them.","netxIntro");
    auto* form=new QFormLayout;layout->addLayout(form);
    target_=new QLineEdit(settings_.value("target","1.1.1.1").toString());target_->setObjectName("netxTarget");
    target_->setPlaceholderText("IPv4 address");target_->setMaximumWidth(240);
    target_->setToolTip("One ICMP echo per second from this PC. 1.1.1.1 is a general internet check, not the game server. You can enter your router or a known responding endpoint.");
    form->addRow("Probe destination",target_);
    auto* adapterRow=new QHBoxLayout;trafficAdapter_=new QComboBox;trafficAdapter_->setObjectName("netxTrafficAdapter");
    trafficAdapter_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);trafficAdapter_->setMinimumContentsLength(14);
    adapterRow->addWidget(trafficAdapter_,1);refreshAdapters_=new QPushButton("Refresh");refreshAdapters_->setObjectName("netxRefreshAdapters");adapterRow->addWidget(refreshAdapters_);
    form->addRow("Traffic adapter",adapterRow);refreshAdapters();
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
    auto* trafficGroup=new QGroupBox("Traffic on the selected PC adapter");auto* trafficRows=new QFormLayout(trafficGroup);layout->addWidget(trafficGroup);
    auto trafficMetric=[&](const QString& text,const char* id){auto* v=new QLabel("—");v->setObjectName(id);v->setWordWrap(true);trafficRows->addRow(text,v);return v;};
    adapter_=trafficMetric("Adapter","netxAdapter");inbound_=trafficMetric("Inbound","netxInbound");outbound_=trafficMetric("Outbound","netxOutbound");
    packets_=trafficMetric("Packets per second (in / out)","netxPackets");interfaceErrors_=trafficMetric("Local discards / errors (interval)","netxInterfaceErrors");
    trafficScope_=label("", "netxTrafficStatus");
    label("Totals include other apps. Console traffic is visible only if it crosses this adapter. Mbps and packet rates are not one-way game delay; local discards are not game-packet loss.","netxTrafficScope");
    pipeline_=label("No live meter frames yet.","netxPipeline");
    label("Frame age already reduces Apollo's remaining release delay. Capture-card buffering, Titan-to-console delivery and server evaluation are not measured by these counters; no second frame-age or half-ping correction is added.","netxPipelineScope");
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
    apply_=new QPushButton("Apply suggested timing once");apply_->setObjectName("netxApplyTiming");calibration->addWidget(apply_);
    follow_=new QCheckBox("Follow calibrated timing (experimental)");follow_->setObjectName("netxFollowTiming");calibration->addWidget(follow_);
    follow_->setToolTip("Requires at least three marked good timings, a stable in-range fit and live vision. Maximum change is 25 ms from the timing when enabled. Changes use Apollo's next-shot setting path. Never turns on auto-release.");
    following_=new QLabel;following_->setObjectName("netxFollowingStatus");following_->setWordWrap(true);calibration->addWidget(following_);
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
        const auto adapterName=trafficAdapter_->currentData().toString();std::uint32_t index{};
        if(!adapterName.isEmpty()){
            const auto adapter=QNetworkInterface::interfaceFromName(adapterName);
            if(!adapter.isValid()||!adapter.flags().testFlag(QNetworkInterface::IsUp)){status_->setText("Selected traffic adapter is unavailable. Reconnect it or choose another adapter.");return;}
            index=adapter.index();
        }
        if(monitor_.start(address,index)){target_->setText(address);settings_.setValue("target",address);settings_.setValue("trafficAdapter",adapterName);settings_.sync();}refresh();
    });
    connect(refreshAdapters_,&QPushButton::clicked,this,&NetworkTimingPanel::refreshAdapters);
    connect(stop_,&QPushButton::clicked,this,[this]{stop();refresh();});
    connect(target_,&QLineEdit::textChanged,this,[this]{refresh();});
    connect(profile_,&QLineEdit::textChanged,this,[this]{settings_.setValue("profile",profile_->text());refresh();});
    connect(record_,&QPushButton::clicked,this,&NetworkTimingPanel::recordTiming);
    connect(clear_,&QPushButton::clicked,this,[this]{
        disableFollowing();
        const auto context=meterContext?meterContext():std::nullopt;if(!context)return;
        const auto key=profileKey(*context);QJsonArray keep;
        for(const auto& p:points_)if(p.toObject().value("key").toString()!=key)keep.append(p);
        points_=keep;savePoints();refresh();
    });
    connect(apply_,&QPushButton::clicked,this,&NetworkTimingPanel::applySuggestion);
    connect(follow_,&QCheckBox::toggled,this,[this](bool enabled){
        if(!enabled){follower_.disable();return;}
        const auto context=meterContext?meterContext():std::nullopt;
        if(!context||!context->liveReady||!applyMeterTiming||!follower_.enable(profileKey(*context).toStdString(),context->timingMs))disableFollowing();
        refresh();
    });
    connect(export_,&QPushButton::clicked,this,&NetworkTimingPanel::exportSamples);
    refreshTimer_.setInterval(500);connect(&refreshTimer_,&QTimer::timeout,this,&NetworkTimingPanel::refresh);refreshTimer_.start();refresh();
}
void NetworkTimingPanel::refreshAdapters(){
    const auto selected=trafficAdapter_->count()?trafficAdapter_->currentData().toString():settings_.value("trafficAdapter").toString();
    trafficAdapter_->clear();trafficAdapter_->addItem("Automatic (route to probe)",QString{});
    for(const auto& adapter:QNetworkInterface::allInterfaces()){
        if(adapter.flags().testFlag(QNetworkInterface::IsLoopBack))continue;
        trafficAdapter_->addItem(adapter.humanReadableName(),adapter.name());
    }
    auto index=trafficAdapter_->findData(selected);
    if(index<0){trafficAdapter_->addItem("Saved adapter unavailable",selected);index=trafficAdapter_->count()-1;}
    trafficAdapter_->setCurrentIndex(index);
    trafficAdapter_->setToolTip("Choose the PS5-facing USB Ethernet adapter to isolate that link while probing an internet address separately. Automatic shows all traffic on the probe's routed adapter.");
}
QString NetworkTimingPanel::profileKey(const MeterTimingContext& context)const {
    const auto snapshot=monitor_.snapshot();
    const auto adapter=snapshot.traffic.empty()?QString{}:QString::number(snapshot.traffic.back().interfaceId);
    const auto identity=QJsonDocument(QJsonArray{network::LatencyMonitor::validateTarget(target_->text()),profile_->text().trimmed(),context.profile,adapter}).toJson(QJsonDocument::Compact);
    return QString::fromLatin1(QCryptographicHash::hash(identity,QCryptographicHash::Sha256).toHex());
}
void NetworkTimingPanel::savePoints(){settings_.setValue("calibrations",QJsonDocument(points_).toJson(QJsonDocument::Compact));settings_.sync();}
void NetworkTimingPanel::disableFollowing(){follower_.disable();const QSignalBlocker blocker(follow_);follow_->setChecked(false);}
void NetworkTimingPanel::stop(){disableFollowing();monitor_.stop();}
void NetworkTimingPanel::applySuggestion(){
    disableFollowing();
    const auto snapshot=monitor_.snapshot();const auto context=meterContext?meterContext():std::nullopt;
    if(!snapshot.running||snapshot.stopping||!context||!context->liveReady||!applyMeterTiming)return;
    std::vector<network::CalibrationPoint> selected;const auto key=profileKey(*context);
    for(const auto& v:points_){const auto p=v.toObject();if(p.value("key").toString()==key)selected.push_back({p.value("rtt_ms").toDouble(),p.value("timing_ms").toInt()});}
    const auto advice=network::suggest(network::summarize(snapshot.samples,network::LatencyMonitor::nowMs()),selected,context->timingMs);
    if(advice.timingMs)applyMeterTiming(*advice.timingMs);
    refresh();
}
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
    trafficAdapter_->setEnabled(!snapshot.running);refreshAdapters_->setEnabled(!snapshot.running);
    export_->setEnabled(!snapshot.samples.empty());
    if(snapshot.running)status_->setText(QString("%1 · PC → %2\n%3").arg(snapshot.stopping?"Stopping":"Monitoring",snapshot.target,snapshot.detail));
    else if(!snapshot.samples.empty())status_->setText("Stopped. Values below are the last recording.");
    auto ms=[](const std::optional<double>& v){return v?QString::number(*v,'f',1)+" ms":QString("—");};
    rtt_->setText(ms(s.medianMs));variation_->setText(ms(s.variationMs));
    unanswered_->setText(s.unansweredPercent?QString("%1% (%2 / %3)").arg(*s.unansweredPercent,0,'f',1).arg(s.unanswered).arg(s.attempts):"—");
    quality_->setText(active?QString::fromStdString(s.reason):"Start monitoring to collect fresh measurements.");
    const auto now=network::LatencyMonitor::nowMs();
    const auto* traffic=snapshot.traffic.empty()?nullptr:&snapshot.traffic.back();
    const bool trafficFresh=active&&traffic&&traffic->atMs<=now&&now-traffic->atMs<=2500;
    adapter_->setText(snapshot.adapter.isEmpty()?"—":snapshot.adapter);
    const auto rates=trafficFresh?traffic->rates:std::nullopt;
    const auto bandwidth=[](double bytes){return QString("%1 Mbps (%2 KiB/s)").arg(bytes*8/1e6,0,'f',3).arg(bytes/1024,0,'f',1);};
    inbound_->setText(rates?bandwidth(rates->inboundBytesPerSecond):"—");outbound_->setText(rates?bandwidth(rates->outboundBytesPerSecond):"—");
    packets_->setText(rates?QString("%1 / %2").arg(rates->inboundPacketsPerSecond,0,'f',1).arg(rates->outboundPacketsPerSecond,0,'f',1):"—");
    interfaceErrors_->setText(rates?QString("%1 / %2 discards; %3 / %4 errors (in / out)").arg(rates->receivedDiscards).arg(rates->sentDiscards).arg(rates->receivedErrors).arg(rates->sentErrors):"—");
    trafficScope_->setText(!active?"Traffic sampling stopped.":rates?snapshot.trafficDetail:snapshot.trafficDetail+" Waiting for two fresh counter readings on the same adapter.");
    const auto context=meterContext?meterContext():std::nullopt;
    timing_->setText(context?QString("Current Green Meter timing: %1 ms").arg(context->timingMs):"Select Green Meter in Python to record or compare shot timings. Monitoring works with any script.");
    pipeline_->setText(context&&context->liveReady&&context->processingMs&&context->frameAgeMs?
        QString("Local meter pipeline: %1 ms processing; %2 ms from capture timestamp to this display sample.").arg(*context->processingMs,0,'f',1).arg(*context->frameAgeMs,0,'f',1):"No fresh live meter frames. Pipeline delay is unavailable.");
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
    const auto result=context?network::suggest(s,selected,follower_.enabled()?follower_.baseline():context->timingMs):network::Suggestion{};
    const bool ready=active&&context&&context->liveReady&&bool(applyMeterTiming);
    apply_->setEnabled(ready&&result.timingMs.has_value());
    follow_->setEnabled(ready&&(follower_.enabled()||(selected.size()>=3&&result.timingMs.has_value())));
    if(follower_.enabled()) {
        const auto next=follower_.next(key.toStdString(),context?context->timingMs:0,result,ready);
        if(next){if(applyMeterTiming(*next))follower_.applied(*next);else follower_.disable();}
        if(!follower_.enabled())disableFollowing();
    }
    following_->setText(follower_.enabled()?(result.timingMs?
        QString("Following this calibrated profile, within 25 ms of %1 ms. Changes apply to the next shot. Stop or a manual edit turns following off.").arg(follower_.baseline()):
        "Following paused: measurements are not reliable or outside the calibrated range. Keeping the last timing; no automatic change."):
        "Automatic timing is off. Following needs at least three marked good timings spanning 5 ms RTT, stable readings and live vision. Traffic rates alone never change timing.");
    if(!context)suggestion_->setText("No timing suggestion. Green Meter is not selected.");
    else if(!active)suggestion_->setText("No live suggestion while monitoring is stopped.");
    else {
        if(result.timingMs){const int delta=*result.timingMs-context->timingMs;
            suggestion_->setText(QString("Calibrated timing to test: %1 ms (%2 ms %3).%4\n%5")
                .arg(*result.timingMs).arg(std::abs(delta)).arg(delta<0?"earlier":delta>0?"later":"change")
                .arg(result.limited?" Limited to a 25 ms adjustment.":"").arg(QString::fromStdString(result.reason)));
        }else suggestion_->setText(QString::fromStdString(result.reason));
    }
}
void NetworkTimingPanel::exportSamples(){
    const auto snapshot=monitor_.snapshot();if(snapshot.samples.empty())return;
    const auto path=QFileDialog::getSaveFileName(this,"Export network timing","apollo-network-timing.csv","CSV (*.csv)");if(path.isEmpty())return;
    QByteArray csv="probe_target,age_ms,result,rtt_ms,interface_id,traffic_age_ms,inbound_bytes_per_second,outbound_bytes_per_second,inbound_packets_per_second,outbound_packets_per_second,inbound_discards,outbound_discards,inbound_errors,outbound_errors\r\n";const auto now=network::LatencyMonitor::nowMs();
    for(std::size_t i=0;i<snapshot.samples.size();++i){const auto& sample=snapshot.samples[i];
        csv+=QString("%1,%2,%3,%4").arg(snapshot.target).arg(now>=sample.atMs?now-sample.atMs:0)
        .arg(sample.state==network::ProbeState::Reply?"reply":sample.state==network::ProbeState::Unanswered?"unanswered":"probe_error")
        .arg(sample.state==network::ProbeState::Reply?QString::number(sample.rttMs,'f',1):QString{}).toUtf8();
        const auto* t=i<snapshot.traffic.size()?&snapshot.traffic[i]:nullptr;
        csv+=","+(t&&t->interfaceId?QByteArray::number(qulonglong(t->interfaceId)):QByteArray{})+","+(t?QByteArray::number(qulonglong(now>=t->atMs?now-t->atMs:0)):QByteArray{});
        if(t&&t->rates){const auto& r=*t->rates;for(double v:{r.inboundBytesPerSecond,r.outboundBytesPerSecond,r.inboundPacketsPerSecond,r.outboundPacketsPerSecond})csv+=","+QByteArray::number(v,'f',3);
            for(auto v:{r.receivedDiscards,r.sentDiscards,r.receivedErrors,r.sentErrors})csv+=","+QByteArray::number(qulonglong(v));
        }else csv+=",,,,,,,,";
        csv+="\r\n";
    }
    QSaveFile file(path);
    if(!file.open(QIODevice::WriteOnly)||file.write(csv)!=csv.size()||!file.commit())status_->setText("Could not save the measurements.");
}
}
