#include "licensing/protected_package.h"
#include "cv/worker_host.h"
#include <QCoreApplication>
#include <QCommandLineParser>
#include <QFile>
#include <QDateTime>
#include <iostream>
int main(int argc,char** argv){
    QCoreApplication app(argc,argv);QCommandLineParser parser;
    parser.setApplicationDescription("Validate native package authorization and local device possession. Direct invocation never opens capture or USB; execution is supervised by Apollo.");parser.addHelpOption();
    parser.addOption(QCommandLineOption("package","Signed commercial package","file"));
    parser.addOption(QCommandLineOption("lease","Signed lease file","file"));
    parser.addOption(QCommandLineOption("device","Account registration ID","id"));
    parser.addOption(QCommandLineOption("device-key","Device public key ID","id"));
    parser.process(app);
    QFile file(parser.value("lease"));QByteArray token;if(file.open(QIODevice::ReadOnly) && file.size()<=8192)token=file.readAll();
    apollo::licensing::ProtectedExecution boundary({QByteArray::fromBase64(APOLLO_PACKAGE_SPKI),QByteArray::fromBase64(APOLLO_LEASE_SPKI),
        QStringLiteral(APOLLO_AUTH_ISSUER),parser.value("device"),parser.value("device-key")});
    const auto error=boundary.start(parser.value("package"),token,QDateTime::currentSecsSinceEpoch(),static_cast<qint64>(apollo::cv::WorkerHost::monotonicMs()));
    if(!error.isEmpty()){std::cerr<<error.toStdString()<<'\n';return 1;}
    std::cout<<"Native package and local device authorization verified. Start vision from Apollo.\n";return 0;
}
