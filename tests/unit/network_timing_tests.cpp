#include "network/latency_monitor.h"
#include "app/network_timing_panel.h"
#include "app/network_latency_chart.h"
#include <QApplication>
#include <QElapsedTimer>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTemporaryDir>
#include <QCheckBox>
#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QTabWidget>
#include <QScrollArea>
#include <QScrollBar>
#include <QDir>
#include <QFontDatabase>
#include <atomic>
#include <future>
#include <iostream>
#include <limits>

using namespace apollo::network;
namespace {
int checks{};
void check(bool value,const char* text){++checks;if(!value){std::cerr<<"FAIL: "<<text<<'\n';std::exit(1);}}
template<class F>bool waitFor(F done,int timeoutMs=2000){QElapsedTimer t;t.start();while(t.elapsed()<timeoutMs){QApplication::processEvents();if(done())return true;std::this_thread::sleep_for(std::chrono::milliseconds(10));}return false;}
std::vector<Sample> steady(){std::vector<Sample>s;for(unsigned i=0;i<20;++i)s.push_back({50'000-i*1000,ProbeState::Reply,40});return s;}
}
int main(int argc,char** argv){
    qputenv("QT_QPA_PLATFORM","offscreen");QApplication app(argc,argv);app.setStyle("Fusion");
#ifdef Q_OS_WIN
    // Offscreen has no Windows font discovery. Test the actual Apollo typeface,
    // rather than replacement-square metrics that cannot represent its layout.
    check(QFontDatabase::addApplicationFont(qEnvironmentVariable("WINDIR")+"/Fonts/segoeui.ttf")>=0,"Windows UI fixture loads Apollo's actual font without changing system fonts");
    app.setFont(QFont("Segoe UI",9));
#endif
    {
        using apollo::app::latencyTrace;
        const std::vector<Sample> samples{{30'000,ProbeState::Reply,9},
            {31'000,ProbeState::Reply,10},{32'000,ProbeState::Unanswered,0},
            {33'000,ProbeState::Reply,12},{34'000,ProbeState::Reply,11},
            {38'000,ProbeState::Reply,14},{39'000,ProbeState::Reply,std::numeric_limits<double>::quiet_NaN()},
            {40'000,ProbeState::Reply,0},{41'000,ProbeState::Error,0},{42'000,ProbeState::Reply,16},
            {43'000,ProbeState::Reply,800},{50'001,ProbeState::Reply,99}};
        const auto lines=latencyTrace(samples,50'000);
        check(lines.size()==5&&lines[0].size()==2&&lines[1].size()==2,"Latency graph breaks the line at unanswered probes, invalid samples and long gaps");
        check(lines[0][0].secondsAgo==20&&lines[0][0].rttMs==9&&lines[3][0].rttMs==0,"Chart preserves measured timestamps and true zero replies without fabricating a baseline");
        check(latencyTrace(samples,120'000).empty(),"Expired chart samples disappear from the sixty-second window");
        check(latencyTrace({{50'000,ProbeState::Unanswered,0}},50'000).empty(),"A timeout cannot become a zero-millisecond line");
        check(latencyTrace({{50'000,ProbeState::Reply,1},{49'000,ProbeState::Reply,2}},50'000).size()==2,"Reversed sample clocks do not draw a misleading connecting segment");
    }
    const auto stable=summarize(steady(),50'000);
    check(stable.reliable&&stable.medianMs==40&&stable.variationMs==0&&stable.unansweredPercent==0,"Real reply statistics produce a stable median and explicitly defined RTT variation");
    check(!summarize({},50'000).medianMs,"An empty recording never invents zero latency");
    auto samples=steady();samples.resize(9);check(!summarize(samples,50'000).reliable,"Calibration waits for ten replies");
    check(!summarize(steady(),53'000).reliable,"Stale successful readings cannot drive suggestions");
    check(!summarize(steady(),120'000).medianMs,"Samples older than 60 seconds disappear");
    samples=steady();samples[0].atMs=51'000;check(summarize(samples,50'000).replies==19,"Future timestamps are excluded");
    samples=steady();samples[0].rttMs=std::numeric_limits<double>::quiet_NaN();check(!summarize(samples,50'000).reliable,"Invalid RTTs are errors, never valid latency");
    samples=steady();for(int i=0;i<3;++i)samples[i].state=ProbeState::Unanswered;
    auto loss=summarize(samples,50'000);check(!loss.reliable&&loss.unansweredPercent==15,"High unanswered-probe rate pauses advice");
    samples=steady();samples[0].state=ProbeState::Error;auto error=summarize(samples,50'000);
    check(!error.reliable&&error.errors==1&&error.unanswered==0,"Local probe errors are not mislabeled packet loss");
    samples=steady();samples[0].rttMs=100;samples[1].rttMs=100;
    auto jitter=summarize(samples,50'000);check(!jitter.reliable&&jitter.variationMs==60,"High p95-minus-median variation pauses advice");
    check(!suggest(stable,{},-80).timingMs,"No fabricated timing without user calibration");
    check(!suggest(stable,{{40,-80},{42,-82}},-80).timingMs,"Nearly equal latency points cannot estimate a response slope");
    const std::vector<CalibrationPoint> points{{30,-70},{50,-90}};
    auto recommendation=suggest(stable,points,-75);
    check(recommendation.timingMs==-80&&!recommendation.limited,"Interpolation uses the user's measured timings and sign");
    auto positive=suggest(stable,{{30,-90},{50,-70}},-75);
    check(positive.timingMs==-80,"Calibration can represent either timing direction rather than assuming half the RTT");
    auto outside=stable;outside.medianMs=51;check(!suggest(outside,points,-75).timingMs,"No extrapolation beyond tested network conditions");
    check(!suggest(stable,{{30,-120},{50,-20}},-75).timingMs,"Implausibly large response is rejected");
    check(!suggest(stable,{{30,-70},{40,-120},{50,-90}},-75).timingMs,"Conflicting shot observations suppress suggestions");
    auto limited=suggest(stable,points,0);check(limited.timingMs==-25&&limited.limited,"A suggestion is limited to a 25 ms change");
    check(!suggest(stable,points,900).timingMs,"Out-of-range current settings do not enter clamping math");
    check(suggest(stable,{{30,-350},{50,-330}},-350).timingMs==-340,"Early timing calibration supports the full Green Meter range");
    check(!suggest(stable,points,-351).timingMs,"Current timing below the early limit is rejected");
    check(!suggest(stable,{{30,-351},{50,-331}},-350).timingMs,"Calibration below the early limit is rejected");
    check(!suggest(loss,points,-80).timingMs,"Unreliable observations suppress a previously usable calibration");
    {
        TrafficCounters before{1000,7,1000,2000,10,20,1,2,3,4},after{3000,7,9000,6000,50,40,2,4,4,6};
        const auto rates=trafficRates(before,after);
        check(rates&&rates->inboundBytesPerSecond==4000&&rates->outboundBytesPerSecond==2000&&rates->inboundPacketsPerSecond==20&&rates->outboundPacketsPerSecond==10,"Traffic uses actual counter intervals for both directions, independently of ping");
        check(rates->receivedDiscards==1&&rates->sentDiscards==2&&rates->receivedErrors==1&&rates->sentErrors==2,"Local discard/error deltas are separate from unanswered game probes");
        auto changed=after;changed.interfaceId=8;check(!trafficRates(before,changed),"Adapter changes never spike throughput");
        changed=after;changed.atMs=before.atMs;check(!trafficRates(before,changed),"Zero intervals do not create infinite rates");
        changed=after;changed.atMs=999;check(!trafficRates(before,changed),"Reversed clocks do not produce throughput");
        changed=after;changed.atMs=6001;check(!trafficRates(before,changed),"Long sampling gaps warm up again");
        changed=after;changed.sentBytes=100;check(!trafficRates(before,changed),"A driver counter reset is unavailable, not a massive download");
        changed=after;changed.receivedDiscards=0;check(!trafficRates(before,changed),"Error counter resets invalidate the whole interval");
        changed=before;changed.atMs+=1000;check(trafficRates(before,changed)->inboundBytesPerSecond==0,"Two real unchanged readings can establish zero traffic");
    }
    {
        TimingFollower follow;check(!follow.enabled(),"Automatic adjustment is opt-in per session");
        check(!follow.enable("",0)&&!follow.enable("capture",-351),"Following refuses unknown profiles and invalid baselines");
        check(follow.enable("capture/titan/release42",0),"A calibrated profile anchors its current timing");
        auto next=follow.next("capture/titan/release42",0,{-80,false,"fixture"},true);
        check(next==-25,"Even large advice remains within 25 ms of the enable baseline");follow.applied(*next);
        check(!follow.next("capture/titan/release42",-25,{-80,false,"fixture"},true),"Repeated suggestions cannot ratchet another 25 ms away");
        check(!follow.next("capture/titan/release42",-25,{},true)&&follow.enabled(),"Missing or unstable advice holds the last setting without fabricating an offset");
        check(follow.next("capture/titan/release42",-25,{12,false,"fixture"},true)==12,"In-range calibrated timing can move either direction");
        check(!follow.next("capture/titan/release42",-24,{-20,false,"fixture"},true)&&!follow.enabled(),"Manual edits disable following instead of fighting the user");
        follow.enable("capture/titan/release42",0);
        check(!follow.next("capture/remote/release42",0,{5,false,"fixture"},true)&&!follow.enabled(),"Changing transport, adapter, release point or detector context cancels following");
        follow.enable("capture",0);check(!follow.next("capture",0,{5,false,"fixture"},false)&&!follow.enabled(),"Vision or monitor shutdown cannot keep applying offsets");
        follow.enable("capture",250);check(follow.next("capture",250,{300,false,"fixture"},true)==std::nullopt,"Upper boundary remains at the real timing limit");
    }
    for(const auto& text:{"example.com","1.1.1.1 & calc","0.0.0.0","255.255.255.255","224.0.0.1","::1","1.2.3","001.2.3.4"})
        check(LatencyMonitor::validateTarget(text).isEmpty(),"Invalid, broadcast, multicast and shell-like destinations are rejected");
    check(LatencyMonitor::validateTarget(" 1.1.1.1 ")=="1.1.1.1","A single IPv4 target is canonicalized without a shell or DNS process");
    {
        std::promise<void> entered,release;auto ready=entered.get_future();auto gate=release.get_future().share();
        LatencyMonitor monitor([&](const QString&){entered.set_value();gate.wait();return ProbeResult{ProbeState::Reply,5,"test only"};});
        check(monitor.start("127.0.0.1"),"Injected monitor starts");
        check(ready.wait_for(std::chrono::seconds(1))==std::future_status::ready,"Probe work runs outside the UI thread");
        check(!monitor.start("1.1.1.1"),"A second start cannot overlap the running probe");
        QElapsedTimer clock;clock.start();monitor.stop();
        check(clock.elapsed()<100&&monitor.snapshot().stopping,"Stop requests return promptly while a probe is pending");
        release.set_value();check(waitFor([&]{return !monitor.snapshot().running;}),"Stopped monitor finishes cleanly");
        check(monitor.snapshot().samples.empty(),"A reply arriving after Stop is discarded");
        check(monitor.snapshot().traffic.empty(),"Traffic returning after Stop is discarded as well");
    }
    {
        std::atomic<unsigned> reads{};std::atomic<bool> selectedAdapterCorrect{true};
        LatencyMonitor monitor([](const QString&){return ProbeResult{ProbeState::Unanswered,0,"filtered fixture"};},[&](const QString&,std::uint32_t adapter){
            if(adapter!=46)selectedAdapterCorrect=false;
            const auto n=++reads;return TrafficReading{TrafficCounters{1000+1000*n,9,1000*n,500*n,10*n,5*n},"fixture adapter","fixture only"};});
        check(monitor.start("127.0.0.1",46)&&waitFor([&]{return monitor.snapshot().traffic.size()>=2;}),"Interface sampling runs even when ICMP requests are unanswered");
        const auto snapshot=monitor.snapshot();
        check(selectedAdapterCorrect,"The selected traffic adapter is independent of the ICMP destination");
        check(!snapshot.traffic.front().rates&&snapshot.traffic.back().rates&&snapshot.traffic.back().rates->inboundBytesPerSecond==1000,"First reading is unavailable and second computes real counter deltas");
        check(snapshot.adapter=="fixture adapter"&&snapshot.samples.back().state==ProbeState::Unanswered,"Adapter metadata and probe status stay independent");
        monitor.stop();check(waitFor([&]{return !monitor.snapshot().running;}),"Traffic and probe worker stop together without a second background loop");
        check(monitor.start("127.0.0.2",46)&&waitFor([&]{return !monitor.snapshot().traffic.empty();}),"Traffic monitor restarts with a new destination");
        check(!monitor.snapshot().traffic.front().rates,"Restart discards the previous adapter counter baseline");monitor.stop();
    }
    {
        std::atomic<int> calls{};LatencyMonitor monitor([&](const QString&){++calls;return ProbeResult{ProbeState::Reply,8,"test only"};});
        check(monitor.start("127.0.0.1")&&waitFor([&]{return !monitor.snapshot().samples.empty();}),"Injected successful reply reaches the bounded recording");
        monitor.stop();check(waitFor([&]{return !monitor.snapshot().running;}),"Stop interrupts the one-second scheduling wait");
        check(monitor.start("127.0.0.2"),"Completed monitor can restart with a different target");
        check(monitor.snapshot().target=="127.0.0.2","The new recording has its own target identity");monitor.stop();
    }
    {
        QTemporaryDir dir;apollo::app::NetworkTimingPanel panel(dir.path());
        auto* tabs=panel.findChild<QTabWidget*>("netxTabs");
        check(tabs&&tabs->count()==3,"Network details and shot timing have separate tabs");
        panel.resize(330,650);panel.show();
        for(int i=0;i<tabs->count();++i){tabs->setCurrentIndex(i);QApplication::processEvents();
            const auto* scroll=qobject_cast<QScrollArea*>(tabs->widget(i));
            check(scroll&&scroll->horizontalScrollBar()->maximum()==0,"Every NetX tab fits the narrow dock without clipped horizontal controls");}
        tabs->setCurrentIndex(0);
        check(!panel.monitoring()&&!panel.timingFollowing(),"Browsing every NetX tab cannot start monitoring or timing changes");
        check(panel.findChild<QPushButton*>("netxStart")->isEnabled()&&!panel.findChild<QPushButton*>("netxStop")->isEnabled(),"Opening NetX does not start network activity");
        check(!panel.findChild<QPushButton*>("netxRecordTiming")->isEnabled(),"No calibration can be recorded without fresh observations and a meter context");
        check(panel.findChild<QLabel*>("netxRtt")->text()!=QString("0 ms"),"Unmeasured UI does not show a fake zero RTT");
        check(panel.findChild<QLabel*>("netxInbound")->text()=="—"&&panel.findChild<QLabel*>("netxOutbound")->text()=="—","Unmeasured traffic does not show invented zero throughput");
        check(!panel.findChild<QCheckBox*>("netxFollowTiming")->isChecked()&&!panel.findChild<QCheckBox*>("netxFollowTiming")->isEnabled()&&!panel.findChild<QPushButton*>("netxApplyTiming")->isEnabled(),"Automatic timing starts off and cannot apply without a live calibrated binding");
        panel.findChild<QLineEdit*>("netxTarget")->setText("host && command");panel.findChild<QPushButton*>("netxStart")->click();
        check(panel.findChild<QLabel*>("netxStatus")->text().contains("single IPv4"),"Invalid input is explained without starting a process");
        check(!panel.findChild<QPushButton*>("netxExport")->isEnabled(),"Empty measurements cannot be exported as evidence");
    }
    {
        QTemporaryDir dir;
        const QString contextName="fixture/titan/green-cap/release55";
        const auto identity=QJsonDocument(QJsonArray{"1.1.1.1","Default shot",contextName,"9"}).toJson(QJsonDocument::Compact);
        const auto key=QString::fromLatin1(QCryptographicHash::hash(identity,QCryptographicHash::Sha256).toHex());
        QJsonArray calibration;
        for(int rtt:{30,40,50})calibration.append(QJsonObject{{"key",key},{"rtt_ms",rtt},{"timing_ms",rtt-20}});
        {QSettings settings(dir.path()+"/netx.ini",QSettings::IniFormat);settings.setValue("calibrations",QJsonDocument(calibration).toJson(QJsonDocument::Compact));settings.sync();}
        std::atomic<bool> probeError{};std::atomic<unsigned> counters{};
        apollo::app::NetworkTimingPanel panel(dir.path(),nullptr,
            [&](const QString&){return ProbeResult{probeError?ProbeState::Error:ProbeState::Reply,40,"fixture only"};},
            [&](const QString&,std::uint32_t){const auto n=++counters;return TrafficReading{TrafficCounters{1000+1000*n,9,1000*n,500*n,10*n,5*n},"fixture adapter","fixture only"};});
        int current=4,applied{};bool accept=true,live=true;
        panel.meterContext=[&]{return apollo::app::MeterTimingContext{contextName,current,live,4.,8.};};
        panel.applyMeterTiming=[&](int value){if(!accept)return false;current=value;++applied;return true;};
        auto* apply=panel.findChild<QPushButton*>("netxApplyTiming");
        auto* follow=panel.findChild<QCheckBox*>("netxFollowTiming");
        panel.findChild<QPushButton*>("netxStart")->click();
        check(waitFor([&]{return apply->isEnabled();},15000),"Real panel waits for ten fresh injected replies before offering calibrated timing");
        check(applied==0&&!follow->isChecked(),"Loaded calibration and active monitoring alone never modify timing");
        apply->click();check(current==20&&applied==1&&!panel.timingFollowing(),"One-time apply uses the ordinary timing callback without enabling automatic following");
        current=4;follow->click();
        check(panel.timingFollowing()&&current==20&&applied==2,"Explicit opt-in follows the selected three-point calibration");
        // Optional developer visual evidence, explicitly synthetic. Never part
        // of the customer app, normal profile or live network measurements.
        const auto captures=qEnvironmentVariable("APOLLO_NETX_TEST_SCREENSHOTS");
        if(!captures.isEmpty()){
            check(QDir().mkpath(captures),"Synthetic screenshot directory can be created");
            auto* tabs=panel.findChild<QTabWidget*>("netxTabs");
            for(int width:{720,330}){panel.resize(width,760);panel.show();
                for(int i=0;i<tabs->count();++i){tabs->setCurrentIndex(i);QApplication::processEvents();
                    check(panel.grab().save(captures+QString("/synthetic-%1-%2.png").arg(width).arg(i)),"Synthetic tab screenshot saved");}}
        }
        probeError=true;
        check(waitFor([&]{return panel.findChild<QLabel*>("netxFollowingStatus")->text().contains("paused");}),"A real failed probe pauses panel advice");
        check(panel.timingFollowing()&&current==20&&applied==2,"Paused following keeps the last timing and never fabricates a correction");
        current=19;
        check(waitFor([&]{return !panel.timingFollowing();})&&!follow->isChecked(),"A manual timing edit cancels following even while advice is paused");
        panel.stop();check(!panel.timingFollowing(),"Stopping the customer panel disables following");
    }
    std::cout<<"PASS: "<<checks<<" network timing checks (injected samples; no real network or Titan output).\n";
}
