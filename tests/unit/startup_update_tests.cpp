#include "app/update_dialog.h"
#include "licensing/device_key.h"
#include <QApplication>
#include <QDateTime>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QLabel>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTimer>
#include <QUuid>
#include <iostream>
using namespace apollo;
namespace {
int checks{};
void check(bool ok,const char* why){++checks;if(!ok){std::cerr<<why<<'\n';std::exit(1);}}
using State=updates::Controller::State;
using Dialog=app::UpdateDialog;
bool run(updates::Controller& controller,const std::function<void(Dialog&,State)>& action={}){
    Dialog dialog(controller,nullptr,Dialog::Mode::Startup);
    QTimer timeout;timeout.setSingleShot(true);
    QObject::connect(&timeout,&QTimer::timeout,&dialog,[]{check(false,"startup dialog timed out");});timeout.start(5000);
    QObject::connect(&controller,&updates::Controller::changed,&dialog,[&]{if(action)action(dialog,controller.state());});
    return dialog.runStartupCheck();
}
void exitSoon(Dialog& dialog){QTimer::singleShot(0,&dialog,[&dialog]{dialog.reject();});}
}
int main(int argc,char** argv){
    QApplication app(argc,argv);QTemporaryDir temp;check(temp.isValid(),"temporary fixture");
    licensing::DeviceKey key;check(key.open("Apollo.AutomatedTest.StartupUpdates."+QUuid::createUuid().toString(QUuid::WithoutBraces),true),"test signer");
    const auto now=QDateTime::currentSecsSinceEpoch();
    const auto manifest=[&](QString version,qint64 sequence,qint64 published,qint64 expires){
        QJsonObject artifact{{"fileName","ApolloProject.Apollo-"+version+"-stable-full.nupkg"},{"url","https://updates.example.test/app.nupkg"},
            {"size",100},{"sha256",QString(64,'a')},{"sha1",QString(40,'b')}};
        const auto payload=QJsonDocument(QJsonObject{{"schema",1},{"packageId",updates::packageId},{"platform","win-x64"},{"channel","stable"},
            {"version",version},{"sequence",sequence},{"published",published},{"expires",expires},{"notes",QJsonArray{"Clearer controls"}},{"artifact",artifact}}).toJson(QJsonDocument::Compact);
        return QJsonDocument(QJsonObject{{"payload",QString::fromLatin1(payload.toBase64())},
            {"signature",QString::fromLatin1(key.sign(QByteArray(updates::domain)+payload).toBase64())}}).toJson(QJsonDocument::Compact);
    };
    const auto valid=manifest("1.2.3",10,now-30,now+3600);
    const auto path=temp.filePath("manifest.json");
    auto write=[&](const QByteArray& bytes){QFile file(path);check(file.open(QIODevice::WriteOnly)&&file.write(bytes)==bytes.size(),"write manifest");};
    updates::Config config{QUrl::fromLocalFile(path),key.publicSpki(),"1.0.0","stable",temp.path(),temp.filePath("pending"),true};
    {
        updates::Controller c(config);
        check(!run(c,[&](Dialog& d,State s){if(s==State::Checking)d.reject();}),"Exit during first check cannot be mistaken for offline permission");
    }
    {
        updates::Controller c(config);
        check(run(c)&&c.state()==State::Error&&!c.updateRequired(),"first offline launch opens installed app");
        check(QApplication::quitOnLastWindowClosed(),"startup restores normal last-window behavior");
    }
    write("invalid unsigned manifest");
    {updates::Controller c(config);check(run(c)&&!c.updateRequired(),"untrusted network metadata cannot create requirement");}
    write(valid);
    {
        updates::Controller c(config);bool offered=false;
        check(!run(c,[&](Dialog& d,State s){if(s!=State::Available)return;offered=true;
            check(c.updateRequired()&&c.requiredVersion()=="1.2.3","verified release required immediately");
            check(d.findChild<QPushButton*>("updatePrimary")->text()=="Update","startup offers Update");
            check(d.findChild<QPushButton*>("updateLater")->text()=="Exit","startup offers Exit");
            QTimer::singleShot(0,&d,[&d]{d.findChild<QPushButton*>("updateLater")->click();});
        })&&offered,"Exit never launches main app");
    }
    check(QFile::remove(path),"take feed offline");
    {
        updates::Controller c(config);check(c.updateRequired()&&c.requiredVersion()=="1.2.3","requirement survives controller recreation");
        check(!run(c,[&](Dialog& d,State s){if(s!=State::Error)return;
            check(d.findChild<QLabel*>("updateBlockReason")->text().contains("1.2.3"),"offline screen explains required version");exitSoon(d);
        }),"known update remains blocked offline");
    }
    for(const auto installed:{"1.2.3","1.3.0"}){
        auto updated=config;updated.version=installed;updates::Controller c(updated);
        check(!c.updateRequired()&&run(c),"updated or newer installed app opens offline");
    }
    write(valid);
    for(int close=0;close<2;++close){
        updates::Controller c(config);
        check(!run(c,[&](Dialog& d,State s){if(s!=State::Available)return;
            QTimer::singleShot(0,&d,[&d,close]{if(close==0)d.close();else{QKeyEvent escape(QEvent::KeyPress,Qt::Key_Escape,Qt::NoModifier);QApplication::sendEvent(&d,&escape);}});
        }),"X and Escape exit without opening app");
    }
    {
        updates::Controller c(config);bool failed=false;
        check(!run(c,[&](Dialog& d,State s){
            if(s==State::Available)QTimer::singleShot(0,&d,[&d]{d.findChild<QPushButton*>("updatePrimary")->click();});
            if(s==State::Error){failed=true;check(c.updateRequired(),"failed download keeps requirement");exitSoon(d);}
        })&&failed,"failed update offers retry or exit");
    }
    {
        updates::Controller c(config);
        check(!run(c,[&](Dialog& d,State s){if(s==State::Checking)d.reject();}),"Exit during checking never falls through to app");
    }
    {
        updates::Controller c(config);Dialog dialog(c);dialog.show();
        check(dialog.findChild<QPushButton*>("updateLater")->text()=="Later","manual in-app updater retains Later");dialog.reject();
    }
    // A signed newer-sequence withdrawal can release an already recorded gate.
    write(manifest("1.0.0",11,now-30,now+3600));
    {updates::Controller c(config);check(run(c)&&!c.updateRequired(),"fresh trusted withdrawal permits startup");}
    {
        QSettings settings(config.dataDirectory+"/updates.ini",QSettings::IniFormat);
        check(!settings.contains("confirmedManifest")&&!settings.contains("confirmedUtc"),"no pending record remains after trusted withdrawal");
        check(settings.value("sequence").toLongLong()==11,"withdrawal retains replay protection");
    }
    check(QFile::remove(path),"withdrawn feed offline");
    {updates::Controller c(config);check(run(c)&&!c.updateRequired(),"withdrawal persists across offline launch");}
    // Seed a historically valid observation whose metadata has since expired.
    const auto expired=manifest("1.2.3",12,now-60,now-5);
    updates::Trust historical{key.publicSpki(),"stable",0,{},0,true};updates::Release release;QString error;
    check(updates::acceptRelease(expired,historical,now-15,release,error),"historical fixture was valid when observed");
    {
        QSettings settings(config.dataDirectory+"/updates.ini",QSettings::IniFormat);
        settings.setValue("sequence",release.sequence);settings.setValue("digest",release.digest.toHex());
        settings.setValue("lastUtc",now-15);settings.setValue("confirmedUtc",now-15);settings.setValue("confirmedManifest",expired);settings.sync();
    }
    write(expired);
    {
        updates::Controller c(config);check(c.updateRequired(),"metadata expiry does not erase a confirmed requirement");
        check(!run(c,[&](Dialog& d,State s){if(s==State::Error)exitSoon(d);}),"expired metadata cannot authorize an update or open app");
        check(c.state()==State::Error,"fresh verification still rejects expired metadata");
    }
    {
        QSettings settings(config.dataDirectory+"/updates.ini",QSettings::IniFormat);
        settings.setValue("confirmedManifest","corrupt cache");settings.sync();
    }
    {
        updates::Controller c(config);check(c.updateRequired()&&c.requiredVersion().isEmpty(),"damaged record requires fresh verification");
        check(!run(c,[&](Dialog& d,State s){if(s==State::Error)exitSoon(d);}),"damaged cache cannot silently lift requirement");
    }
    write(manifest("1.0.0",13,now-30,now+3600));
    {updates::Controller c(config);check(run(c)&&!c.updateRequired(),"fresh trusted check repairs damaged saved record");}
    {updates::Controller c(config);check(run(c)&&c.state()==State::Idle,"up-to-date startup opens normally");}
    check(key.deleteTestKey(),"delete disposable signer");std::cout<<checks<<" startup update checks passed.\n";
}
