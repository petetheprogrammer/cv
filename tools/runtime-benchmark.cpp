#include "core/runtime.h"
#include <algorithm>
#include <chrono>
#include <iostream>
#include <thread>
#include <vector>

int main() {
    using Clock=std::chrono::steady_clock;
    apollo::core::Runtime runtime;
    runtime.startSimulation();
    std::vector<std::uint64_t> samples; samples.reserve(6000);
    const auto begin=Clock::now();
    while(Clock::now()-begin<std::chrono::seconds(5)) {
        apollo::core::Snapshot snapshot;
        while(runtime.poll(snapshot)) samples.push_back(snapshot.processingNs);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    const auto seconds=std::chrono::duration<double>(Clock::now()-begin).count();
    runtime.stopAllOutput(); const auto m=runtime.metrics();
    std::sort(samples.begin(),samples.end());
    if(samples.empty()) return 1;
    std::cout << "{\n  \"simulationOnly\": true,\n  \"seconds\": " << seconds
      << ",\n  \"frames\": " << m.frames << ",\n  \"frequencyHz\": " << m.frames/seconds
      << ",\n  \"processingP50Us\": " << samples[samples.size()/2]/1000.0
      << ",\n  \"processingP99Us\": " << samples[samples.size()*99/100]/1000.0
      << ",\n  \"processingMaxUs\": " << m.maxProcessingNs/1000.0
      << ",\n  \"deadlineMisses\": " << m.deadlineMisses
      << ",\n  \"droppedUiSnapshots\": " << m.droppedSnapshots
      << ",\n  \"faults\": " << m.faults << "\n}\n";
}
