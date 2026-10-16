#pragma once
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QSaveFile>
#include <QUuid>
#include <optional>
#include <span>

namespace apollo::licensing {
// Called only after the selected output accepts a scheduled APSW command.
// Frames repeat an action ID; neutral/PCI/stop packets never increment it.
class SwingTriggerCounter {
public:
    bool observe(std::span<const std::uint8_t> packet) {
        if(packet.size()!=36 || packet[0]!='A' || packet[1]!='P' || packet[2]!='S' || packet[3]!='W' || packet[4]!=3 || packet[5]!=3)return false;
        quint32 session=0;for(int i=8;i<12;++i)session=(session<<8)|packet[i];
        const auto action=(unsigned(packet[16])<<8)|packet[17];
        if(!session || !action || (session==session_ && action<=action_))return false;
        session_=session;action_=action;return true;
    }
private:
    quint32 session_{};unsigned action_{};
};

// Only random counter/device IDs and numeric totals are persisted. No tokens,
// email, hardware details or controller stream. IO runs on the account timer,
// not in the frame/output callback. Each process owns a distinct counter file.
class ActivityJournal {
public:
    struct Entry { QString id; qint64 total{}; };
    explicit ActivityJournal(QString root):root_(std::move(root)){}
    ~ActivityJournal(){persist();}
    void bind(const QString& device) {
        persist();device_=QUuid(device).toString(QUuid::WithoutBraces);
        if(QUuid(device).isNull())device_.clear();
        id_=QUuid::createUuid().toString(QUuid::WithoutBraces);total_=saved_=0;counter_={};
    }
    void observe(std::span<const std::uint8_t> packet) {if(!device_.isEmpty() && total_<1'000'000 && counter_.observe(packet))++total_;}
    bool persist() {
        if(device_.isEmpty() || total_==saved_)return true;
        QDir().mkpath(directory());QLockFile lock(directory()+"/journal.lock");if(!lock.tryLock(0))return false;
        QSaveFile file(path(id_));if(!file.open(QIODevice::WriteOnly))return false;
        const auto bytes=QJsonDocument(QJsonObject{{"id",id_},{"total",total_}}).toJson(QJsonDocument::Compact);
        if(file.write(bytes)!=bytes.size() || !file.commit())return false;
        saved_=total_;return true;
    }
    std::optional<Entry> pending() {
        if(device_.isEmpty())return {};
        persist();QLockFile lock(directory()+"/journal.lock");if(!lock.tryLock(0))return {};
        for(const auto& name:QDir(directory()).entryList({"*.json"},QDir::Files|QDir::NoSymLinks,QDir::Name))
            if(auto entry=read(name.chopped(5)))return entry;
        return {};
    }
    void acknowledge(const Entry& sent,qint64 accepted) {
        if(device_.isEmpty() || accepted<sent.total)return;
        QLockFile lock(directory()+"/journal.lock");if(!lock.tryLock(0))return;
        const auto current=read(sent.id);
        if(current && current->total<=accepted)QFile::remove(path(sent.id));
    }
    void discard() {
        if(!device_.isEmpty()) {
            QLockFile lock(directory()+"/journal.lock");
            if(lock.tryLock(0))for(const auto& name:QDir(directory()).entryList({"*.json"},QDir::Files|QDir::NoSymLinks))
                if(!QUuid(name.chopped(5)).isNull())QFile::remove(directory()+"/"+name);
        }
        device_.clear();total_=saved_=0;counter_={};
    }
private:
    QString directory() const{return root_+"/"+device_;}
    QString path(const QString& id) const{return directory()+"/"+id+".json";}
    std::optional<Entry> read(const QString& id) const {
        if(QUuid(id).isNull() || QUuid(id).toString(QUuid::WithoutBraces)!=id)return {};
        QFile file(path(id));if(file.size()>256 || !file.open(QIODevice::ReadOnly))return {};
        const auto object=QJsonDocument::fromJson(file.read(257)).object();const auto total=object["total"].toInteger(-1);
        if(object["id"]!=id || total<1 || total>1'000'000)return {};
        return Entry{id,total};
    }
    QString root_,device_,id_;qint64 total_{},saved_{};SwingTriggerCounter counter_;
};
}
