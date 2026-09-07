#pragma once
#include "processing_graph.h"
#include "spsc_queue.h"
#include <atomic>
#include <thread>

namespace apollo::core {
struct Snapshot { ControllerState input, output; std::uint64_t processingNs{}; bool fault{}; bool outputEnabled{}; };
struct Metrics { std::uint64_t frames{}, droppedSnapshots{}, faults{}, deadlineMisses{}, maxProcessingNs{}; };
class Runtime {
public:
    explicit Runtime(ProcessingGraph graph = {});
    ~Runtime();
    void startSimulation() noexcept { simulation_.store(true); output_.store(true); }
    void stopAllOutput() noexcept { output_.store(false); }
    void disconnectSimulation() noexcept { output_.store(false); simulation_.store(false); }
    bool outputEnabled() const noexcept { return output_.load(); }
    bool simulationConnected() const noexcept { return simulation_.load(); }
    bool poll(Snapshot& result) noexcept { return snapshots_.pop(result); }
    Metrics metrics() const noexcept;
private:
    void run(std::stop_token token);
    ProcessingGraph graph_;
    SpscQueue<Snapshot, 256> snapshots_;
    std::atomic<bool> simulation_{false}, output_{false};
    std::atomic<std::uint64_t> frames_{}, dropped_{}, faults_{}, misses_{}, maxNs_{};
    std::jthread thread_;
};
}
