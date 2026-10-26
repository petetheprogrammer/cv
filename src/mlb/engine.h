#pragma once
#include "contact.h"
#include "difficulty.h"
#include <QByteArray>
#include <memory>
#include <vector>

namespace apollo::mlb {
using Box = std::array<double,4>; // normalized x, y, width, height
struct Settings {
    Difficulty difficulty{Difficulty::AllStar};
    double confidence{.35};
    quint32 revision{1};
    bool enabled{}, strikesOnly{true}, pitchWindow{true}, focus{}, baseline{}, autoZone{};
    bool pciEnabled{}, pciInvertY{}, pciSquared{}, pciSnap{};
    int button{1}, pulseMs{350}, cooldownMs{2500}, lateGraceMs{75}, editBox{}, timingMs{};
    int pciX{85}, pciY{86}, pciXOffset{}, pciYOffset{}, pciSmoothingMs{20};
    Box pitchBox{.35,.15,.30,.40}, zoneBox{.40,.52,.20,.32};
    static std::optional<Settings> read(const QJsonObject&,QString& error);
};
struct Detection { std::array<double,4> box{}; double confidence{}; };
struct Frame {
    qint64 capturedNs{}, decisionNs{};
    int width{}, height{};
    quint32 revision{};
    bool fresh{}, newFrame{true}, modelReady{}, overflow{};
    QByteArray modelHash; // raw SHA-256 of the selected model manifest
    std::optional<Box> zoneCandidate;
    std::vector<Detection> detections;
    static std::optional<Frame> decode(const QByteArray& packet,int width,int height,qint64 captured,qint64 now,QString& error);
};
struct Output {
    QByteArray feedback;
    QString status;
    std::optional<Projection> prediction;
    std::optional<Box> alignedZone;
};
// Internal compiled algorithm. Shipping executables invoke it only through
// licensing::ProtectedExecution; no DLL/export/Python entry point is installed.
class Engine {
public:
    Engine();~Engine();
    Engine(const Engine&)=delete;
    bool configure(const Settings&,const Calibration&,const QByteArray& modelHash,QString& error);
    bool configurePreview(const Settings&,const QByteArray& modelHash,QString& error);
    Output step(const Frame&);
    QJsonObject diagnostic() const;
    void stop();
private:
    struct State;
    std::unique_ptr<State> state_;
};
}
