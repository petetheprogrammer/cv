#include "runtime.h"
#include <chrono>
#ifdef _WIN32
#include <windows.h>
#endif

namespace apollo::core {
using Clock = std::chrono::steady_clock;
Runtime::Runtime(ProcessingGraph graph) : graph_(graph), thread_([this](std::stop_token token){run(token);}) {}
Runtime::~Runtime() { thread_.request_stop(); thread_.join(); }
Metrics Runtime::metrics() const noexcept { return {frames_.load(),dropped_.load(),faults_.load(),misses_.load(),maxNs_.load()}; }
void Runtime::run(std::stop_token token) {
    // Timer construction is outside steady state. No UI, device I/O, logging or plugins on this thread.
#ifdef _WIN32
    HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, 0x00000002, TIMER_ALL_ACCESS);
#endif
    auto deadline = Clock::now();
    std::uint64_t sequence = 0;
    while (!token.stop_requested()) {
        const auto begin = Clock::now();
        ControllerState input{};
        input.sequence = ++sequence;
        input.timestampNs = std::chrono::duration_cast<std::chrono::nanoseconds>(begin.time_since_epoch()).count();
        input.connected = simulation_.load();
        if (input.connected) {
            const float phase = static_cast<float>(sequence % 4000) * 0.0015707963f;
            input.sticks = {std::sin(phase)*.8f,std::cos(phase)*.6f,std::sin(phase*.5f)*.5f,0};
            input.triggers = {(std::sin(phase)+1)*.5f,0};
            input.buttons = (sequence / 400) % 2 ? 1u : 0u;
        }
        bool fault = false;
        auto output = graph_.process(input, fault);
        const bool enabled = output_.load() && input.connected && !fault;
        if (!enabled) output = neutralState(input);
        if (fault) { ++faults_; output_.store(false); }
        const auto elapsed = static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now()-begin).count());
        if (elapsed > maxNs_.load(std::memory_order_relaxed)) maxNs_.store(elapsed, std::memory_order_relaxed);
        if (!snapshots_.push({input,output,elapsed,fault,enabled})) ++dropped_;
        ++frames_;
        deadline += std::chrono::milliseconds(1);
        const auto now = Clock::now();
        if (now >= deadline) { ++misses_; deadline = now + std::chrono::milliseconds(1); }
#ifdef _WIN32
        if (timer) {
            LARGE_INTEGER due;
            due.QuadPart = -std::max<LONGLONG>(1, std::chrono::duration_cast<std::chrono::nanoseconds>(deadline-Clock::now()).count()/100);
            if (SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE)) WaitForSingleObject(timer, 10);
            else std::this_thread::sleep_until(deadline);
        } else
#endif
        std::this_thread::sleep_until(deadline);
    }
#ifdef _WIN32
    if (timer) CloseHandle(timer);
#endif
}
}
