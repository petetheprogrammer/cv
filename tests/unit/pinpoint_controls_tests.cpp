#include "app/pinpoint_controls.h"
#include "pinpoint_fixture.h"
#include <QApplication>
#include <QCheckBox>
#include <QLabel>
#include <QPushButton>
#include <QTemporaryDir>
#include <QJsonDocument>
#include <QBuffer>
#include <QFontDatabase>
#include <iostream>
#include <cstdlib>
int checks{};void check(bool value,const char* why){++checks;if(!value){std::cerr<<why<<'\n';std::exit(1);}}
int main(int argc,char** argv){qputenv("QT_QPA_PLATFORM","offscreen");qputenv("APOLLO_TEST_NO_HARDWARE","1");QApplication app(argc,argv);
    if(argc==2){QFontDatabase::addApplicationFont(qEnvironmentVariable("WINDIR")+"/Fonts/segoeui.ttf");app.setFont(QFont("Segoe UI",10));app.setStyle("Fusion");}
    QTemporaryDir dir;check(dir.isValid(),"isolated profile");
    QSettings settings(dir.path()+"/pinpoint-practice.ini",QSettings::IniFormat);settings.setValue("profile",QJsonDocument(pinpointSettings()["pinpoint_profile"].toObject()).toJson(QJsonDocument::Compact));settings.sync();
    apollo::licensing::AccountClient account(dir.path());apollo::output::Bridge bridge;
    apollo::app::PinpointControls dialog(dir.path(),account,bridge);
    auto* arm=dialog.findChild<QCheckBox*>("pinpointArm");auto* pitch=dialog.findChild<QPushButton*>("pinpointPitch");auto* status=dialog.findChild<QLabel*>("pinpointStatus");
    check(arm&&!arm->isChecked()&&pitch&&!pitch->isEnabled(),"saved profile never auto-arms on construction");
    int take=0,restore=0,prepare=0,cancel=0;dialog.takeOutput=[&]{++take;};dialog.returnOutput=[&]{++restore;};dialog.prepareTitan=[&]{++prepare;return apollo::app::VisionPreparation{};};dialog.cancelSetup=[&]{++cancel;};
    dialog.openPractice();QApplication::processEvents();check(dialog.ownsOutput()&&take==1&&prepare==0,"opening claims exclusive mode without programming hardware");
    dialog.openPractice();check(take==1,"reopening visible controls cannot restart mode");
    apollo::cv::FrameResult frame;frame.previewSequence=1;frame.previewCapturedMs=apollo::cv::WorkerHost::monotonicMs();QBuffer buffer(&frame.previewJpeg);buffer.open(QIODevice::WriteOnly);pinpointFrame(true).save(&buffer,"JPG");dialog.offerFrame(frame);
    dialog.findChild<QPushButton*>("pinpointFreeze")->click();check(!arm->isChecked(),"reviewing capture always disarms");
    dialog.findChild<QPushButton*>("pinpointSave")->click();check(status->text().contains("Return to live"),"saved region can be recalibrated from reviewed frame");
    dialog.disarm("Test cancelled");check(!arm->isChecked()&&!pitch->isEnabled()&&status->text()=="Test cancelled","explicit stop disarms controls");
    if(argc==2){dialog.grab().save(QString::fromLocal8Bit(argv[1]));}
    dialog.reject();check(!dialog.ownsOutput()&&restore==1&&cancel==1,"closing releases ownership and cancels pending setup");
    bridge.configureRemote(true,{});dialog.openPractice();check(!dialog.ownsOutput()&&status->text().contains("Titan Two"),"Remote Play cannot arm unimplemented pitching path");arm->setChecked(true);check(!arm->isChecked(),"Remote Play cannot enable output via checkbox");dialog.reject();
    std::cout<<"Pinpoint controls: "<<checks<<" checks passed; no account sign-in or hardware.\n";
}
