#include "cv/capture_devices.h"
#include "cv/worker_host.h"
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QTimer>
#include <cstdio>

// Opt-in actual capture check. No Titan connection or controller output.
int main(int argc,char** argv) {
    QCoreApplication app(argc,argv);
    const auto args=app.arguments();
    const auto sources=apollo::cv::enumerateCaptureDevices();
    QJsonArray devices;
    for(const auto& source:sources.devices)devices.append(QJsonObject{{"index",source.index},{"name",source.name}});
    if(args.size()==2&&args[1]=="--list") {
        const auto encoded=QJsonDocument(QJsonObject{{"devices",devices},{"error",sources.error}}).toJson();
        std::fwrite(encoded.data(),1,encoded.size(),stdout);return sources.error.isEmpty()?0:1;
    }
    if(args.size()!=4)return 2;
    bool validIndex{},validSeconds{};const int index=args[1].toInt(&validIndex),seconds=args[2].toInt(&validSeconds);
    if(!validIndex||!validSeconds||index<0||seconds<1||seconds>30||QFileInfo::exists(args[3]))return 2;
    bool matched=false;QString name;
    for(const auto& source:sources.devices)if(source.index==index){matched=true;name=source.name;}
    if(!matched)return 3;
    const QDir root=QDir::current();
    apollo::cv::WorkerConfig config;
    config.pythonExecutable=root.filePath(".deps/ApolloPython/Scripts/python.exe");
    config.workerPath=root.filePath("tools/cv/worker.py");config.apiPath=root.filePath("python");
    config.scriptPath=root.filePath("scripts/cv/frame_diagnostic.py");config.deviceIndex=index;
    apollo::cv::WorkerHost host;
    quint64 frames{},first{},last{},previews{},firstPreview{},lastPreview{},previewSequence{};double maximumProcessing{};int width{},height{};QByteArray jpeg;QString error,pythonVersion;bool stopping=false,finished=false;
    auto finish=[&]{
        if(finished)return;finished=true;
        QDir().mkpath(QFileInfo(args[3]).absolutePath());
        QSaveFile file(args[3]);
        const bool pass=frames>2&&previews>2&&error.isEmpty();
        const QJsonObject result{{"passed",pass},{"actualCapture",true},{"source",name},{"deviceIndex",index},{"frames",static_cast<qint64>(frames)},
            {"observedResultHz",last>first?(frames-1)*1000.0/(last-first):0.0},{"width",width},{"height",height},{"maximumProcessingMs",maximumProcessing},
            {"previewFrames",static_cast<qint64>(previews)},{"observedPreviewHz",lastPreview>firstPreview?(previews-1)*1000.0/(lastPreview-firstPreview):0.0},
            {"pythonVersion",pythonVersion},{"controllerOutputEnabled",false},{"error",error}};
        if(file.open(QIODevice::WriteOnly)){file.write(QJsonDocument(result).toJson());file.commit();}
        if(!jpeg.isEmpty()){QSaveFile preview(args[3]+".preview.jpg");if(preview.open(QIODevice::WriteOnly)){preview.write(jpeg);preview.commit();}}
        app.exit(pass?0:1);
    };
    host.onFrame=[&](const apollo::cv::FrameResult& frame){
        ++frames;if(!first)first=frame.capturedMs;last=frame.capturedMs;width=frame.width;height=frame.height;
        maximumProcessing=qMax(maximumProcessing,frame.processingMs);
        if(!frame.previewJpeg.isEmpty()&&frame.previewSequence!=previewSequence){
            ++previews;if(!firstPreview)firstPreview=frame.previewCapturedMs;lastPreview=frame.previewCapturedMs;
            previewSequence=frame.previewSequence;jpeg=frame.previewJpeg;
        }
    };
    host.onStatusChanged=[&]{
        const auto status=host.status();if(!status.pythonVersion.isEmpty())pythonVersion=status.pythonVersion;
        if(status.state==apollo::cv::WorkerState::Fault){error=status.detail;QTimer::singleShot(0,&app,finish);}
        if(stopping&&status.state==apollo::cv::WorkerState::Stopped)QTimer::singleShot(0,&app,finish);
    };
    QTimer::singleShot(0,&app,[&]{if(!host.start(config)){error=host.status().detail;finish();}});
    QTimer::singleShot(seconds*1000,&app,[&]{stopping=true;host.stop();});
    QTimer::singleShot((seconds+5)*1000,&app,[&]{if(!finished){error="Capture probe did not stop within its deadline";finish();}});
    return app.exec();
}
