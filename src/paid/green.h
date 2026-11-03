#pragma once
#include <QByteArray>
#include <QString>
#include <array>
#include <deque>
#include <optional>
namespace apollo::paid {
struct MeterObservation {
    double x{},y{},width{},height{},tip{},entry{},bottom{};bool fullBar{};
    double gap() const{return tip-entry;}
    double center() const{return x+width/2;}
};
struct MeterDecision {bool active{},release{};quint16 cycle{};QString reason;int remaining{};};
class GreenPlanner {
public:
    explicit GreenPlanner(double delay=0):delay_(delay){}
    bool updateDelay(double delay);
    bool updateReleasePercent(double percent);
    void resetTracking();
    MeterDecision step(std::optional<MeterObservation>,double timestamp,quint64 sequence);
private:
    struct Motion {double speed{};bool consistent{};std::optional<double> contact;};
    void newCycle();Motion motion(double now,double span,bool fullBar) const;
    double delay_{};std::optional<double> pendingDelay_;
    double releasePercent_{100};std::optional<double> pendingReleasePercent_;
    std::deque<std::array<double,2>> history_;
    quint16 cycle_{};std::optional<double> lastTime_,missingSince_,contact_,deadline_;
    quint64 lastSequence_{};std::optional<MeterObservation> lastObservation_;
    bool released_{},armed_{},precontact_{};
};
QByteArray greenPacket(quint32 session,quint32 sequence,const MeterDecision&);
}
