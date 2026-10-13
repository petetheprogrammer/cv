#include "updates/controller.h"
#include "app/update_dialog.h"
#include <QApplication>
#include <QFile>
#include <QDir>
#include <QJsonDocument>
#include <QSaveFile>
#include <QTimer>
#include <QSettings>
#include <QFontDatabase>
#include <QPushButton>
#include <QSslConfiguration>
#include <QSslCertificate>
// A separate, harmless app packaged twice to exercise the real Windows updater.
// It never opens Apollo settings, hardware, scripts or user models.
int main(int argc,char** argv){
    apollo::updates::Installer::startup();QApplication app(argc,argv);
    QFontDatabase::addApplicationFont(qEnvironmentVariable("WINDIR")+"/Fonts/segoeui.ttf");app.setFont(QFont("Segoe UI",10));
    const auto binary=QCoreApplication::applicationDirPath();const auto root=QDir(binary+"/../..").absolutePath();
    QFile input(root+"/test-config.json"),versionFile(binary+"/fixture-version.txt");
    if(!input.open(QIODevice::ReadOnly)||!versionFile.open(QIODevice::ReadOnly))return 2;
    const auto config=QJsonDocument::fromJson(input.readAll()).object();const auto version=QString::fromUtf8(versionFile.readAll()).trimmed();
    // Trust a disposable loopback test CA in THIS fixture process only. Never
    // changes the Windows certificate store or the shipped Apollo executable.
    if(config.contains("testCa")) {
        auto tls=QSslConfiguration::defaultConfiguration();
        const auto certificates=QSslCertificate::fromPath(config["testCa"].toString());
        if(certificates.isEmpty())return 2;
        tls.setCaCertificates(certificates);QSslConfiguration::setDefaultConfiguration(tls);
    }
    auto evidence=[&](QString state){QSaveFile out(root+"/"+config["evidence"].toString("result.json"));if(out.open(QIODevice::WriteOnly)){out.write(QJsonDocument(QJsonObject{{"state",state},{"version",version}}).toJson());out.commit();}};
    const auto mode=config["mode"].toString();const bool startup=mode.startsWith("startup-");
    if(version=="1.0.1"&&!startup){evidence("updated-and-restarted");return 0;}
    apollo::updates::Controller controller({QUrl(config["manifest"].toString()),QByteArray::fromBase64(config["spki"].toString().toLatin1()),
        version,config["channel"].toString("stable"),binary,root+"/user-data",true,{config["accessTeam"].toString(),config["accessAudience"].toString()}});
    if(startup){
        apollo::app::UpdateDialog gate(controller,nullptr,apollo::app::UpdateDialog::Mode::Startup);
        QObject::connect(&controller,&apollo::updates::Controller::changed,&gate,[&]{
            using S=apollo::updates::Controller::State;
            if(controller.state()==S::Available){
                QTimer::singleShot(100,&gate,[&]{
                    gate.grab().save(root+"/startup-available.png");
                    gate.findChild<QPushButton*>(mode=="startup-exit"?"updateLater":"updatePrimary")->click();
                });
            }
            if(controller.state()==S::Applying)evidence("apply-started");
            if(controller.state()==S::Error){
                gate.grab().save(root+"/startup-offline.png");
                QTimer::singleShot(0,&gate,[&]{gate.reject();});
            }
        });
        QTimer::singleShot(60000,&gate,[&]{evidence("timeout");std::exit(6);});
        const bool allowed=gate.runStartupCheck();
        if(version=="1.0.1"&&allowed&&!controller.updateRequired()){evidence("updated-and-restarted");return 0;}
        if(allowed){evidence("opened-before-updating");return 8;}
        if(mode=="startup-exit"&&controller.updateRequired()){evidence("startup-exited");return 0;}
        if(mode=="startup-offline"&&controller.state()==apollo::updates::Controller::State::Error&&controller.updateRequired()){
            evidence("startup-offline-blocked");return 0;
        }
        if(controller.state()==apollo::updates::Controller::State::Applying)return 0;
        evidence(controller.message());return 9;
    }
    apollo::app::UpdateDialog dialog(controller);dialog.show();bool blocked=true;bool requested=false,handlingReady=false;
    controller.restartBlockReason=[&]{return blocked?QString("Training is active."):QString{};};
    QObject::connect(&controller,&apollo::updates::Controller::changed,&app,[&]{
        using S=apollo::updates::Controller::State;const auto s=controller.state();
        if(s==S::Available&&!requested){requested=true;dialog.grab().save(root+"/available.png");QTimer::singleShot(100,&controller,[&]{controller.download();});}
        if(s==S::Downloading&&controller.progress()>0&&config["mode"]=="cancel"){
            controller.cancel();evidence("download-cancelled");app.exit(0);return;
        }
        if(s==S::Ready&&!handlingReady){
            handlingReady=true;
            const QDir cache(root+"/user-data/updates");
            for(const auto& name:cache.entryList({"download-*"},QDir::Dirs|QDir::NoDotAndDotDot)){
                QFile candidate(cache.filePath(name)+"/"+controller.release().fileName);
                if(candidate.exists()&&candidate.open(QIODevice::WriteOnly)){evidence("verified-package-was-writable");app.exit(7);return;}
            }
            if(blocked){if(controller.apply()){evidence("guard-failed");app.exit(3);return;}blocked=false;}
            dialog.grab().save(root+"/ready.png");
            if(config["mode"]=="ready-only"){evidence("verified-ready");app.exit(0);return;}
            QTimer::singleShot(100,&controller,[&]{if(controller.apply()){evidence("apply-started");app.quit();}else{evidence(controller.message());app.exit(4);}});
        }
        if(s==S::Error){
            if(config["mode"]=="corrupt"&&controller.message().contains("checksum")){evidence("corrupt-download-rejected");app.exit(0);}
            else {evidence(controller.message());app.exit(5);}
        }
    });
    QTimer::singleShot(0,&controller,[&]{controller.check();});QTimer::singleShot(config["accessTeam"].toString().isEmpty()?60000:300000,&app,[&]{evidence("timeout");app.exit(6);});return app.exec();
}
