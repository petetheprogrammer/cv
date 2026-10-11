#include "remote/usb_controller.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QThread>
#include <iostream>
int main(int argc,char** argv) {
    QCoreApplication app(argc,argv);apollo::remote::UsbController controller;QString error;
    if(!controller.open(error)) {std::cerr<<error.toStdString()<<'\n';return 1;}
    QElapsedTimer timer;timer.start();
    while(timer.elapsed()<500) {controller.poll(timer.nsecsElapsed());QThread::msleep(2);}
    if(!controller.error().isEmpty()) {std::cerr<<controller.error().toStdString()<<'\n';return 1;}
    std::cout<<"Read-only wired DualSense probe: "<<controller.reportCount()<<" valid reports. No network or controller output.\n";
    return controller.reportCount()?0:1;
}
