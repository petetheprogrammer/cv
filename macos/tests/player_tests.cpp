#include "player.h"
#include "input.h"
#include <QCoreApplication>
#include <QFile>
#include <Qt>
#include <SDL3/SDL.h>
#include <opus/opus.h>
#include <array>
#include <iostream>
#include <cstdlib>
void check(bool ok,const char* why){if(!ok){std::cerr<<why<<'\n';std::exit(1);}}
int main(int argc,char** argv){
    QCoreApplication app(argc,argv);check(SDL_Init(SDL_INIT_AUDIO|SDL_INIT_GAMEPAD),"SDL init failed");
    {
        ScreenState screen;Player player(screen);
        QFile file(FIXTURE_PATH);check(file.open(QIODevice::ReadOnly),"Synthetic H264 fixture missing");auto bytes=file.readAll();
        player.configure({{{320,180,{}}},2,48000,480});player.video(bytes,0);
        check(screen.frames==1&&screen.image.size()==QSize(320,180),"H264 video did not decode");
        const auto color=screen.image.pixelColor(160,90);check(color.red()>100&&color.blue()>100&&color.green()<25,"H264 color conversion failed");
        int error=0;auto* encoder=opus_encoder_create(48000,2,OPUS_APPLICATION_RESTRICTED_LOWDELAY,&error);check(encoder&&error==0,"Opus encoder failed");
        std::array<float,960> samples{};QByteArray encoded(512,'\0');int count=opus_encode_float(encoder,samples.data(),480,reinterpret_cast<unsigned char*>(encoded.data()),int(encoded.size()));
        opus_encoder_destroy(encoder);check(count>0,"Opus fixture failed");encoded.resize(count);player.audio(encoded);
        check(screen.audioFrames==1&&screen.error.isEmpty(),"Opus audio did not reach playback queue");
        Input input;input.key(Qt::Key_Return,true);input.key(Qt::Key_W,true);input.poll(true);auto held=input.snapshot();
        check(held.state.pressed(apollo::core::Button::South)&&held.state.sticks[1]==-1&&held.ageNs<100000000,"Keyboard forwarding failed");
        input.poll(false);auto released=input.snapshot();check(released.state.neutral()&&!released.state.connected,"Focus loss left held controls");
        input.poll(true);check(input.snapshot().state.neutral(),"Focus return replayed a held key");
    }
    SDL_Quit();std::cout<<"H264 decoding/color, Opus playback and controller focus-release checks passed\n";
}
