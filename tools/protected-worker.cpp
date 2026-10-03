#include "licensing/protected_package.h"
#include <QCoreApplication>
#include <QCommandLineParser>
#include <QFile>
#include <QDateTime>
#include <iostream>
int main(int argc,char** argv){
    QCoreApplication app(argc,argv);QCommandLineParser parser;
    parser.setApplicationDescription("Fail-closed commercial native execution boundary. No engine/output is shipped.");parser.addHelpOption();
    parser.addOption(QCommandLineOption("package","Signed commercial package","file"));
    parser.addOption(QCommandLineOption("lease","Signed lease file","file"));
    parser.addOption(QCommandLineOption("device","Account registration ID","id"));
    parser.addOption(QCommandLineOption("device-key","Device public key ID","id"));
    parser.process(app);
    QFile file(parser.value("lease"));QByteArray token;if(file.open(QIODevice::ReadOnly) && file.size()<=8192)token=file.readAll();
    apollo::licensing::ProtectedExecution boundary({QByteArray::fromBase64(APOLLO_PACKAGE_SPKI),QByteArray::fromBase64(APOLLO_LEASE_SPKI),
        QStringLiteral(APOLLO_AUTH_ISSUER),parser.value("device"),parser.value("device-key")});
    const auto error=boundary.start(parser.value("package"),token,QDateTime::currentSecsSinceEpoch(),1);
    std::cerr<<error.toStdString()<<'\n';return 1;
}
