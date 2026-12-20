// SPDX-License-Identifier: AGPL-3.0-only
// Bounded single-producer/single-consumer queue. All storage is allocated by the
// constructor; tryPush/tryPop never allocate, lock or block (lock-free for
// trivially copyable T). Exactly one thread may push and one thread may pop.
#pragma once

#include <atomic>
#include <cstddef>
#include <vector>

namespace vcompat {

  template <typename T>
  class SpscQueue {
    public:
      explicit SpscQueue(std::size_t capacity) : slots_(capacity + 1) {}
      SpscQueue(const SpscQueue&) = delete;
      SpscQueue& operator=(const SpscQueue&) = delete;

      std::size_t capacity() const { return slots_.size() - 1; }

      bool tryPush(const T& value) {
        const std::size_t write = write_.load(std::memory_order_relaxed);
        const std::size_t next = advance(write);
        if (next == read_.load(std::memory_order_acquire))
          return false;
        slots_[write] = value;
        write_.store(next, std::memory_order_release);
        return true;
      }

      bool tryPop(T& value) {
        const std::size_t read = read_.load(std::memory_order_relaxed);
        if (read == write_.load(std::memory_order_acquire))
          return false;
        value = slots_[read];
        read_.store(advance(read), std::memory_order_release);
        return true;
      }

      // Approximate when called concurrently; exact when both sides are quiet.
      std::size_t size() const {
        const std::size_t write = write_.load(std::memory_order_acquire);
        const std::size_t read = read_.load(std::memory_order_acquire);
        return write >= read ? write - read : write + slots_.size() - read;
      }

    private:
      std::size_t advance(std::size_t index) const { return index + 1 == slots_.size() ? 0 : index + 1; }

      std::vector<T> slots_;
      alignas(64) std::atomic<std::size_t> write_{0};
      alignas(64) std::atomic<std::size_t> read_{0};
  };

} // namespace vcompat
