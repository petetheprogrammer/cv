#pragma once
#include <QByteArray>
#include <QByteArrayView>
#include <QMap>
#include <optional>

namespace apollo::remote {
// A deliberately restricted HTTP response framer for Remote Play's TCP setup.
// Parsing a response never establishes authenticated session readiness.
struct HttpResponse {
    int status{};
    QMap<QByteArray, QByteArray> headers;
    QByteArray body;
    QByteArray trailing; // Bytes after the HTTP body belong to the next protocol.
};
enum class ParseState { NeedMore, Complete, Rejected };

class HttpResponseParser final {
public:
    // Session init/control use an HTTP-shaped header exchange with no HTTP
    // body. Explicit opt-in keeps registration's mandatory length unchanged.
    enum class BodyMode { LengthDelimited, SessionHeadersOnly };
    explicit HttpResponseParser(BodyMode mode = BodyMode::LengthDelimited) : mode_(mode) {}
    static constexpr qsizetype HeaderLimit = 8192;
    static constexpr qsizetype BodyLimit = 65536;
    ParseState feed(QByteArrayView bytes);
    ParseState endOfStream();
    ParseState state() const { return state_; }
    const std::optional<HttpResponse>& response() const { return response_; }
    const char* error() const { return error_; }
private:
    const char* error_{"Incomplete HTTP response"};
    bool invalidHeader(const char* reason) { error_=reason; return false; }
    BodyMode mode_;
    ParseState reject();
    bool parseHeaders(qsizetype end);
    QByteArray buffer_;
    QMap<QByteArray, QByteArray> headers_;
    qsizetype bodyOffset_{-1};
    qsizetype bodySize_{};
    int status_{};
    ParseState state_{ParseState::NeedMore};
    std::optional<HttpResponse> response_;
};
}
