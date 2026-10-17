#include "mlb/engine.h"
#include <QCoreApplication>
#include <QFile>
#include <QJsonDocument>
#include <QJsonArray>
#include <QtEndian>
#include <cstring>
#include <iostream>
#include <cstdlib>
using namespace apollo::mlb;
namespace {
void check(bool value,const char* why){if(!value){std::cerr<<why<<'\n';std::exit(1);}}
const QString modelHash(64,'a');
QJsonObject calibration() {
    QJsonArray samples;
    for(int i=0;i<3;++i)samples.append(QJsonObject{{"pitch_id",QString::number(i)},{"reviewed",true},{"radius_px",12},{"radius_uncertainty_px",.2},{"command_to_contact_ms",215}});
    return {{"schema","apollo.swing-contact/1"},{"model_sha256",modelHash},{"resolution",QJsonArray{1920,1080}},{"button",1},{"focus_detection",false},{"camera","test"},{"samples",samples}};
}
}
int main(int argc,char** argv) {
    QCoreApplication app(argc,argv);QString error;
    if(app.arguments().size()==3 && app.arguments()[1]=="--replay") {
        QFile file(app.arguments()[2]);check(file.open(QIODevice::ReadOnly),"open replay");
        const auto cases=QJsonDocument::fromJson(file.readAll()).array();QJsonArray output;
        for(const auto& item:cases) {
            const auto value=item.toObject();const auto replayHash=value["modelHash"].toString(modelHash);
            const auto cal=Calibration::read(value["calibration"].toObject(),replayHash,error);check(cal.has_value(),qPrintable(error));
            const auto settings=Settings::read(value["settings"].toObject(),error);check(settings.has_value(),qPrintable(error));
            Engine engine;check(engine.configure(*settings,*cal,QByteArray::fromHex(replayHash.toLatin1()),error),qPrintable(error));QJsonArray results;
            for(const auto& row:value["frames"].toArray()) {
                const auto v=row.toObject();
                if(v.contains("configure")) {
                    const auto next=Settings::read(v["configure"].toObject(),error);check(next.has_value(),qPrintable(error));check(engine.configure(*next,*cal,QByteArray::fromHex(replayHash.toLatin1()),error),qPrintable(error));continue;
                }
                Frame frame;frame.capturedNs=v["captured"].toInteger();frame.decisionNs=v["decision"].toInteger(frame.capturedNs);
                frame.width=v["width"].toInt(1920);frame.height=v["height"].toInt(1080);frame.fresh=v["fresh"].toBool(true);frame.newFrame=v["newFrame"].toBool(true);frame.modelReady=v["modelReady"].toBool(true);frame.revision=v["revision"].toInt(1);frame.modelHash=QByteArray::fromHex(replayHash.toLatin1());
                frame.overflow=v["overflow"].toBool();
                if(v.contains("zone")){Box box{};const auto a=v["zone"].toArray();check(a.size()==4,"zone shape");for(int i=0;i<4;++i)box[i]=a[i].toDouble();frame.zoneCandidate=box;}
                for(const auto& d:v["detections"].toArray()){const auto a=d.toArray();check(a.size()==5,"detection shape");frame.detections.push_back({{a[0].toDouble(),a[1].toDouble(),a[2].toDouble(),a[3].toDouble()},a[4].toDouble()});}
                const auto result=engine.step(frame);
                QJsonObject r{{"feedback",QString::fromLatin1(result.feedback.toHex())},{"status",result.status}};
                if(result.prediction)r["prediction"]=QJsonArray{result.prediction->point[0],result.prediction->point[1],result.prediction->uncertainty};results.append(r);
            }
            output.append(results);
        }
        std::cout<<QJsonDocument(output).toJson(QJsonDocument::Compact).constData();return 0;
    }
    const auto c=calibration();check(Calibration::read(c,modelHash,error).has_value(),"valid reviewed calibration");
    check(!Calibration::read(c,QString(64,'b'),error),"wrong model calibration rejected");
    auto bad=c;bad["button"]=1.5;check(!Calibration::read(bad,modelHash,error),"fractional button rejected");
    bad=c;bad["resolution"]=QJsonArray{1920,1080.5};check(!Calibration::read(bad,modelHash,error),"fractional resolution rejected");
    bad=c;auto samples=bad["samples"].toArray();auto sample=samples[0].toObject();sample["reviewed"]=false;samples[0]=sample;bad["samples"]=samples;check(!Calibration::read(bad,modelHash,error),"unreviewed reference rejected");
    check(!Settings::read({{"swing_enabled",1}},error),"integer cannot arm output");
    const auto defaults=Settings::read({},error);
    const auto savedRanges=Settings::read({{"swing_pci_x_range",72},{"swing_pci_y_range",93}},error);
    check(defaults && defaults->pciX==85 && defaults->pciY==86 && Settings{}.pciX==85 && Settings{}.pciY==86 &&
        savedRanges && savedRanges->pciX==72 && savedRanges->pciY==93,
        "native defaults match equipped PCI ranges while explicit calibration remains supported");
    for(double confidence:{.01,.02,.03,.04}){
        const auto settings=Settings::read({{"swing_confidence",confidence}},error);
        check(settings && settings->confidence==confidence,"native engine accepts the actual sub-five-percent threshold");
    }
    check(!Settings::read({{"swing_confidence",.009}},error),"confidence below one percent remains invalid");
    check(!Settings::read({{"swing_revision",0}},error),"zero revision rejected");
    check(!Settings::read({{"swing_pulse_ms",601}},error),"unbounded pulse rejected");
    check(!Settings::read({{"swing_zone_box",QJsonArray{.9,.2,.2,.4}}},error),"outside-frame zone rejected");
    check(!Frame::decode(QByteArray("APSW"),1920,1080,1,2,error),"controller commands cannot substitute for detector data");
    QByteArray measured(60,0);measured.replace(0,4,"APBD");measured[4]=1;measured[5]=7;measured[11]=1;
    const auto putFloat=[&](int offset,float value){quint32 bits;std::memcpy(&bits,&value,4);qToBigEndian(bits,reinterpret_cast<uchar*>(measured.data()+offset));};
    putFloat(44,.8f);putFloat(48,.99f);putFloat(52,.2f);putFloat(56,.01f);
    const auto edge=Frame::decode(measured,1920,1080,1,2,error);
    check(edge && edge->zoneCandidate && (*edge->zoneCandidate)[0]+(*edge->zoneCandidate)[2]<=1 && (*edge->zoneCandidate)[1]+(*edge->zoneCandidate)[3]<=1,"float32 edge rectangles normalize into frame");
    putFloat(52,.21f);check(!Frame::decode(measured,1920,1080,1,2,error),"genuinely out-of-frame measured zone rejected");
    Engine engine;Frame frame;check(engine.step(frame).feedback.isEmpty(),"unconfigured engine emits no commands");
    std::cout<<"Native MLB configuration and protocol checks passed.\n";
}
