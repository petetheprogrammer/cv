#pragma once
#include "core/controller_state.h"
#include <QByteArray>
#include <QList>
#include <functional>
#include <limits>

namespace apollo::remote {
struct VideoProfile { int width{}, height{}; QByteArray header; };
struct MediaDescription { QList<VideoProfile> video; int channels{}, rate{}, samples{}; };
struct ControllerReading {
    core::ControllerState state;
    quint64 ageNs{std::numeric_limits<quint64>::max()};
};
// Callbacks run on the session worker. The owner must keep them alive until
// probeControl returns. They never carry credentials or raw protocol logs.
struct PlaybackHooks {
    std::function<ControllerReading()> controller;
    std::function<void(const MediaDescription&)> description;
    std::function<void(const QByteArray&, int profile)> video;
    std::function<void(const QByteArray&)> audio;
    std::function<void()> lostVideoFrame;
};
}
