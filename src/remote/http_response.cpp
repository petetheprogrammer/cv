#include "http_response.h"
#include <algorithm>

namespace apollo::remote {
namespace {
bool token(QByteArrayView value) {
    if (value.empty()) return false;
    constexpr QByteArrayView punctuation("!#$%&'*+-.^_`|~");
    for (auto c : value) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || punctuation.contains(c)) continue;
        return false;
    }
    return true;
}
bool fieldText(QByteArrayView value) {
    return std::all_of(value.begin(), value.end(), [](unsigned char c) {
        return (c >= 32 && c != 127) || c == '\t';
    });
}
}

ParseState HttpResponseParser::reject() {
    state_ = ParseState::Rejected;
    buffer_.clear();
    headers_.clear();
    response_.reset();
    return state_;
}

bool HttpResponseParser::parseHeaders(qsizetype end) {
    const auto lines = buffer_.first(end).split('\n');
    if (lines.empty() || lines.size() > 65) return invalidHeader("Too many response fields");
    auto first = lines.front();
    if (lines.size() > 1 && !first.endsWith('\r')) return invalidHeader("Malformed response status line ending");
    if (first.endsWith('\r')) first.chop(1);
    if (first.size() < 13 || first[8] != ' ' || first[12] != ' ' ||
        (first.first(8) != "HTTP/1.1" && first.first(8) != "HTTP/1.0") ||
        !fieldText(first.sliced(13))) return invalidHeader("Unsupported response status line");
    for (int i = 9; i < 12; ++i) {
        if (first[i] < '0' || first[i] > '9') return invalidHeader("Malformed HTTP status code");
        status_ = status_ * 10 + first[i] - '0';
    }
    // Informational responses/upgrades are outside this protocol's subset.
    if (status_ < 200 || status_ > 599) return invalidHeader("Unsupported HTTP status code");
    for (qsizetype i = 1; i < lines.size(); ++i) {
        auto line = lines[i];
        if (i + 1 < lines.size() && !line.endsWith('\r')) return invalidHeader("Malformed response field line ending");
        if (line.endsWith('\r')) line.chop(1);
        if (line.size() > 2048) return invalidHeader("Response field too large");
        const auto colon = line.indexOf(':');
        if (colon < 1 || !token(QByteArrayView(line).first(colon))) return invalidHeader("Malformed response field name");
        auto name = line.first(colon).toLower();
        auto value = line.sliced(colon + 1);
        if (!fieldText(value)) return invalidHeader("Control characters in response field");
        if (headers_.contains(name)) return invalidHeader("Duplicate response field");
        headers_.insert(name, value.trimmed());
    }
    if (headers_.contains("transfer-encoding")) return invalidHeader("Unsupported transfer encoding");
    if (!headers_.contains("content-length")) {
        // Only explicitly bodyless statuses can omit a length. No EOF framing.
        return mode_ == BodyMode::SessionHeadersOnly || status_ == 204 || status_ == 304 || invalidHeader("Missing response body length");
    }
    const auto length = headers_.value("content-length");
    if (length.isEmpty() || length.size() > 5) return invalidHeader("Invalid response body length");
    for (auto c : length) {
        if (c < '0' || c > '9') return invalidHeader("Nonnumeric response body length");
        bodySize_ = bodySize_ * 10 + c - '0';
    }
    if (bodySize_ > BodyLimit) return invalidHeader("Response body too large");
    if ((mode_ == BodyMode::SessionHeadersOnly || status_ == 204 || status_ == 304) && bodySize_ != 0)
        return invalidHeader("Unexpected body in header-only response");
    return true;
}

ParseState HttpResponseParser::feed(QByteArrayView bytes) {
    if (state_ != ParseState::NeedMore) return bytes.empty() ? state_ : reject();
    constexpr auto bufferLimit = HeaderLimit + BodyLimit * 2;
    if (bytes.size() > bufferLimit - buffer_.size()) return reject();
    buffer_.append(bytes.data(), bytes.size());
    if (bodyOffset_ < 0) {
        const auto end = buffer_.indexOf("\r\n\r\n");
        if (end < 0) {
            if (buffer_.size() >= HeaderLimit) return reject();
            return state_;
        }
        if (end + 4 > HeaderLimit || !parseHeaders(end)) return reject();
        bodyOffset_ = end + 4;
    }
    if (buffer_.size() < bodyOffset_ + bodySize_) return state_;
    if (buffer_.size() - bodyOffset_ - bodySize_ > BodyLimit) return reject();
    response_ = HttpResponse{status_, std::move(headers_),
        buffer_.sliced(bodyOffset_, bodySize_), buffer_.sliced(bodyOffset_ + bodySize_)};
    buffer_.clear();
    state_ = ParseState::Complete;
    return state_;
}

ParseState HttpResponseParser::endOfStream() {
    return state_ == ParseState::Complete ? state_ : reject();
}
}
