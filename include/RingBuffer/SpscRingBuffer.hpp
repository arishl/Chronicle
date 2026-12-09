#ifndef CHRONICLE_SPSC_RING_BUFFER_HPP
#define CHRONICLE_SPSC_RING_BUFFER_HPP

#include <atomic>
#include <cstddef>
#include <memory>
#include <stdexcept>
#include <utility>

// Exactly one producer may call push(), and exactly one consumer may call pop().
// Neither operation retries or waits. Message assignment must also be nonblocking
// for the complete operation to have a bounded-step progress guarantee.
template<typename DataType>
class SpscRingBuffer {
    static_assert(std::atomic<size_t>::is_always_lock_free,
                  "SpscRingBuffer requires lock-free size_t atomics");
public:
    explicit SpscRingBuffer(size_t aCapacity)
        : mCapacity{aCapacity}, mMask{aCapacity - 1} {
        if (aCapacity == 0 || (aCapacity & (aCapacity - 1)) != 0) {
            throw std::invalid_argument("SpscRingBuffer capacity must be a nonzero power of two");
        }
        mBuffer = std::make_unique<DataType[]>(aCapacity);
    }

    SpscRingBuffer(const SpscRingBuffer&) = delete;
    SpscRingBuffer& operator=(const SpscRingBuffer&) = delete;
    SpscRingBuffer(SpscRingBuffer&&) = delete;
    SpscRingBuffer& operator=(SpscRingBuffer&&) = delete;

    bool push(const DataType& aData) noexcept { return push_impl(aData); }
    bool push(DataType&& aData) noexcept { return push_impl(std::move(aData)); }

    [[nodiscard]] bool pop(DataType& aData) noexcept {
        const auto cRead = mRead.load(std::memory_order_relaxed);
        if (cRead == mWrite.load(std::memory_order_acquire)) {
            return false;
        }
        aData = mBuffer[cRead & mMask];
        // Reading must finish before the producer reuses this slot.
        mRead.store(cRead + 1, std::memory_order_release);
        return true;
    }

    [[nodiscard]] bool is_empty() const noexcept {
        return mRead.load(std::memory_order_acquire) == mWrite.load(std::memory_order_acquire);
    }

private:
    template<typename U>
    bool push_impl(U&& aData) noexcept {
        const auto cWrite = mWrite.load(std::memory_order_relaxed);
        if (cWrite - mRead.load(std::memory_order_acquire) >= mCapacity) {
            return false;
        }
        mBuffer[cWrite & mMask] = std::forward<U>(aData);
        // Only this producer updates mWrite: no reservation or CAS is needed.
        mWrite.store(cWrite + 1, std::memory_order_release);
        return true;
    }

    const size_t mCapacity;
    const size_t mMask;
    // Separate the frequently written counters on common cache-line sizes.
    alignas(64) std::atomic<size_t> mRead{0};
    alignas(64) std::atomic<size_t> mWrite{0};
    std::unique_ptr<DataType[]> mBuffer;
};

#endif // CHRONICLE_SPSC_RING_BUFFER_HPP
