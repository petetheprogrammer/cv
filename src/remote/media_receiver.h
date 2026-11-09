#pragma once
#include "playback.h"
#include "stream_crypto.h"
#include <QMap>
#include <QSet>
#include <deque>
#include <optional>
#include <utility>

namespace apollo::remote {
// PS5 v12 media framing, informed by the same pinned public protocol reference
// as Apollo's connection transport. Authentication precedes counter/queue updates.
// Incomplete video frames are dropped and request recovery; no parity decoding.
class MediaReceiver {
public:
    explicit MediaReceiver(PlaybackHooks hooks) : hooks_(std::move(hooks)) {}
    void setCrypto(StreamCrypto incoming) { crypto_ = std::move(incoming); }
    void configure(const MediaDescription& description);
    bool receive(QByteArrayView wire, qint64 now);
    void tick(qint64 now);
    bool takeRecoveryRequest() { return std::exchange(recovery_, false); }
    quint64 accepted() const { return accepted_; }
private:
    struct Frame {
        quint16 index{}; int sources{}, profile{}; qint64 created{};
        QMap<int, QByteArray> units; qsizetype bytes{};
    };
    PlaybackHooks hooks_;
    std::optional<StreamCrypto> crypto_;
    MediaDescription description_;
    std::deque<Frame> frames_;
    QSet<quint64> seen_;
    std::deque<quint64> seenOrder_;
    quint64 position_{}, accepted_{};
    bool haveVideo_{}, haveAudio_{}, recovery_{};
    quint16 videoIndex_{}, audioIndex_{};
    std::optional<quint64> expand(quint32 low) const;
    void flush(qint64 now);
    void lose();
};
}
