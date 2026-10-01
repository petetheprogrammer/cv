#include "titan/meter_feedback.h"
#include <cstdlib>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

namespace apollo::titan {
struct MeterFeedbackRouterTestAccess {
    static void deviceSequence(MeterFeedbackRouter& router, std::uint32_t sequence) {
        router.deviceSequence_ = sequence;
    }
};
}
using apollo::titan::MeterFeedbackRouter;
using apollo::titan::MeterFeedbackRouterTestAccess;
using Payload = MeterFeedbackRouter::Payload;
namespace {
int checks{};
constexpr std::uint64_t now = 100000000000ULL;
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) { std::cerr << "FAIL: " << message << '\n'; std::exit(1); }
}
void put(Payload& bytes, std::size_t at, std::uint32_t value, std::size_t size) {
    for (std::size_t index = 0; index < size; ++index) {
        bytes[at + size - index - 1] = static_cast<std::uint8_t>(value);
        value >>= 8;
    }
}
std::uint32_t read(const Payload& bytes, std::size_t at, std::size_t size) {
    std::uint32_t result{};
    for (std::size_t index = 0; index < size; ++index) result = (result << 8) | bytes[at + index];
    return result;
}
void sum(Payload& bytes) {
    unsigned total{};
    for (std::size_t index = 0; index < 22; ++index) total += bytes[index];
    put(bytes, 22, total, 2);
}
bool validChecksum(const Payload& bytes) {
    auto expected = bytes; sum(expected); return expected == bytes;
}
Payload source(std::uint32_t sequence = 1, std::uint8_t flags = 0,
               std::uint16_t shot = 0, std::uint16_t delay = 0,
               std::uint16_t ttl = 75, std::uint32_t session = 0x01020304) {
    Payload result{};
    put(result, 0, 0x41504d47, 4); result[4] = 1; result[5] = flags;
    put(result, 6, 24, 2); put(result, 8, session, 4); put(result, 12, sequence, 4);
    put(result, 16, shot, 2); put(result, 18, delay, 2); put(result, 20, ttl, 2); sum(result);
    return result;
}
void neutral(const Payload& bytes, std::uint32_t sequence, std::uint32_t session = 0x01020304) {
    check(bytes == source(sequence, 0, 0, 0, 1, session), "stop is canonical same-session fresh neutral with TTL1");
}
}

int main() {
    MeterFeedbackRouter router;
    check(!router.stop() && router.lastError().empty(), "new router cannot invent a cancel session");
    auto result = router.prepare(source(42, 3, 9, 25), now - 1200000, now);
    check(result.has_value(), "valid predicted release prepares");
    check(*result == source(1, 3, 9, 23, 74), "source age rounds delay up, lease down, and device sequence starts at one");
    check(validChecksum(*result), "rewritten fields have updated checksum");
    check(router.lastError().empty(), "success clears old error");

    auto stop = router.stop(); check(stop.has_value(), "active route emits stop"); neutral(*stop, 2);
    check(!router.stop(), "repeated stop cannot emit duplicate neutral work");
    result = router.prepare(source(43, 1, 10), now, now);
    check(result && read(*result, 12, 4) == 3, "resume source counter remains independent of inserted stop counter");
    check(!router.prepare(source(43, 1, 10), now, now), "same-session source replay rejected");
    check(!router.lastError().empty(), "rejected source has an actionable error");
    stop = router.stop(); check(stop.has_value(), "rejection preserves previous route cancel path"); neutral(*stop, 4);
    result = router.prepare(source(44, 3, 10, 2), now - 3100000, now);
    check(result && read(*result, 12, 4) == 5 && read(*result, 18, 2) == 0,
          "passed predicted deadline releases immediately without signed underflow");

    router.reset();
    check(!router.stop(), "reset clears pending cancel state");
    result = router.prepare(source(1, 3, 1, 1000, 150), now - 74000000, now);
    check(result && read(*result, 18, 2) == 926 && read(*result, 20, 2) == 76,
          "maximum delay and lease accept bounded source age");
    check(!router.prepare(source(2, 3, 1, 1000, 150), now - 75000000, now),
          "75ms source age cap applies even with longer device lease");
    result = router.prepare(source(2, 3, 1, 10, 2), now - 1999999, now);
    check(result && read(*result, 18, 2) == 8 && read(*result, 20, 2) == 1,
          "fractional final lease millisecond remains one tick");
    check(!router.prepare(source(3, 3, 1, 10, 2), now - 2000000, now), "exact TTL age is expired");
    result = router.prepare(source(3, 3, 1, 0, 1), now, now);
    check(result && read(*result, 18, 2) == 0 && read(*result, 20, 2) == 1,
          "minimum TTL and immediate release remain supported");

    for (int scenario = 0; scenario < 16; ++scenario) {
        MeterFeedbackRouter target;
        check(target.prepare(source(), now, now).has_value(), "establish state before malformed input");
        auto malformed = source(2, 3, 1, 10);
        switch (scenario) {
        case 0: malformed[0] = 0; break;
        case 1: malformed[4] = 2; break;
        case 2: malformed[5] = 2; break;
        case 3: malformed[5] = 4; break;
        case 4: put(malformed, 6, 23, 2); break;
        case 5: put(malformed, 8, 0, 4); break;
        case 6: put(malformed, 12, 0, 4); break;
        case 7: put(malformed, 16, 0, 2); break;
        case 8: put(malformed, 18, 1001, 2); break;
        case 9: put(malformed, 20, 0, 2); break;
        case 10: put(malformed, 20, 151, 2); break;
        case 11: malformed[5] = 0; put(malformed, 18, 0, 2); break;
        case 12: malformed[5] = 0; put(malformed, 16, 0, 2); break;
        case 13: malformed[5] = 1; break;
        case 14: malformed[22] ^= 1; break;
        case 15: malformed[23] ^= 1; break;
        }
        if (scenario < 14) sum(malformed);
        check(!target.prepare(malformed, now, now), "invalid packet category " + std::to_string(scenario));
        check(!target.lastError().empty(), "malformed packet reports its rejection");
        result = target.prepare(source(2, 3, 1, 10), now, now);
        check(result && read(*result, 12, 4) == 2, "malformed packet changed no routing counters");
    }

    for (const std::size_t length : {0, 1, 23, 25, 255}) {
        MeterFeedbackRouter target;
        std::vector<std::uint8_t> bytes(length);
        check(!target.prepare(bytes, now, now), "wrong payload size rejected before field reads");
        check(!target.stop(), "wrong payload size cannot create a session");
    }
    for (int scenario = 0; scenario < 6; ++scenario) {
        MeterFeedbackRouter target;
        check(target.prepare(source(), now, now).has_value(), "establish source before invalid timestamp");
        auto captured = now, received = now;
        switch (scenario) {
        case 0: captured = 0; break;
        case 1: received = 0; break;
        case 2: captured += 1000001; break;
        case 3: captured = std::numeric_limits<std::uint64_t>::max(); break;
        case 4: captured -= 75000000; break;
        case 5: received = std::numeric_limits<std::uint64_t>::max(); break;
        }
        check(!target.prepare(source(2), captured, received), "unusable timestamp category " + std::to_string(scenario));
        result = target.prepare(source(2), now, now);
        check(result && read(*result, 12, 4) == 2, "invalid timing changed no routing counters");
    }
    router.reset();
    result = router.prepare(source(), now + 1000000, now);
    check(result && *result == source(), "up to1ms clock tolerance has zero elapsed age");
    result = router.prepare(source(2, 1, 1), now - 1, now);
    check(result && read(*result, 18, 2) == 0, "aging a visible observation never creates a release");

    router.reset();
    check(router.prepare(source(99), now, now).has_value(), "source starts at arbitrary positive sequence");
    check(!router.prepare(source(98), now, now), "decreasing source sequence rejected");
    auto invalidNewSession = source(1, 0, 0, 0, 75, 9); invalidNewSession[0] = 0; sum(invalidNewSession);
    check(!router.prepare(invalidNewSession, now, now), "invalid new session cannot replace old session");
    check(!router.prepare(source(1, 0, 0, 0, 75, 9), now - 75000000, now), "expired new session cannot replace old session");
    stop = router.stop(); check(stop.has_value(), "old session cancel survives rejected new sessions"); neutral(*stop, 2);
    result = router.prepare(source(1, 1, 1, 0, 75, 9), now, now);
    check(result && read(*result, 12, 4) == 1 && read(*result, 8, 4) == 9, "valid new session resets independent sequences");
    stop = router.stop(); check(stop.has_value(), "new session can be canceled"); neutral(*stop, 2, 9);

    router.reset();
    check(router.prepare(source(), now, now).has_value(), "establish overflow fixture");
    MeterFeedbackRouterTestAccess::deviceSequence(router, std::numeric_limits<std::uint32_t>::max() - 1);
    result = router.prepare(source(2), now, now);
    check(result && read(*result, 12, 4) == 0xffffffff, "last device sequence can be used without wrapping");
    check(!router.prepare(source(3), now, now), "device counter exhaustion blocks same session");
    check(!router.stop() && !router.lastError().empty(), "exhausted counter cannot invent a replayed cancel");
    check(!router.stop(), "failed exhausted stop is not retried automatically");
    check(!router.prepare(source(3), now, now), "stop does not reset exhausted device counter");
    result = router.prepare(source(1, 0, 0, 0, 75, 9), now, now);
    check(result && read(*result, 12, 4) == 1, "fresh session recovers exhausted counter");

    router.reset();
    check(router.prepare(source(0xffffffff), now, now).has_value(), "last source sequence is supported independently");
    check(!router.prepare(source(1), now, now), "source wrap requires fresh session");
    stop = router.stop(); check(stop.has_value(), "source exhaustion still allows device cancel"); neutral(*stop, 2);
    router.reset();
    check(router.lastError().empty(), "reset clears diagnostic state");
    result = router.prepare(source(1), now, now);
    check(result && read(*result, 12, 4) == 1, "native reconnect reset restarts local tracking");
    std::cout << checks << " meter feedback routing checks passed\n";
}
