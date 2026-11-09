#include "player.h"
#include <SDL3/SDL.h>
#include <opus/opus.h>
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/imgutils.h>
#include <libswscale/swscale.h>
}
#include <array>

struct Player::Impl {
    ScreenState& screen;
    apollo::remote::MediaDescription description;
    AVCodecContext* codec{};AVFrame* frame{av_frame_alloc()};SwsContext* scale{};
    OpusDecoder* opus{};SDL_AudioStream* audio{};int profile{-1};
    explicit Impl(ScreenState& value):screen(value){}
    ~Impl(){avcodec_free_context(&codec);av_frame_free(&frame);sws_freeContext(scale);if(opus)opus_decoder_destroy(opus);if(audio)SDL_DestroyAudioStream(audio);}
    void error(const QString& text){std::lock_guard lock(screen.mutex);if(screen.error.isEmpty())screen.error=text;}
    bool select(int index){
        if(index<0 || index>=description.video.size())return false;
        if(profile==index && codec)return true;
        avcodec_free_context(&codec);const auto& value=description.video[index];
        codec=avcodec_alloc_context3(avcodec_find_decoder(AV_CODEC_ID_H264));
        if(!codec){error("H.264 decoder is unavailable.");return false;}
        codec->width=value.width;codec->height=value.height;codec->thread_count=2;codec->thread_type=FF_THREAD_SLICE;
        codec->flags|=AV_CODEC_FLAG_LOW_DELAY;
        codec->extradata=static_cast<uint8_t*>(av_mallocz(value.header.size()+AV_INPUT_BUFFER_PADDING_SIZE));
        if(!codec->extradata)return false;
        memcpy(codec->extradata,value.header.constData(),size_t(value.header.size()));codec->extradata_size=int(value.header.size());
        if(avcodec_open2(codec,codec->codec,nullptr)<0){error("The PS5 video profile could not be opened.");avcodec_free_context(&codec);return false;}
        profile=index;return true;
    }
};
Player::Player(ScreenState& screen):impl_(std::make_unique<Impl>(screen)){}
Player::~Player()=default;
void Player::configure(const apollo::remote::MediaDescription& description){
    auto& p=*impl_;p.description=description;p.profile=-1;
    if(p.opus)opus_decoder_destroy(p.opus);if(p.audio)SDL_DestroyAudioStream(p.audio);p.opus=nullptr;p.audio=nullptr;
    int error=0;p.opus=opus_decoder_create(description.rate,description.channels,&error);
    if(!p.opus || error!=OPUS_OK){p.error("PS5 audio decoding is unavailable.");return;}
    SDL_AudioSpec spec{SDL_AUDIO_F32,description.channels,description.rate};
    p.audio=SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK,&spec,nullptr,nullptr);
    if(!p.audio || !SDL_ResumeAudioStreamDevice(p.audio))p.error("The Mac audio output could not be opened.");
}
void Player::video(const QByteArray& bytes,int profile){
    auto& p=*impl_;if(bytes.isEmpty() || bytes.size()>1024*1024 || !p.frame || !p.select(profile))return;
    AVPacket* packet=av_packet_alloc();if(!packet)return;
    if(av_new_packet(packet,int(bytes.size()))<0){av_packet_free(&packet);return;}
    memcpy(packet->data,bytes.constData(),size_t(bytes.size()));
    int result=avcodec_send_packet(p.codec,packet);av_packet_free(&packet);
    if(result<0)return;
    while(avcodec_receive_frame(p.codec,p.frame)==0){
        if(p.frame->width<64 || p.frame->width>3840 || p.frame->height<64 || p.frame->height>2160)continue;
        QImage image(p.frame->width,p.frame->height,QImage::Format_RGBA8888);
        if(image.isNull())continue;
        p.scale=sws_getCachedContext(p.scale,p.frame->width,p.frame->height,AVPixelFormat(p.frame->format),
            image.width(),image.height(),AV_PIX_FMT_RGBA,SWS_FAST_BILINEAR,nullptr,nullptr,nullptr);
        if(!p.scale)continue;
        uint8_t* output[]={image.bits(),nullptr,nullptr,nullptr};int stride[]={int(image.bytesPerLine()),0,0,0};
        sws_scale(p.scale,p.frame->data,p.frame->linesize,0,p.frame->height,output,stride);
        {std::lock_guard lock(p.screen.mutex);p.screen.image=std::move(image);}++p.screen.frames;
    }
}
void Player::audio(const QByteArray& bytes){
    auto& p=*impl_;if(!p.opus || !p.audio)return;
    std::array<float,5760*2> samples{};
    const auto count=opus_decode_float(p.opus,reinterpret_cast<const unsigned char*>(bytes.constData()),int(bytes.size()),samples.data(),5760,0);
    if(count<0)return;
    const auto volume=p.screen.volume.load();for(int i=0;i<count*2;++i)samples[i]*=volume;
    // Bound audio latency even after a temporary UI/device scheduling stall.
    if(SDL_GetAudioStreamQueued(p.audio)>48000*2*int(sizeof(float))/10)SDL_ClearAudioStream(p.audio);
    SDL_PutAudioStreamData(p.audio,samples.data(),count*2*int(sizeof(float)));++p.screen.audioFrames;
}
