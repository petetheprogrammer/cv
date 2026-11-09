#pragma once
#include "remote/playback.h"
#include <QImage>
#include <QString>
#include <atomic>
#include <mutex>
#include <memory>

struct ScreenState {
    std::mutex mutex;
    QImage image;
    QString error;
    std::atomic<quint64> frames{},audioFrames{},lostFrames{};
    std::atomic<float> volume{0.7f};
};
class Player final {
public:
    explicit Player(ScreenState& screen);~Player();
    void configure(const apollo::remote::MediaDescription& description);
    void video(const QByteArray& bytes,int profile);
    void audio(const QByteArray& bytes);
private:
    struct Impl;std::unique_ptr<Impl> impl_;
};
