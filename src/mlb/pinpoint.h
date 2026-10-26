#pragma once
#include <QByteArray>
#include <QImage>
#include <QJsonObject>
#include <QRectF>
#include <QString>
#include <cstdint>

namespace apollo::mlb {
// First practice profile: MLB 26 four-seam, Titan Two. No invented curves or
// fallback release timer: an observed calibrated cue is mandatory.
struct PinpointProfile {
    int gestureMs{350}, minimumHoldMs{100}, releaseMs{100}, timeoutMs{4000};
    QRectF cueRect;
    QSize frameSize;
    QImage cue;
    static bool read(const QJsonObject&, PinpointProfile&, QString& error);
};
struct PinpointInput {
    std::uint64_t nowNs{};
    bool connected{}, armed{}, trigger{}, cancel{};
    float physicalX{}, physicalY{};
};
struct PinpointOutput { QByteArray packet; QString status; bool active{}; float x{},y{}; };
class PinpointEngine {
public:
    bool configure(const QJsonObject&,QString&);
    void observe(const QImage&,std::uint64_t capturedNs,std::uint64_t sequence,std::uint64_t nowNs);
    PinpointOutput step(const PinpointInput&);
    void stop();
    static double cueDifference(const QImage&,const QImage&);
private:
    enum Phase {Idle, Drawing, Waiting, Releasing, Cooldown} phase_{Idle};
    PinpointProfile profile_;
    bool configured_{},released_{},departed_{};
    std::uint32_t session_{},sequence_{},action_{};
    std::uint64_t previousNs_{},startedNs_{},releaseNs_{},frameNs_{},frameSequence_{},matchedSequence_{};
    int matchingFrames_{};
    double difference_{1};
    PinpointOutput output(int flags,float y,const QString&);
    PinpointOutput cancel(const QString&);
};
}
