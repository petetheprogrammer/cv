#include "mlb/engine.h"
#include <QCoreApplication>
#include <QtEndian>
#include <cstdlib>
#include <cmath>
#include <iostream>
using namespace apollo::mlb;
int checks{};void check(bool value,const char* why){++checks;if(!value){std::cerr<<"FAIL: "<<why<<'\n';std::exit(1);}}
struct Result {qint64 due{},observed{};int actions{};};
Result pitch(Difficulty difficulty,double flightMs,double spread=.2){
    Settings settings;settings.enabled=true;settings.strikesOnly=false;settings.pitchWindow=false;settings.difficulty=difficulty;
    Calibration calibration;calibration.radius=12;calibration.spread=spread;calibration.commandMs=80;calibration.width=1920;calibration.height=1080;calibration.button=1;
    QString error;Engine engine;const QByteArray hash(32,'a');check(engine.configure(settings,calibration,hash,error),"configure isolated measured-trajectory fixture");
    Result result;int lastAction=0;
    for(int i=0;i<50;++i){
        const double elapsed=i*1000./60;if(elapsed>flightMs+60)break;
        const double t=(elapsed-flightMs)/flightMs,depth=1-t,r=12/depth,x=900+20*t/depth,y=650+(-40*t+100*t*t)/depth;
        Frame frame;frame.capturedNs=frame.decisionNs=1'000'000'000+std::llround(elapsed*1e6);frame.width=1920;frame.height=1080;
        frame.fresh=frame.newFrame=frame.modelReady=true;frame.revision=settings.revision;frame.modelHash=hash;frame.detections={{{x-r,y-r,x+r,y+r},.9}};
        const auto out=engine.step(frame);check(out.feedback.size()==36,"unchanged APSW receiver contract");
        if(out.feedback[5]==3){
            const int action=qFromBigEndian<quint16>(reinterpret_cast<const uchar*>(out.feedback.constData()+16));
            if(action!=lastAction){++result.actions;lastAction=action;}
            if(!result.due){const auto wait=qFromBigEndian<quint16>(reinterpret_cast<const uchar*>(out.feedback.constData()+28));result.due=frame.capturedNs+wait*1'000'000;result.observed=frame.capturedNs;}
        }
    }
    check(engine.diagnostic()["settings"].toObject()["difficulty"]==QLatin1String(difficultyPolicy(difficulty).id),"diagnostics identify the actual applied level");
    return result;
}
int main(int argc,char** argv){QCoreApplication app(argc,argv);QString error;
    check(Settings::read({},error)->difficulty==Difficulty::AllStar,"legacy settings keep baseline behavior");
    for(const auto& p:difficultyPolicies){auto s=Settings::read({{"swing_difficulty",p.id}},error);check(s&&s->difficulty==p.difficulty,"supported level parses");check(difficultyPolicy(s->difficulty).scale==p.scale,"level cannot supply its own tolerance multiplier");}
    for(const QJsonValue bad:{QJsonValue("dynamic"),QJsonValue("Legend"),QJsonValue(1),QJsonValue(true),QJsonValue(QJsonValue::Null)})check(!Settings::read({{"swing_difficulty",bad}},error),"unknown or mistyped level is rejected");
    const auto& all=difficultyPolicy(Difficulty::AllStar);const auto& hof=difficultyPolicy(Difficulty::HallOfFame);const auto& legend=difficultyPolicy(Difficulty::Legend);
    check(all.scale==1 && hof.scale==.835 && legend.scale==.67,"owner-supplied provisional scales");
    check(legend.fitErrorMs()<hof.fitErrorMs()&&hof.fitErrorMs()<all.fitErrorMs()&&legend.stabilitySpreadMs()<hof.stabilitySpreadMs()&&legend.contactShiftMs()<hof.contactShiftMs(),"harder presets only tighten uncertainty bounds");
    check(all.lateAllowanceMs(75)==17&&legend.lateAllowanceMs(0)==0&&legend.lateAllowanceMs(75)<hof.lateAllowanceMs(75),"deadline allowance stays bounded and zero stays zero");
    // These are synthetic trajectories covering the owner's illustrative frame
    // ranges. They are not evidence that those ranges are true in MLB 26.
    for(const auto& p:difficultyPolicies)for(double frames:{21.5,17.5,15.5}){
        const double flight=frames*1000./60;const auto result=pitch(p.difficulty,flight);
        check(result.actions==1,"one action per measured pitch at every tested speed/level");
        check(std::abs((result.due-1'000'000'000)/1e6-(flight-80))<2,"measured arrival minus calibrated delay determines deadline, not a preset flight timer");
    }
    const auto ordinary=pitch(Difficulty::AllStar,300);const auto harder=pitch(Difficulty::Legend,300);
    check(ordinary.due==harder.due,"difficulty does not invent an early offset for the same precise trajectory");
    check(pitch(Difficulty::AllStar,300,1.05).actions==1,"baseline accepts a fit within its existing timing uncertainty");
    check(pitch(Difficulty::HallOfFame,300,1.05).actions==0&&pitch(Difficulty::Legend,300,1.05).actions==0,"harder levels refuse that uncertain trajectory instead of swinging with baseline tolerance");
    std::cout<<"MLB difficulty: "<<checks<<" measured-trajectory and policy checks passed; no game/hardware.\n";
}
