#include "updates/package_reuse.h"
#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <iostream>
#include <thread>
#include <chrono>

int main(int argc,char** argv) {
    QCoreApplication app(argc,argv);
    if(argc!=2)return 2;
    QFile config(QString::fromLocal8Bit(argv[1]));if(!config.open(QIODevice::ReadOnly))return 2;
    const auto c=QJsonDocument::fromJson(config.readAll()).object();
    apollo::updates::Release release;release.url=QUrl(c["url"].toString());
    release.size=c["size"].toInteger();release.sha256=c["sha256"].toString().toLatin1();
    QStringList bases;for(const auto& value:c["bases"].toArray())bases.append(value.toString());
    if(c.contains("binaryDirectory"))bases=apollo::updates::installedPackageBases(c["binaryDirectory"].toString(),c["version"].toString(),"beta",c["dataDirectory"].toString());
    std::atomic_bool cancelled{c["cancelImmediately"].toBool()},finished{false};
    std::thread timer;
    const auto delay=c["cancelAfterMs"].toInt();
    if(delay>0)timer=std::thread([&]{
        for(int elapsed=0;elapsed<delay&&!finished;elapsed+=10)std::this_thread::sleep_for(std::chrono::milliseconds(10));
        if(!finished)cancelled=true;
    });
    const auto result=apollo::updates::reusePackage(release,QNetworkRequest(release.url),bases,c["output"].toString(),cancelled,
        [&](qint64 count){if(c["cancelAfterBytes"].toInteger()>0&&count>=c["cancelAfterBytes"].toInteger())cancelled=true;},c["loopbackTest"].toBool());
    finished=true;if(timer.joinable())timer.join();
    const QJsonObject report{{"status",result.status==apollo::updates::ReuseResult::Ready?"ready":result.status==apollo::updates::ReuseResult::Cancelled?"cancelled":"fallback"},
        {"downloaded",result.downloaded},{"reused",result.reused}};
    std::cout<<QJsonDocument(report).toJson(QJsonDocument::Compact).constData()<<'\n';
    return 0;
}
