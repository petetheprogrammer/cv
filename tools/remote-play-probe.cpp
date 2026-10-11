#include "remote/discovery.h"
#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <cstdio>
int main(int argc,char** argv){
    QCoreApplication app(argc,argv);
    if(app.arguments().size()!=2||app.arguments()[1]=="--help"){
        std::puts("apollo_remote_probe PRIVATE_PS5_IPV4\nSends one read-only LAN discovery query. Does not pair, wake, authenticate or send controller input.");return app.arguments().size()==2?0:2;
    }
    QString error;const auto console=apollo::remote::discoverConsole(QHostAddress(app.arguments()[1]),error);
    QJsonObject result{{"discovered",console.has_value()},{"paired",false},{"controllerOutputAvailable",false},{"implementation","Apollo native discovery"}};
    if(console){result["consoleName"]=console->name;result["systemVersion"]=console->systemVersion;result["requestPort"]=console->requestPort;result["power"]=console->power==apollo::remote::ConsolePower::Ready?"ready":"standby";}
    else result["error"]=error;
    const auto bytes=QJsonDocument(result).toJson();std::fwrite(bytes.data(),1,bytes.size(),stdout);return console?0:1;
}
