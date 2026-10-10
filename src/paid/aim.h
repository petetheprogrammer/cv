#pragma once
#include <QJsonObject>
#include <QByteArray>
#include <array>
#include <optional>
#include <vector>
namespace apollo::paid {
using Point=std::array<double,2>;
struct Target {std::array<double,4> box{};double confidence{};int label{};};
struct AimSettings {
    int button{16};quint32 revision{1};double y{.5},radius{240},strength{20},smoothing{35},confidence{.5},lead{0},deadzone{15},settle{3};
    static std::optional<AimSettings> read(const QJsonObject&,QString&);
};
struct AimResult {std::optional<Target> target;std::optional<Point> aim;Point correction{};};
class AimTracker {
public:
    AimResult step(const std::vector<Target>&,int width,int height,qint64 captured,const AimSettings&);
    void reset(){lock_.reset();position_.reset();velocity_={};time_=frame_=0;}
private:
    std::optional<Target> lock_;std::optional<Point> position_;Point velocity_{};qint64 time_{},frame_{};
};
QByteArray aimPacket(quint32 session,quint32 sequence,const AimSettings&,const AimResult&,bool fresh);
}
