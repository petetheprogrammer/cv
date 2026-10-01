#include "app/fishing_controls.h"
#include <QApplication>
#include <QCheckBox>
#include <QFile>
#include <QLabel>
#include <QSettings>
#include <QSpinBox>
#include <QTemporaryDir>
#include <cstdlib>
#include <iostream>
void check(bool v,const char* s){if(!v){std::cerr<<s<<'\n';std::exit(1);}}
int main(int argc,char** argv){
    QApplication app(argc,argv);QTemporaryDir tmp;QSettings store(tmp.path()+"/cv.ini",QSettings::IniFormat);
    QFile onnx(tmp.path()+"/fishing.onnx");check(onnx.open(QIODevice::WriteOnly),"create model fixture");onnx.write("test");onnx.close();
    QFile json(tmp.path()+"/fishing.json");check(json.open(QIODevice::WriteOnly),"create manifest fixture");
    json.write(R"({"schema":"apollo.aim-model/1","model":"fishing.onnx","classes":["on_water","under_water"]})");json.close();
    store.setValue("fishing/lineOut",true);
    apollo::app::FishingControls controls(store);auto* enable=controls.findChild<QCheckBox*>("fishingEnabled");
    check(!controls.findChild<QCheckBox*>("fishingLineOut") && !controls.settings().contains("fishing_line_out") &&
        !store.contains("fishing/lineOut"),"starting state is automatic; old option removed");
    check(!controls.enabled(),"off by default");enable->setChecked(true);check(!controls.enabled(),"cannot bypass availability");
    check(controls.selectModel(json.fileName()),"select bobber model");
    QFile single(tmp.path()+"/bobber.json");check(single.open(QIODevice::WriteOnly),"create single class fixture");
    single.write(R"({"schema":"apollo.aim-model/1","model":"fishing.onnx","classes":["bobber"]})");single.close();
    check(controls.selectModel(single.fileName()),"select new single-class bobber model");
    controls.setAvailability(true,true,{});const auto revision=controls.revision();bool cancelled=false;
    controls.onEnabledChanged=[&](bool on){if(!on)cancelled=true;};enable->setChecked(true);
    check(controls.enabled() && controls.revision()!=revision,"enabled with new revision");
    check(controls.settings()["fishing_enabled"].toBool(),"live setting enabled");
    auto* drop=controls.findChild<QSpinBox*>("fishingDrop");
    check(drop && drop->value()==12,"default box drop threshold");
    const auto enabledRevision=controls.revision();bool updated=false;
    controls.onSettingsChanged=[&]{updated=true;};drop->setValue(18);
    check(updated && controls.settings()["fishing_drop_px"].toInt()==18 && store.value("fishing/dropPx").toInt()==18,
        "motion threshold updates live and is saved");
    check(controls.enabled() && controls.revision()==enabledRevision,"motion setting keeps fishing enabled");
    auto* confidence=controls.findChild<QSpinBox*>("fishingConfidence");confidence->setValue(1);
    check(controls.settings().value("fishing_confidence").toDouble()==.01 && store.value("fishing/confidence").toInt()==1,
        "one percent confidence reaches live settings and persists");
    check(controls.enabled() && controls.revision()==enabledRevision,"confidence change keeps fishing enabled");
    int toggles=0,changes=0;QString lastStatus;
    controls.onEnabledChanged=[&](bool on){++toggles;if(!on)cancelled=true;};
    controls.onSettingsChanged=[&]{++changes;};
    controls.onStatusChanged=[&](const QString& text){lastStatus=text;};
    controls.resynchronize("Recovering delayed frame");
    check(controls.enabled() && controls.revision()!=enabledRevision && toggles==0 && changes==1,
        "A new neutral session retains enable without firing the user toggle callback");
    check(controls.settings()["fishing_confidence"].toDouble()==.01 && controls.settings()["fishing_drop_px"].toInt()==18,
        "Recovery retains tuning settings");
    controls.setAvailability(true,true,{});
    check(lastStatus=="Recovering delayed frame" && controls.findChild<QLabel*>("fishingStatus")->text()==lastStatus,
        "Unchanged availability does not overwrite recovery status");
    controls.setAvailability(true,false,"Disconnected");check(!controls.enabled()&&cancelled,"disconnect immediately cancels");
    controls.setAvailability(true,true,{});check(!controls.enabled(),"reconnect never rearms");
    controls.disarm("Stopped by manual L2 input");
    controls.setAvailability(true,true,{});
    check(lastStatus=="Stopped by manual L2 input" && controls.findChild<QLabel*>("fishingStatus")->text()==lastStatus,
        "Actual stop reason stays visible and is observable for logging");
    const auto stoppedRevision=controls.revision();controls.resynchronize("Must not restart");
    check(!controls.enabled() && controls.revision()==stoppedRevision,"Recovery cannot re-enable a manual stop");
    check(!controls.selectModel(json.fileName()),"model locked while running");
    std::cout<<"Fishing controls checks passed\n";
}
