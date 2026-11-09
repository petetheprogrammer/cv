#include "input.h"
#include <SDL3/SDL.h>
#include <QKeyEvent>
#include <chrono>
#include <algorithm>
#include <cmath>

namespace {
quint64 nowNs(){return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();}
float stick(Sint16 value){const auto v=std::clamp(float(value)/32767.f,-1.f,1.f);return std::abs(v)<0.08f?0.f:v;}
}
Input::Input(){SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS,"1");}
Input::~Input(){if(gamepad_)SDL_CloseGamepad(gamepad_);}
void Input::key(int key,bool down){if(down)keys_.insert(key);else keys_.remove(key);}
void Input::releaseKeyboard(){keys_.clear();}
void Input::poll(bool focused){
    SDL_PumpEvents(); SDL_FlushEvents(SDL_EVENT_FIRST,SDL_EVENT_LAST);
    if(gamepad_ && !SDL_GamepadConnected(gamepad_)){SDL_CloseGamepad(gamepad_);gamepad_=nullptr;}
    if(!gamepad_){int count=0;auto* ids=SDL_GetGamepads(&count);if(ids && count>0)gamepad_=SDL_OpenGamepad(ids[0]);SDL_free(ids);}
    apollo::core::ControllerState value;value.sequence=++sequence_;value.connected=true;
    auto button=[&](apollo::core::Button b,bool down){if(down)value.buttons|=1u<<unsigned(b);};
    if(gamepad_){
        name_=QString::fromUtf8(SDL_GetGamepadName(gamepad_));
        constexpr SDL_GamepadButton buttons[]={SDL_GAMEPAD_BUTTON_SOUTH,SDL_GAMEPAD_BUTTON_EAST,SDL_GAMEPAD_BUTTON_WEST,SDL_GAMEPAD_BUTTON_NORTH,
            SDL_GAMEPAD_BUTTON_LEFT_SHOULDER,SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER,SDL_GAMEPAD_BUTTON_BACK,SDL_GAMEPAD_BUTTON_START,
            SDL_GAMEPAD_BUTTON_LEFT_STICK,SDL_GAMEPAD_BUTTON_RIGHT_STICK,SDL_GAMEPAD_BUTTON_DPAD_UP,SDL_GAMEPAD_BUTTON_DPAD_DOWN,
            SDL_GAMEPAD_BUTTON_DPAD_LEFT,SDL_GAMEPAD_BUTTON_DPAD_RIGHT,SDL_GAMEPAD_BUTTON_GUIDE,SDL_GAMEPAD_BUTTON_TOUCHPAD};
        for(int i=0;i<16;++i)button(apollo::core::Button(i),SDL_GetGamepadButton(gamepad_,buttons[i]));
        constexpr SDL_GamepadAxis axes[]={SDL_GAMEPAD_AXIS_LEFTX,SDL_GAMEPAD_AXIS_LEFTY,SDL_GAMEPAD_AXIS_RIGHTX,SDL_GAMEPAD_AXIS_RIGHTY};
        for(int i=0;i<4;++i)value.sticks[i]=stick(SDL_GetGamepadAxis(gamepad_,axes[i]));
        value.triggers[0]=std::clamp(float(SDL_GetGamepadAxis(gamepad_,SDL_GAMEPAD_AXIS_LEFT_TRIGGER))/32767.f,0.f,1.f);
        value.triggers[1]=std::clamp(float(SDL_GetGamepadAxis(gamepad_,SDL_GAMEPAD_AXIS_RIGHT_TRIGGER))/32767.f,0.f,1.f);
    }else name_="Keyboard controls";
    if(focused){
        using B=apollo::core::Button;
        button(B::South,keys_.contains(Qt::Key_Return));button(B::East,keys_.contains(Qt::Key_Backspace));
        button(B::West,keys_.contains(Qt::Key_J));button(B::North,keys_.contains(Qt::Key_I));
        button(B::Up,keys_.contains(Qt::Key_Up));button(B::Down,keys_.contains(Qt::Key_Down));
        button(B::Left,keys_.contains(Qt::Key_Left));button(B::Right,keys_.contains(Qt::Key_Right));
        button(B::Home,keys_.contains(Qt::Key_P));button(B::Start,keys_.contains(Qt::Key_O));
        button(B::LeftBumper,keys_.contains(Qt::Key_Q));button(B::RightBumper,keys_.contains(Qt::Key_E));
        if(keys_.contains(Qt::Key_A)||keys_.contains(Qt::Key_D))value.sticks[0]=int(keys_.contains(Qt::Key_D))-int(keys_.contains(Qt::Key_A));
        if(keys_.contains(Qt::Key_W)||keys_.contains(Qt::Key_S))value.sticks[1]=int(keys_.contains(Qt::Key_S))-int(keys_.contains(Qt::Key_W));
        if(keys_.contains(Qt::Key_Z))value.triggers[0]=1;
        if(keys_.contains(Qt::Key_C))value.triggers[1]=1;
    }else {keys_.clear();value={};} // Never leave held inputs behind when focus is lost.
    std::lock_guard lock(mutex_);state_=value;readAt_=nowNs();
}
apollo::remote::ControllerReading Input::snapshot() const {
    std::lock_guard lock(mutex_);const auto now=nowNs();
    return {state_,readAt_ && now>=readAt_?now-readAt_:std::numeric_limits<quint64>::max()};
}
