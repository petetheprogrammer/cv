#include "core/runtime.h"

#include <chrono>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <new>
#include <thread>
#ifdef _WIN32
#include <malloc.h>
#endif

// Intercept C++ allocations during a warmed engine-only window.
// Direct OS heap APIs and C malloc calls are outside this probe's coverage.
namespace {
std::atomic<bool> countAllocations{false};
std::atomic<std::uint64_t> allocationCount{};
void recordAllocation() noexcept
{
    if (countAllocations.load(std::memory_order_relaxed))
        allocationCount.fetch_add(1, std::memory_order_relaxed);
}
}

void* operator new(std::size_t size)
{
    recordAllocation();
    if (auto* memory = std::malloc(size == 0 ? 1 : size))
        return memory;
    throw std::bad_alloc();
}
void* operator new[](std::size_t size) { return ::operator new(size); }
void operator delete(void* memory) noexcept { std::free(memory); }
void operator delete[](void* memory) noexcept { std::free(memory); }
void operator delete(void* memory, std::size_t) noexcept { std::free(memory); }
void operator delete[](void* memory, std::size_t) noexcept { std::free(memory); }
void* operator new(std::size_t size, std::align_val_t alignment)
{
    recordAllocation();
    const auto boundary = static_cast<std::size_t>(alignment);
    size = size == 0 ? 1 : size;
#ifdef _WIN32
    auto* memory = _aligned_malloc(size, boundary);
#else
    if (size > std::numeric_limits<std::size_t>::max() - boundary + 1)
        throw std::bad_alloc();
    auto* memory = std::aligned_alloc(boundary, (size + boundary - 1) / boundary * boundary);
#endif
    if (memory)
        return memory;
    throw std::bad_alloc();
}
void* operator new[](std::size_t size, std::align_val_t alignment) { return ::operator new(size, alignment); }
void operator delete(void* memory, std::align_val_t) noexcept
{
#ifdef _WIN32
    _aligned_free(memory);
#else
    std::free(memory);
#endif
}
void operator delete[](void* memory, std::align_val_t alignment) noexcept { ::operator delete(memory, alignment); }
void operator delete(void* memory, std::size_t, std::align_val_t alignment) noexcept { ::operator delete(memory, alignment); }
void operator delete[](void* memory, std::size_t, std::align_val_t alignment) noexcept { ::operator delete(memory, alignment); }

using namespace apollo::core;
using Clock = std::chrono::steady_clock;

namespace {
void check(bool ok, const char* message)
{
    if (!ok) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }
}
bool near(float a, float b) { return std::abs(a - b) < 0.0001f; }

template<class Predicate> bool waitUntil(Predicate predicate, std::chrono::milliseconds timeout)
{
    const auto deadline = Clock::now() + timeout;
    while (Clock::now() < deadline) {
        if (predicate())
            return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return predicate();
}

void graphTests()
{
    ControllerState input{};
    input.connected = true;
    input.sequence = 77;
    input.timestampNs = 123456;
    input.buttons = 1;
    input.sticks = {.5f, -.1f, 1, -1};
    ProcessingGraph graph;
    bool fault = false;
    check(graph.process(input, fault).buttons == 1 && !fault, "passthrough");
    check(input.pressed(Button::South) && !input.pressed(static_cast<Button>(32))
        && !input.pressed(static_cast<Button>(std::numeric_limits<unsigned>::max())),
        "invalid button enum is safe and unpressed");
    check(graph.add({Operation::Remap, 0, 0, 1}), "add remap");
    check(graph.add({Operation::Deadzone, .2f}), "add deadzone");
    check(graph.add({Operation::Scale, 2}), "add scale");
    check(graph.add({Operation::Invert, 0, 0}), "add inversion");
    auto out = graph.process(input, fault);
    check(out.buttons == 2 && near(out.sticks[0], -.75f) && out.sticks[1] == 0
        && out.sticks[2] == 1 && out.sticks[3] == -1 && !fault, "composed transforms");
    check(out.sequence == input.sequence && out.timestampNs == input.timestampNs, "transform preserves trace metadata");
    check(!graph.add({Operation::Deadzone, 1}), "invalid deadzone");
    check(!graph.add({Operation::Remap, 0, 32, 0}), "invalid shift");
    check(!graph.add({Operation::Invert, 0, 4}), "invalid axis");
    check(!graph.add({Operation::Curve, 0}), "invalid curve");
    check(!graph.add({static_cast<Operation>(999), 0}), "invalid operation");
    check(!graph.add({Operation::Scale, std::numeric_limits<float>::infinity()}), "nonfinite node parameter");
    ProcessingGraph full;
    for (int i = 0; i < 16; ++i)
        check(full.add({Operation::Passthrough}), "bounded graph accepts available slot");
    check(!full.add({Operation::Passthrough}), "bounded graph rejects overflow");
    check(full.process(input, fault).sticks == input.sticks && !fault, "rejected graph edit preserves valid pipeline");

    for (int invalid = 0; invalid < 5; ++invalid) {
        auto malformed = input;
        switch (invalid) {
        case 0: malformed.sticks[0] = std::numeric_limits<float>::quiet_NaN(); break;
        case 1: malformed.sticks[1] = std::numeric_limits<float>::infinity(); break;
        case 2: malformed.triggers[0] = -.01f; break;
        case 3: malformed.triggers[1] = 1.01f; break;
        case 4: malformed.buttons = 1u << 20; break;
        }
        out = graph.process(malformed, fault);
        check(out.neutral() && fault && out.sequence == input.sequence
            && out.timestampNs == input.timestampNs, "malformed state produces neutral output with fault and trace identity");
    }
    input.connected = false;
    check(graph.process(input, fault).neutral() && !fault, "disconnect neutral without processing fault");
    input.connected = true;
    check(!graph.process(input, fault).neutral() && !fault, "valid state recovers after previous malformed frame");

    ProcessingGraph curve;
    check(curve.add({Operation::Curve, 2}), "curve accepted");
    constexpr std::array<float, 7> source{-1, -.75f, -.5f, 0, .25f, .5f, 1};
    constexpr std::array<float, 7> expected{-1, -.5625f, -.25f, 0, .0625f, .25f, 1};
    std::array<ControllerState, source.size()> firstRun{};
    for (int replay = 0; replay < 3; ++replay) {
        for (std::size_t frame = 0; frame < source.size(); ++frame) {
            input.sequence = frame + 1;
            input.timestampNs = frame * 1'000'000;
            input.sticks.fill(source[frame]);
            out = curve.process(input, fault);
            check(!fault && near(out.sticks[0], expected[frame]), "recorded curve trace matches independent expected output");
            if (replay == 0)
                firstRun[frame] = out;
            else
                check(out.sticks == firstRun[frame].sticks && out.buttons == firstRun[frame].buttons
                    && out.sequence == firstRun[frame].sequence && out.timestampNs == firstRun[frame].timestampNs,
                    "identical trace replay is deterministic");
        }
    }
}

void queueTests()
{
    SpscQueue<int, 2> queue;
    int value{};
    check(queue.push(1) && queue.push(2) && !queue.push(3), "bounded overflow rejects newest item");
    check(queue.pop(value) && value == 1 && queue.push(4), "queue wrap");
    check(queue.pop(value) && value == 2 && queue.pop(value) && value == 4 && !queue.pop(value), "queue ordering");
    SpscQueue<int, 1> single;
    check(single.push(9) && !single.push(10) && single.pop(value) && value == 9
        && single.push(11) && single.pop(value) && value == 11, "capacity-one queue wraps and recovers after overflow");

    struct Payload { std::uint64_t sequence; std::array<std::uint64_t, 8> words; };
    SpscQueue<Payload, 64> concurrent;
    constexpr std::uint64_t count = 200'000;
    constexpr std::uint64_t salt = 0x9e3779b97f4a7c15ULL;
    std::atomic<bool> abort{false};
    std::jthread producer([&] {
        for (std::uint64_t sequence = 1; sequence <= count && !abort.load(); ++sequence) {
            Payload payload{sequence, {}};
            for (std::size_t i = 0; i < payload.words.size(); ++i)
                payload.words[i] = sequence ^ (salt + i);
            while (!concurrent.push(payload)) {
                if (abort.load())
                    return;
                std::this_thread::yield();
            }
        }
    });
    const auto deadline = Clock::now() + std::chrono::seconds(5);
    bool consistent = true;
    std::uint64_t received = 0;
    while (received < count && consistent && Clock::now() < deadline) {
        Payload payload{};
        if (!concurrent.pop(payload)) {
            std::this_thread::yield();
            continue;
        }
        consistent = payload.sequence == received + 1;
        for (std::size_t i = 0; i < payload.words.size(); ++i)
            consistent = consistent && payload.words[i] == (payload.sequence ^ (salt + i));
        ++received;
    }
    abort.store(true);
    producer.join();
    check(consistent && received == count, "200,000 concurrent queue transfers preserve ordering and complete payloads");
}

void runtimeTests()
{
    Runtime runtime;
    runtime.startSimulation();
    check(waitUntil([&] { return runtime.metrics().frames > 288; }, std::chrono::seconds(3)),
        "unconsumed UI queue cannot stall processing thread");
    const auto before = runtime.metrics();
    check(before.droppedSnapshots > 0, "slow consumer overflow is measured");
    Snapshot snapshot{};
    while (runtime.poll(snapshot)) {}
    check(snapshot.input.connected && snapshot.outputEnabled && !snapshot.output.neutral(), "simulated graph reaches output");

    const auto allocationFrames = runtime.metrics().frames;
    allocationCount.store(0);
    countAllocations.store(true);
    std::this_thread::sleep_for(std::chrono::milliseconds(60));
    countAllocations.store(false);
    check(allocationCount.load() == 0 && runtime.metrics().frames > allocationFrames,
        "warmed steady-state engine performs no intercepted C++ allocations");

    runtime.stopAllOutput();
    const auto stopSequence = runtime.metrics().frames;
    bool acknowledged = false;
    bool allNeutral = true;
    check(waitUntil([&] {
        while (runtime.poll(snapshot)) {
            // At most one already-started frame may publish after this control change.
            if (snapshot.input.sequence > stopSequence + 1) {
                acknowledged = true;
                allNeutral = allNeutral && snapshot.output.neutral() && !snapshot.outputEnabled;
            }
        }
        return acknowledged;
    }, std::chrono::seconds(1)) && allNeutral, "stop all output receives neutral engine acknowledgement");
    check(runtime.simulationConnected() && !runtime.outputEnabled(), "stop preserves input monitoring");

    runtime.startSimulation();
    const auto restartSequence = runtime.metrics().frames;
    bool restarted = false;
    check(waitUntil([&] {
        while (runtime.poll(snapshot)) {
            if (snapshot.input.sequence > restartSequence + 1)
                restarted = snapshot.input.connected && snapshot.outputEnabled;
        }
        return restarted;
    }, std::chrono::seconds(1)), "explicit start re-enables simulated output after stop");
    runtime.disconnectSimulation();
    const auto disconnectSequence = runtime.metrics().frames;
    bool disconnected = false;
    bool disconnectNeutral = true;
    check(waitUntil([&] {
        while (runtime.poll(snapshot)) {
            if (snapshot.input.sequence > disconnectSequence + 1) {
                disconnected = true;
                disconnectNeutral = disconnectNeutral && !snapshot.input.connected
                    && snapshot.output.neutral() && !snapshot.outputEnabled;
            }
        }
        return disconnected;
    }, std::chrono::seconds(1)) && disconnectNeutral, "disconnect disables simulated output and acknowledges neutral state");
    std::cout << "PASS controller traces, faults, bounded graph, concurrent queue, C++ allocation probe, independent loop, stop/restart/disconnect; frames="
              << before.frames << '\n';
}
} // namespace

int main()
{
    graphTests();
    queueTests();
    runtimeTests();
}
