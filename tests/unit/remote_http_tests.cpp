#include "remote/http_response.h"
#include <cstdlib>
#include <iostream>
using namespace apollo::remote;
namespace {
void check(bool ok, const char* message) {
    if (!ok) { std::cerr << message << '\n'; std::exit(1); }
}
void rejected(const QByteArray& bytes) {
    HttpResponseParser parser;
    parser.feed(bytes);
    check(parser.endOfStream() == ParseState::Rejected && !parser.response(), "Invalid response accepted");
    check(parser.feed("HTTP/1.1 204 No Content\r\n\r\n") == ParseState::Rejected, "Failure must be sticky");
}
}
int main() {
    const QByteArray binaryBody = QByteArray::fromHex("00ff0d0a1234");
    const QByteArray response = "HTTP/1.1 200 OK\r\nContent-Length: 6\r\nRP-Version: 1.0\r\n\r\n" + binaryBody;
    for (qsizetype split = 0; split < response.size(); ++split) {
        HttpResponseParser parser;
        check(parser.feed(response.first(split)) == ParseState::NeedMore, "Incomplete response accepted");
        check(parser.feed(response.sliced(split)) == ParseState::Complete, "Split response rejected");
        const auto& parsed = *parser.response();
        check(parsed.status == 200 && parsed.body == binaryBody && parsed.trailing.isEmpty(), "Binary body damaged");
        check(parsed.headers.value("rp-version") == "1.0", "Header lookup must be case insensitive");
    }
    HttpResponseParser slow;
    for (const auto c : response) slow.feed(QByteArray(1, c));
    check(slow.state() == ParseState::Complete, "Bytewise stream rejected");
    HttpResponseParser coalesced;
    check(coalesced.feed(response + QByteArray::fromHex("0000000900120000")) == ParseState::Complete, "Coalesced stream rejected");
    check(coalesced.response()->trailing == QByteArray::fromHex("0000000900120000"), "Next protocol bytes lost");
    check(coalesced.endOfStream() == ParseState::Complete, "Completed response lost at EOF");
    for (qsizetype size = 0; size < response.size(); ++size) rejected(response.first(size));
    rejected("HTTP/1.1 200 OK\r\nContent-Length: 1\r\ncontent-length: 1\r\n\r\nx");
    rejected("HTTP/1.1 200 OK\r\nContent-Length: 0\r\nTransfer-Encoding: chunked\r\n\r\n");
    rejected("HTTP/1.1 200 OK\r\nContent-Length : 0\r\n\r\n");
    rejected("HTTP/1.1 200 OK\r\nX-Example: good\r\n folded\r\nContent-Length: 0\r\n\r\n");
    rejected("HTTP/1.1 200 OK\nContent-Length: 0\r\n\r\n");
    rejected("HTTP/1.1 200 OK\r\nContent-Length: 0\nX-Test: value\r\n\r\n");
    rejected("HTTP/1.1 101 Switching Protocols\r\nContent-Length: 0\r\n\r\n");
    rejected("HTTP/1.1 200 OK\r\n\r\n");
    rejected("HTTP/1.1 200 OK\r\nX-Test: bad\x1btext\r\nContent-Length: 0\r\n\r\n");
    for (const auto length : {"-1", "+1", "65537", "999999999999999999999", "1, 1", "0x10", ""}) {
        rejected(QByteArray("HTTP/1.1 200 OK\r\nContent-Length: ") + length + "\r\n\r\n");
    }
    rejected(QByteArray(HttpResponseParser::HeaderLimit, 'A'));
    rejected("HTTP/1.1 204 No Content\r\nContent-Length: 1\r\n\r\nx");
    HttpResponseParser denied;
    check(denied.feed("HTTP/1.1 403 Forbidden\r\nContent-Length: 0\r\n\r\n") == ParseState::Complete &&
        denied.response()->status == 403, "A denial must stay a denial, not become a 200");
    HttpResponseParser empty;
    check(empty.feed("HTTP/1.1 204 No Content\r\n\r\n") == ParseState::Complete, "Bodyless response rejected");
    std::cout << "Remote Play HTTP framing checks passed\n";
}
