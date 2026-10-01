#include "network/latency_monitor.h"
#include "app/network_timing_panel.h"
#include <QApplication>
#include <QElapsedTimer>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTemporaryDir>
#include <atomic>
#include <future>
#include <iostream>
#include <limits>

using namespace apollo::network;
namespace {
int checks{};
void check(bool value,const char* text){++checks;if(!value){std::cerr<<"FAIL: "<<text<<'\n';std::exit(1);}}
template<class F>bool waitFor(F done){QElapsedTimer t;t.start();while(t.elapsed()<2000){QApplication::processEvents();if(done())return true;std::this_thread::sleep_for(std::chrono::milliseconds(10));}return false;}
std::vector<Sample> steady(){std::vector<Sample>s;for(unsigned i=0;i<20;++i)s.push_back({50'000-i*1000,ProbeState::Reply,40});return s;}
}
int main(int argc,char** argv){
    qputenv("QT_QPA_PLATFORM","offscreen");QApplication app(argc,argv);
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
        check(panel.findChild<QPushButton*>("netxStart")->isEnabled()&&!panel.findChild<QPushButton*>("netxStop")->isEnabled(),"Opening NetX does not start network activity");
        check(!panel.findChild<QPushButton*>("netxRecordTiming")->isEnabled(),"No calibration can be recorded without fresh observations and a meter context");
        check(panel.findChild<QLabel*>("netxRtt")->text()!=QString("0 ms"),"Unmeasured UI does not show a fake zero RTT");
        panel.findChild<QLineEdit*>("netxTarget")->setText("host && command");panel.findChild<QPushButton*>("netxStart")->click();
        check(panel.findChild<QLabel*>("netxStatus")->text().contains("single IPv4"),"Invalid input is explained without starting a process");
        check(!panel.findChild<QPushButton*>("netxExport")->isEnabled(),"Empty measurements cannot be exported as evidence");
    }
    std::cout<<"PASS: "<<checks<<" network timing checks (injected samples; no real network or Titan output).\n";
}
