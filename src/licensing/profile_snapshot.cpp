#include "profile_snapshot.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <array>
#include <utility>

namespace apollo::licensing {
QJsonObject profileSnapshot(const QByteArray& output,const QJsonObject& context,const QDateTime& collectedAt) {
    if(output.size()>32768 || !collectedAt.isValid())return {};
    const auto source=QJsonDocument::fromJson(output).object();
    if(source["schemaVersion"].toInt()!=1)return {};
    QJsonObject profile{{"schemaVersion",1},{"collectedAt",collectedAt.toUTC().toString(Qt::ISODateWithMs)}};
    static const QRegularExpression userPath("[A-Za-z]:[\\\\/]Users[\\\\/][^\\\\/]+",QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression secrets("(bearer\\s+\\S+|(?:password|token|secret|api[_-]?key)\\s*[:=]\\s*[^\\s;,]+|gh[pousr]_[a-z0-9]+|sk_(?:live|test)_[a-z0-9]+|[a-z0-9._%+-]+@[a-z0-9.-]+\\.[a-z]{2,})",QRegularExpression::CaseInsensitiveOption);
    const auto clean=[](QString text,int maximum){
        text.replace(userPath,"%USERPROFILE%");text.replace(secrets,"[redacted]");
        for(auto& character:text)if(character.category()==QChar::Other_Control)character=' ';
        return text.left(maximum);
    };
    // Keep the existing server schema and field allowlist. In particular, drop
    // unexpected identity, IP, credential and arbitrary context fields.
    for(const auto& [name,maximum]:std::array<std::pair<const char*,int>,18>{{
        {"windowsVersion",256},{"windowsBuild",128},{"architecture",32},{"cpu",256},
        {"gpu",256},{"gpuDriver",128},{"cudaRuntime",128},{"dependencyVersions",1000},
        {"apolloVersion",64},{"scriptId",128},{"scriptVersion",128},{"modelId",128},{"modelVersion",128},
        {"captureDevice",256},{"captureDriver",128},{"captureConfiguration",256},
        {"titanFirmware",128},{"titanConnection",64}}}) {
        auto text=(context.contains(name)?context[name]:source[name]).toString("unknown");
        if(QString(name)=="dependencyVersions")text+="; Qt "+context["_qtVersion"].toString("unknown");
        profile[name]=clean(text.trimmed().isEmpty()?QString("unknown"):text,maximum);
    }
    const auto ram=source["ramBytes"];
    profile["ramBytes"]=ram.isDouble() && ram.toDouble()>=0 && ram.toDouble()<=(1LL<<50)?ram:QJsonValue(QJsonValue::Null);
    QJsonArray paths;
    for(const auto& item:(context.contains("paths")?context["paths"]:source["paths"]).toArray()) {
        if(paths.size()==12)break;
        if(item.isString())paths.append(clean(item.toString(),1024));
    }
    profile["paths"]=paths;
    QJsonArray events;
    static const QRegularExpression errorCode("^[A-Z][A-Z0-9_]{1,63}$");
    const QStringList components{"capture","vision","model","script","titan","account","updater","support"};
    for(const auto& value:(context.contains("events")?context["events"]:source["events"]).toArray()) {
        if(events.size()==100)break;
        const auto item=value.toObject();const auto at=QDateTime::fromString(item["at"].toString(),Qt::ISODateWithMs);
        if(errorCode.match(item["code"].toString()).hasMatch() && components.contains(item["component"].toString()) &&
           at.isValid() && at>=collectedAt.addDays(-7) && at<=collectedAt.addSecs(300))
            events.append(QJsonObject{{"code",item["code"]},{"component",item["component"]},{"at",item["at"]}});
    }
    profile["events"]=events;
    return profile;
}
bool freshProfileSnapshot(const QJsonObject& snapshot,const QDateTime& now) {
    const auto at=QDateTime::fromString(snapshot["collectedAt"].toString(),Qt::ISODateWithMs);
    return !snapshot.isEmpty() && at.isValid() && at>=now.addDays(-1) && at<=now.addSecs(300);
}
}
