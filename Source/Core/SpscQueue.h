#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace acna {

// Single-producer / single-consumer lock-free ring buffer.
//
// Used to carry note events and parameter edits from the UI or generation
// thread to the audio thread. Never allocates, never blocks. If the consumer
// cannot keep up the producer's push fails, and the caller decides what to do
// (the engine counts drops rather than stalling the audio callback).
template <typename T, size_t Capacity>
class SpscQueue {
 public:
  static_assert((Capacity & (Capacity - 1)) == 0,
                "Capacity must be a power of two");

  bool push(const T& item) {
    const size_t write = write_.load(std::memory_order_relaxed);
    const size_t next = write + 1;
    if (next - read_.load(std::memory_order_acquire) > Capacity) {
      return false;
    }
    buffer_[write & (Capacity - 1)] = item;
    write_.store(next, std::memory_order_release);
    return true;
  }

  bool pop(T* item) {
    const size_t read = read_.load(std::memory_order_relaxed);
    if (read == write_.load(std::memory_order_acquire)) {
      return false;
    }
    *item = buffer_[read & (Capacity - 1)];
    read_.store(read + 1, std::memory_order_release);
    return true;
  }

  bool empty() const {
    return read_.load(std::memory_order_acquire) ==
           write_.load(std::memory_order_acquire);
  }

  size_t size() const {
    return write_.load(std::memory_order_acquire) -
           read_.load(std::memory_order_acquire);
  }

 private:
  T buffer_[Capacity]{};
  std::atomic<size_t> write_{0};
  std::atomic<size_t> read_{0};
};

}  // namespace acna
