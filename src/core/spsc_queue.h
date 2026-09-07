#pragma once
#include <array>
#include <atomic>
#include <cstddef>
#include <type_traits>

namespace apollo::core {
// One producer, one consumer. Full queues reject the newest item; never wait.
template<class T, std::size_t Capacity> class SpscQueue {
    static_assert(Capacity > 0 && std::is_trivially_copyable_v<T>);
    static_assert(std::atomic<std::size_t>::is_always_lock_free);
public:
    bool push(const T& value) noexcept {
        auto w = write_.load(std::memory_order_relaxed);
        auto next = (w + 1) % (Capacity + 1);
        if (next == read_.load(std::memory_order_acquire)) return false;
        data_[w] = value;
        write_.store(next, std::memory_order_release);
        return true;
    }
    bool pop(T& value) noexcept {
        auto r = read_.load(std::memory_order_relaxed);
        if (r == write_.load(std::memory_order_acquire)) return false;
        value = data_[r];
        read_.store((r + 1) % (Capacity + 1), std::memory_order_release);
        return true;
    }
private:
    std::array<T, Capacity + 1> data_{};
    alignas(64) std::atomic<std::size_t> write_{};
    alignas(64) std::atomic<std::size_t> read_{};
};
}
