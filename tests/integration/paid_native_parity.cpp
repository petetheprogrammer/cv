#include "paid/aim.h"
#include "paid/green.h"
#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <cmath>
#include <iostream>
using namespace apollo::paid;
int main(int argc,char** argv){
    QCoreApplication app(argc,argv);if(argc!=2)return 2;QFile f(QString::fromLocal8Bit(argv[1]));if(!f.open(QIODevice::ReadOnly))return 2;
    const auto cases=QJsonDocument::fromJson(f.readAll()).array();int checks=0,caseIndex=0;
    for(const auto& entry:cases){const auto c=entry.toObject();AimTracker aim;GreenPlanner green(c["delay"].toDouble());int rowIndex=0;
        if(!green.updateReleasePercent(c["release_percent"].toDouble(100)))return 2;
        for(const auto& item:c["rows"].toArray()){
            const auto row=item.toObject();bool okay=true;const auto operation=row["op"].toString();
            if(operation=="reset"){if(c["kind"]=="aim")aim.reset();else green.resetTracking();continue;}
            if(operation=="delay"){if(!green.updateDelay(row["value"].toDouble()))return 2;continue;}
            if(operation=="percent"){if(!green.updateReleasePercent(row["value"].toDouble()))return 2;continue;}
            if(c["kind"]=="aim"){
                QString error;const auto settings=AimSettings::read(row["settings"].toObject(),error);if(!settings){std::cerr<<error.toStdString();return 2;}
                std::vector<Target> targets;for(const auto& value:row["targets"].toArray()){const auto d=value.toArray();targets.push_back({{d[0].toDouble(),d[1].toDouble(),d[2].toDouble(),d[3].toDouble()},d[4].toDouble(),d[5].toInt()});}
                const auto result=aim.step(targets,row["width"].toInt(),row["height"].toInt(),row["captured"].toInteger(),*settings);
                const auto expected=row["expected"].toArray();okay=result.target.has_value()==expected[0].toBool();
                for(int i=0;i<2;++i)okay&=std::abs(result.correction[i]-expected[i+1].toDouble())<1e-7;
            }else{
                std::optional<MeterObservation> observation;
                if(row["observation"].isArray()){const auto o=row["observation"].toArray();observation=MeterObservation{o[0].toDouble(),o[1].toDouble(),o[2].toDouble(),o[3].toDouble(),o[4].toDouble(),o[5].toDouble(),o[6].toDouble(),o[7].toBool()};}
                const auto result=green.step(observation,row["time"].toDouble(),row["sequence"].toInteger());const auto expected=row["expected"].toArray();
                okay=result.active==expected[0].toBool()&&result.release==expected[1].toBool()&&result.cycle==expected[2].toInt()&&std::abs(result.remaining-expected[3].toInt())<=1;
                if(!okay)std::cerr<<"native "<<result.active<<' '<<result.release<<' '<<result.cycle<<' '<<result.remaining<<" expected "<<QJsonDocument(expected).toJson(QJsonDocument::Compact).constData()<<'\n';
            }
            if(!okay){std::cerr<<"Parity failure: case "<<caseIndex<<" row "<<rowIndex<<'\n';return 1;}++checks;++rowIndex;
        }++caseIndex;
    }
    std::cout<<cases.size()<<" reference scenarios, "<<checks<<" matching native frame decisions (meter countdown tolerance 1 ms).\n";return 0;
}
