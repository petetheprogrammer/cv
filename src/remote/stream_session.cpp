#include "stream_session.h"
#include "crypto.h"
#include <limits>

namespace apollo::remote {
StreamSession::StreamSession(quint32 localTag,quint32 remoteTag,const SessionSecrets& secrets,
    QByteArrayView sessionId,qint64 now,bool manual,const PlaybackHooks* playback)
    :channel_(localTag,remoteTag),started_(now),lastNow_(now),manual_(manual) {
    if(now<0 || now>std::numeric_limits<qint64>::max()-30000 || channel_.failed()) {fail("Invalid stream setup.");return;}
    if(playback) media_.emplace(*playback);
    key_=StreamKeyExchange::create();const auto random=crypto::randomBytes(16);
    if(!key_ || !random) {fail("Could not create fresh streaming keys.");return;}
    handshakeKey_=*random;
    const auto spec=stream::launchSpec(secrets,handshakeKey_,playback!=nullptr);const auto sig=key_->signature(handshakeKey_);
    if(!spec || !sig) {fail("Could not prepare the encrypted streaming profile.");return;}
    const auto request=stream::big(sessionId,*spec,key_->publicKey(),*sig);
    if(!request || !queue(*request,1,now)) fail("Could not prepare the stream negotiation.");
}
void StreamSession::fail(const QString& error) {state_=State::Failed;error_=error;}
bool StreamSession::queue(QByteArrayView data,quint16 channel,qint64 now) {
    if(!channel_.queue(data,channel,now)) {fail("The reliable streaming send queue failed.");return false;}return true;
}
bool StreamSession::clock(qint64 now) {
    if(state_==State::Failed || state_==State::Complete) return false;
    if(now<lastNow_ || now<0 || now>std::numeric_limits<qint64>::max()-30000) {fail("The streaming clock was interrupted.");return false;}
    lastNow_=now;
    if(now-started_>20000 && state_!=State::Closing && !(manual_ && state_==State::Observing)) {
        fail(keysVerified_?"Streaming keys were verified, but authenticated stream acceptance timed out.":"The PS5 did not complete streaming key negotiation in time.");return false;
    }
    return true;
}
QList<QByteArray> StreamSession::packets(qint64 now) {
    if(!clock(now)) return {};
    if(state_==State::Observing) {
        if(media_) {
            media_->tick(now);
            if(now>=recoveryAt_ && media_->takeRecoveryRequest()) {
                if(!queue(stream::integer(1,25),2,now)) return {};
                recoveryAt_=now+250;
            }
        }
        if(manual_ && lastAuthenticated_>=0 && now-lastAuthenticated_>=1500) {
            cancel(now);error_="The PS5 stopped acknowledging the connection. Apollo sent release reports and closed the session.";
        }
        if(state_==State::Observing && now>=heartbeatAt_) {if(!queue(stream::heartbeat(),1,now)) return {};heartbeatAt_=now+(manual_?500:1000);}
        if(!manual_ && now-readyAt_>=3000 && channel_.authenticatedAcknowledgments()>=2) {
            if(!queue(stream::disconnect(),1,now)) return {};
            state_=State::Closing;closingAt_=now;
        }
    }
    if(state_==State::Closing && (channel_.idle() || now-closingAt_>=1500)) {
        if(!error_.isEmpty()) fail(error_);
        else if(canceled_ && !manual_) fail("Connection canceled.");
        else if(!channel_.idle()) fail("Stream authentication passed, but the PS5 did not acknowledge disconnect.");
        else state_=State::Complete;
        return {};
    }
    auto out=channel_.packets(now);
    if(channel_.failed()) {fail("The reliable streaming transport timed out or received invalid framing.");return {};}
    auto feedback=std::move(feedbackPackets_);feedbackPackets_.clear();feedback+=out;return feedback;
}
void StreamSession::receive(QByteArrayView wire,qint64 now) {
    if(!clock(now) || wire.isEmpty() || wire.size()>DatagramLimit) return;
    if(wire[0]!=0) {
        if(media_ && state_==State::Observing && media_->receive(wire,now)) lastAuthenticated_=now;
        return;
    }
    // Media is excluded by the first-byte check. Keep only bounded control
    // frames that may have raced the BANG key establishment, without trusting
    // their counters or sequence numbers until verification is possible.
    if(!keysVerified_ && wire.size()>=17 && (wire.sliced(5,8)!=QByteArray(8,'\0'))) {
        if(deferred_.size()<32) deferred_.push_back(wire.toByteArray());return;
    }
    const auto previous=channel_.authenticatedPackets();
    const auto messages=channel_.receive(wire,now);
    if(channel_.authenticatedPackets()>previous) lastAuthenticated_=now;
    if(channel_.failed()) {fail("The streaming control message failed validation.");return;}
    for(const auto& data:messages) {message(data,now);if(state_==State::Failed) return;}
    if(keysVerified_ && !deferred_.isEmpty()) {
        const auto deferred=std::move(deferred_);deferred_.clear();
        for(const auto& packet:deferred) {receive(packet,now);if(state_==State::Failed) return;}
    }
}
void StreamSession::message(const StreamData& data,qint64 now) {
    if(data.type!=0) return; // Rumble/pad metadata are not controller input.
    const auto decoded=stream::decode(data.bytes);
    if(!decoded) {fail("The PS5 sent a malformed streaming message.");return;}
    if(decoded->type==8) {
        // Never display console-controlled free-form strings from the wire.
        if(state_==State::Closing) return;
        fail("The PS5 declined or closed the streaming session.");return;
    }
    if(decoded->type==1) {
        if(state_!=State::AwaitBang) {fail("The PS5 repeated streaming key negotiation unexpectedly.");return;}
        const auto bang=stream::bang(*decoded);
        if(!bang) {fail("The PS5 did not accept the requested streaming version or key format.");return;}
        auto secret=key_->sharedSecret(bang->publicKey,bang->signature,handshakeKey_);
        if(!secret) {fail("The PS5 streaming key signature or public key could not be verified.");return;}
        const auto outgoing=StreamCrypto::derive(handshakeKey_,*secret,2),incoming=StreamCrypto::derive(handshakeKey_,*secret,3);
        secret->fill('\0');handshakeKey_.fill('\0');handshakeKey_.clear();key_.reset();
        if(!outgoing || !incoming || !channel_.setCrypto(*outgoing,*incoming)) {fail("Could not initialize authenticated streaming.");return;}
        if(media_) media_->setCrypto(*incoming);
        keysVerified_=true;state_=State::AwaitInfo;
        return;
    }
    if(decoded->type==13) {
        if(state_!=State::AwaitInfo || !data.authenticated || !stream::validStreamInfo(*decoded)) {
            fail("The PS5 stream description was not authenticated or has an unsupported format.");return;
        }
        if(!queue(stream::streamInfoAck(),9,now) || !queue(stream::controllerConnection(true),1,now)) return;
        if(media_) {
            const auto description=stream::mediaDescription(*decoded);
            if(!description) {fail("The PS5 returned an unsupported video/audio profile.");return;}
            media_->configure(*description);
            if(!queue(stream::integer(1,25),2,now)) return;
        }
        infoAccepted_=true;state_=State::Observing;readyAt_=now;heartbeatAt_=now+1000;return;
    }
    // Bounded, recognized informational messages do not advance readiness.
    if(decoded->type==3 || decoded->type==2 || decoded->type==14 || decoded->type==16 || decoded->type==19 || decoded->type==28) return;
}
void StreamSession::cancel(qint64 now) {
    if(!clock(now)) return;
    // A fresh release is queued ahead of disconnect. Repeated history covers
    // ordinary datagram loss; physical network failure still ends the session.
    if(manualReady()) {
        feedbackPackets_.clear();controller(core::ControllerState{},now,true);
        const auto release=feedbackPackets_;feedbackPackets_+=release;feedbackPackets_+=release;
    }
    canceled_=true;
    if(keysVerified_) {
        if(queue(stream::disconnect(),1,now)) {state_=State::Closing;closingAt_=now;}
    } else fail("Connection canceled.");
}
bool StreamSession::manualReady() const {
    return manual_ && state_==State::Observing && !canceled_ && channel_.authenticatedAcknowledgments()>=2;
}
bool StreamSession::controller(const core::ControllerState& state,qint64 now,bool force) {
    if(!manualReady() || !clock(now) || !core::validState(state)) return false;
    for(const auto& payload:feedback_.update(state,now,force)) {
        const auto packet=channel_.feedback(payload.type,payload.sequence,payload.bytes);
        if(!packet || feedbackPackets_.size()>=8) {fail("The controller feedback queue failed.");return false;}
        feedbackPackets_.push_back(*packet);
    }
    return true;
}
}
