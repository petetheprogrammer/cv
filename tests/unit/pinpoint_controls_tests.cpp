#include "app/pinpoint_controls.h"
#include <QApplication>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QFile>
#include <QEventLoop>
#include <iostream>
#include <cstdlib>
int checks{};void check(bool value,const char* why){++checks;if(!value){std::cerr<<why<<'\n';std::exit(1);}}
int main(int argc,char** argv){qputenv("QT_QPA_PLATFORM","offscreen");qputenv("APOLLO_TEST_NO_HARDWARE","1");QApplication app(argc,argv);
    QTemporaryDir dir;check(dir.isValid(),"isolated profile");
    apollo::licensing::AccountClient account(dir.path());apollo::output::Bridge bridge;
    apollo::app::PinpointControls dialog(dir.path(),account,bridge);
    auto* start=dialog.findChild<QPushButton*>("pinpointSetup");auto* status=dialog.findChild<QLabel*>("pinpointStatus");
    check(start&&start->isEnabled()&&status->text()=="Pitching is off.","construction never arms or connects");
    check(dialog.findChild<QDoubleSpinBox*>("pitchDrawingScale")->value()==1.2&&dialog.findChild<QSpinBox*>("pitchReleaseOffset")->value()==-50,"tested tuning defaults equipped");
    int take=0,restore=0,prepare=0,cancel=0;dialog.takeOutput=[&]{++take;};dialog.returnOutput=[&]{++restore;};dialog.prepareTitan=[&]{++prepare;return apollo::app::VisionPreparation{};};dialog.cancelSetup=[&]{++cancel;};
    dialog.openPractice();QApplication::processEvents();check(dialog.ownsOutput()&&take==1&&prepare==0,"opening claims exclusive mode without hardware programming");
    dialog.openPractice();check(take==1,"reopening does not restart output");
    start->click();check(status->text().contains("capture card")&&prepare==0,"missing capture cannot prepare hardware");
    QFile reader(dir.path()+"/reader.py");check(reader.open(QIODevice::WriteOnly),"reader fixture");reader.write("raise RuntimeError('must not run')");reader.close();
    dialog.captureSetup=[&]{return apollo::app::PitchCapture{QCoreApplication::applicationFilePath(),reader.fileName(),"Test capture",1920,1080,60,0};};
    start->click();QEventLoop loop;QTimer::singleShot(250,&loop,&QEventLoop::quit);loop.exec();
    check(prepare==0&&start->isEnabled()&&!status->text().isEmpty(),"unsigned account denied before hardware setup and capture launch");
    dialog.disarm("Test cancelled");check(start->isEnabled()&&status->text()=="Test cancelled","stop leaves deliberate restart");
    if(argc==2)dialog.grab().save(QString::fromLocal8Bit(argv[1]));
    dialog.leavePractice();check(!dialog.ownsOutput()&&restore==1&&cancel>0,"close releases ownership and cancels setup");
    bridge.configureRemote(true,{});dialog.openPractice();check(!dialog.ownsOutput()&&status->text().contains("Titan Two"),"unsupported Remote Play denied");start->click();check(prepare==0&&!dialog.ownsOutput(),"unsupported start never programs hardware");dialog.leavePractice();
    std::cout<<"Assisted Pitching controls: "<<checks<<" checks passed.\n";
}
