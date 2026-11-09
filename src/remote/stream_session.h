#pragma once
#include "key_exchange.h"
#include "reliable_channel.h"
#include "stream_messages.h"
#include "feedback.h"
#include "media_receiver.h"

namespace apollo::remote {
// Authenticated stream negotiation with fresh keys for each connection.
// Default acceptance tests discard media; optional playback hooks receive it.
class StreamSession final {
public:
    enum class State { AwaitBang,AwaitInfo,Observing,Closing,Complete,Failed };
    StreamSession(quint32 localTag,quint32 remoteTag,const SessionSecrets& secrets,
        QByteArrayView sessionId,qint64 nowMs,bool manual=false,const PlaybackHooks* playback=nullptr);
    QList<QByteArray> packets(qint64 nowMs);
    void receive(QByteArrayView wire,qint64 nowMs);
    void cancel(qint64 nowMs);
    bool manualReady() const;
    bool controller(const core::ControllerState& state,qint64 nowMs,bool force=false);
    State state() const {return state_;}
    QString error() const {return error_;}
    bool keysVerified() const {return keysVerified_;}
    bool infoAccepted() const {return infoAccepted_;}
    quint64 authenticatedPackets() const {return channel_.authenticatedPackets();}
    quint64 authenticatedAcknowledgments() const {return channel_.authenticatedAcknowledgments();}
private:
    ReliableChannel channel_;
    std::optional<StreamKeyExchange> key_;
    QByteArray handshakeKey_;
    State state_{State::AwaitBang};QString error_;
    QList<QByteArray> deferred_;
    qint64 started_{},readyAt_{},closingAt_{},heartbeatAt_{},lastNow_{};
    qint64 lastAuthenticated_{-1};
    bool keysVerified_{},infoAccepted_{},canceled_{};
    bool manual_{};FeedbackEncoder feedback_;QList<QByteArray> feedbackPackets_;
    std::optional<MediaReceiver> media_;
    qint64 recoveryAt_{};
    void fail(const QString& error);
    void message(const StreamData& data,qint64 now);
    bool queue(QByteArrayView data,quint16 channel,qint64 now);
    bool clock(qint64 now);
};
}
