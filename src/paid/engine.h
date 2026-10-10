#pragma once
#include "aim.h"
#include "green.h"
#include "cv/worker_host.h"
#include "mlb/engine.h"
namespace apollo::paid {
// Consumes bounded measurements only. Authorization belongs to ProtectedExecution.
class Engine {
public:
    bool configure(const QString& product,const QJsonObject& settings,const QByteArray& modelHash,QString& error);
    mlb::Output process(const QByteArray&,int width,int height,qint64 capturedNs,qint64 nowNs,const cv::ControllerInput&);
    void stop();
private:
    QString product_;QByteArray modelHash_;QJsonObject settings_;
    AimSettings aimSettings_;AimTracker aim_;GreenPlanner green_;
    quint32 session_{},sequence_{};quint64 pressGeneration_{};qint64 lastFrame_{};bool initial_{true};
};
}
