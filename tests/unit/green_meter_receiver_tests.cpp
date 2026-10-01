#include <array>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>
#include <type_traits>

// Compile the actual GPC2 receiver header as C++ with only the documented
// GCV byte reader mocked. These checks exercise its real state transitions.
using uint8 = std::uint8_t;
using uint16 = std::uint16_t;
using uint32 = std::uint32_t;
constexpr bool TRUE = true;
constexpr bool FALSE = false;
std::array<uint8, 255> feedback{};
bool feedbackUpdated = false;
bool gcv_ready() {
    const bool result = feedbackUpdated;
    feedbackUpdated = false;
    return result;
}
uint8 gcv_read(uint8 offset) { return feedback.at(offset); }
template <class T> void gcv_read(uint8 offset, T* value) {
    static_assert(std::is_unsigned_v<T>);
    *value = 0;
    for (std::size_t index = 0; index < sizeof(T); ++index)
        *value = static_cast<T>((*value << 8) | feedback.at(offset + index));
}
#include "../../gpc/include/apollo_meter_receiver.gph"

namespace {
int checks = 0;
void check(bool condition, const std::string& label) {
    ++checks;
    if (!condition) {
        std::cerr << "FAIL: " << label << '\n';
        std::exit(1);
    }
}
void put(std::size_t offset, uint32 value, std::size_t count) {
    for (std::size_t i = 0; i < count; ++i) {
        feedback.at(offset + count - i - 1) = static_cast<uint8>(value & 255);
        value >>= 8;
    }
}
void checksum() {
    uint16 sum = 0;
    for (int index = 0; index < 22; ++index) sum += feedback.at(index);
    put(22, sum, 2);
}
void packet(uint32 sequence, uint8 flags = 0, uint16 shot = 0,
            uint16 delay = 0, uint16 ttl = 75, uint32 session = 0x12233445) {
    feedback.fill(0);
    put(0, 0x41504d47, 4);
    feedback[4] = 1;
    feedback[5] = flags;
    put(6, 24, 2);
    put(8, session, 4);
    put(12, sequence, 4);
    put(16, shot, 2);
    put(18, delay, 2);
    put(20, ttl, 2);
    checksum();
    feedbackUpdated = true;
}
void reset() {
    apmg_session = 0;
    apmg_sequence = 0;
    apmg_retired_shot = 0;
    apmg_active_shot = 0;
    apmg_lease_ms = 0;
    apmg_remaining_ms = 0;
    apmg_pending = false;
    apmg_latched = false;
    feedbackUpdated = false;
}
void establish() {
    reset();
    packet(1);
    check(!apmg_tick(false, 0), "neutral session handshake never releases");
    check(apmg_session == 0x12233445, "session established while Square up");
}
void arm() {
    establish();
    packet(2, 1, 1);
    check(!apmg_tick(true, 1), "visible observation keeps physical press");
    check(apmg_active_shot == 1, "visible observation arms shot");
}
void schedule(uint16 delay = 20, uint16 ttl = 75) {
    arm();
    packet(3, 3, 1, delay, ttl);
    check(!apmg_tick(true, 1), "positive delay does not release on receipt");
}
void cancellationCheck(const std::string& label) {
    check(!apmg_tick(true, 1), label + " preserves physical hold");
    check(!apmg_pending && !apmg_active_shot, label + " cancels pending arm");
    check(!apmg_tick(true, 1000), label + " never fires later");
}
}

int main() {
    reset();
    check(!apmg_tick(true, 10000), "no feedback leaves physical press untouched");
    packet(1, 1, 1);
    check(!apmg_tick(true, 0), "startup while held cannot adopt session");
    check(apmg_session == 0, "held startup has no accepted session");

    establish();
    packet(2, 3, 1, 0);
    check(!apmg_tick(true, 0), "release cannot arm a shot");
    check(apmg_retired_shot == 1, "unarmed release is retired");
    packet(3, 1, 1);
    check(!apmg_tick(true, 0) && !apmg_active_shot, "retired shot cannot rearm");

    arm();
    packet(3, 3, 1, 0);
    check(apmg_tick(true, 0), "zero delay releases armed physical hold");
    check(apmg_tick(true, 10000), "lost heartbeat preserves completed release");
    packet(4);
    check(apmg_tick(true, 0), "lost meter preserves completed release");
    packet(4);
    check(apmg_tick(true, 0), "replay cannot re-press after completed release");
    packet(5, 1, 2);
    feedback[0] = 0;
    check(apmg_tick(true, 0), "malformed packet cannot re-press after release");
    packet(1, 0, 0, 0, 75, 0x55667788);
    check(apmg_tick(true, 0), "session change cannot re-press after release");
    check(!apmg_tick(false, 1), "actual physical release clears latch");
    packet(1, 0, 0, 0, 75, 0x55667788);
    check(!apmg_tick(false, 0) && apmg_session == 0x55667788,
          "new session accepted after physical release");

    schedule();
    check(!apmg_tick(true, 19), "delay remains held before deadline");
    check(apmg_tick(true, 1), "delay releases exactly on deadline");
    check(!apmg_tick(false, 0), "release resets shot");
    packet(4, 1, 1);
    check(!apmg_tick(true, 0) && !apmg_active_shot, "old shot cannot arm new hold");
    packet(5, 1, 2);
    check(!apmg_tick(true, 0) && apmg_active_shot == 2, "new shot arms new hold");
    packet(6, 3, 2);
    check(apmg_tick(true, 0), "second physical shot can release once");

    schedule(100, 75);
    check(!apmg_tick(true, 50), "long deadline still waiting");
    packet(4, 3, 1, 50, 75);
    check(!apmg_tick(true, 0), "heartbeat updates remaining time");
    check(!apmg_tick(true, 49), "heartbeat never adds elapsed time twice");
    check(apmg_tick(true, 1), "deadline survives fresh heartbeat");

    schedule(75, 75);
    check(!apmg_tick(true, 75) && !apmg_pending, "expiry wins equal deadline");
    schedule(80, 75);
    check(!apmg_tick(true, 76) && !apmg_pending, "stale pending cannot release");
    schedule(10, 75);
    check(!apmg_tick(true, 0xffffffff), "huge elapsed tick cannot wrap to fresh");

    schedule();
    packet(4);
    cancellationCheck("meter loss");
    packet(5, 1, 1);
    check(!apmg_tick(true, 0) && !apmg_active_shot, "lost old shot stays retired");
    packet(6, 1, 2);
    check(!apmg_tick(true, 0) && apmg_active_shot == 2, "reacquired new shot arms");
    packet(7, 3, 2);
    check(apmg_tick(true, 0), "reacquired new shot releases");

    schedule();
    packet(4, 1, 1);
    check(!apmg_tick(true, 0) && !apmg_pending && apmg_active_shot == 1,
          "visible unscheduled heartbeat cancels deadline but keeps arm");
    check(!apmg_tick(true, 30), "canceled deadline never fires");
    packet(5, 3, 1, 5);
    check(!apmg_tick(true, 0), "same armed shot accepts corrected prediction");
    check(apmg_tick(true, 5), "corrected prediction releases");

    schedule();
    packet(3, 3, 1, 0);
    cancellationCheck("duplicate sequence");
    schedule();
    packet(2, 3, 1, 0);
    cancellationCheck("decreasing sequence");
    schedule();
    packet(4, 3, 2, 0);
    cancellationCheck("unarmed changed shot");
    schedule();
    packet(1, 3, 1, 0, 75, 0x55667788);
    cancellationCheck("session change while held");

    // Every header/shape/limit failure must revoke a previously valid command.
    for (int scenario = 0; scenario < 14; ++scenario) {
        schedule();
        packet(4, 3, 1, 0);
        switch (scenario) {
        case 0: feedback[0] ^= 1; break;
        case 1: feedback[4] = 2; break;
        case 2: feedback[5] = 4; break;
        case 3: put(6, 23, 2); break;
        case 4: put(8, 0, 4); break;
        case 5: put(12, 0, 4); break;
        case 6: put(16, 0, 2); break;
        case 7: put(18, 1001, 2); break;
        case 8: put(20, 0, 2); break;
        case 9: put(20, 151, 2); break;
        case 10: feedback[5] = 2; break;
        case 11: feedback[5] = 0; break;
        case 12: feedback[5] = 1; put(18, 1, 2); break;
        case 13: feedback[23] ^= 1; break;
        }
        if (scenario != 13) checksum();
        cancellationCheck("invalid packet " + std::to_string(scenario));
    }

    // Simultaneous physical release or cancellation beats a due deadline.
    schedule(1);
    check(!apmg_tick(false, 1), "physical release wins deadline");
    schedule(1);
    packet(4);
    check(!apmg_tick(true, 1), "new lost-meter packet wins due deadline");
    schedule(1);
    packet(4, 3, 1, 10);
    check(!apmg_tick(true, 1), "rescheduled deadline wins old due deadline");
    check(!apmg_tick(true, 9), "fresh delay starts at receipt");
    check(apmg_tick(true, 1), "fresh delay expires at updated deadline");

    establish();
    packet(2, 1, 1);
    check(!apmg_tick(false, 0), "visible meter while button up does nothing");
    packet(3, 1, 1);
    check(!apmg_tick(true, 0) && !apmg_active_shot, "preexisting meter cannot arm hold");
    packet(4, 1, 65535);
    check(!apmg_tick(true, 0) && apmg_active_shot == 65535, "last shot ID supported");
    packet(5, 3, 65535);
    check(apmg_tick(true, 0), "last shot ID can release");
    check(!apmg_tick(false, 0), "last shot physically released");
    packet(6, 1, 1);
    check(!apmg_tick(true, 0) && !apmg_active_shot, "shot ID wrap rejected");

    arm();
    packet(0xffffffff, 1, 1);
    check(!apmg_tick(true, 0), "last increasing sequence accepted");
    packet(1, 3, 1);
    check(!apmg_tick(true, 0) && !apmg_pending, "sequence wrap rejected");

    std::cout << checks << " Apollo GPC receiver checks passed\n";
}
