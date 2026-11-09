#pragma once
#include "remote/playback.h"
#include <QString>
#include <QSet>
#include <mutex>
#include <SDL3/SDL_gamepad.h>

class Input final {
public:
    Input(); ~Input();
    void poll(bool focused);
    void key(int key, bool down);
    void releaseKeyboard();
    apollo::remote::ControllerReading snapshot() const;
    QString name() const {return name_;}
private:
    SDL_Gamepad* gamepad_{};
    QString name_{"Keyboard controls"};
    QSet<int> keys_;
    mutable std::mutex mutex_;
    apollo::core::ControllerState state_;
    quint64 readAt_{},sequence_{};
};
