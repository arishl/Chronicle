//
// Created by Aris Lemmenes on 11/11/25.
//

#ifndef LFRBLOGGING_RINGBUFFER_H
#define LFRBLOGGING_RINGBUFFER_H

#include <atomic>
#include <cstddef>
#include <stdexcept>
#include <utility>

template<typename DataType>
class RingBuffer {
public:
    explicit RingBuffer(size_t aCapacity);
    ~RingBuffer();
    RingBuffer(const RingBuffer&) = delete;
    RingBuffer(RingBuffer&&) = delete;
    RingBuffer& operator=(const RingBuffer&) = delete;
    RingBuffer& operator=(RingBuffer&&) = delete;

    [[nodiscard]] bool pop(DataType& aData) noexcept;
    bool push(const DataType& aData) noexcept;
    bool push(DataType&& data) noexcept;
    [[nodiscard]] bool is_empty() const noexcept;
private:
    static constexpr size_t CACHE_LINE {alignof(std::max_align_t)};
    size_t mCapacity;
    size_t mMaxIndex;
    alignas(CACHE_LINE) std::atomic<size_t> mRead{0};
    alignas(CACHE_LINE) std::atomic<size_t> mWrite{0};
    alignas(CACHE_LINE) std::atomic<size_t> mReservedWrite{0};
    DataType* mBuffer;
    template<typename U>
    bool push_impl(U&& aData) noexcept;
};

template<typename DataType>
RingBuffer<DataType>::RingBuffer(const size_t aCapacity)
    : mCapacity{aCapacity}, mMaxIndex {aCapacity-1} {
    if (aCapacity == 0 || (aCapacity & (aCapacity - 1)) != 0) {
        throw std::invalid_argument("RingBuffer capacity must be a nonzero power of two");
    }
    // Ordinary array new honors DataType's alignment and matches delete[].
    mBuffer = new DataType[mCapacity];
}

template<typename DataType>
RingBuffer<DataType>::~RingBuffer() {
    delete[] mBuffer;
}

template <typename DataType>
bool RingBuffer<DataType>::pop(DataType& aData) noexcept {
    const auto cRead {mRead.load(std::memory_order_relaxed)};
    const auto cWrite {mWrite.load(std::memory_order_acquire)};
    if (cRead == cWrite) {
        return false;
    }
    aData = mBuffer[cRead & mMaxIndex];
    // Publish completion of the read before a producer reuses this slot.
    mRead.store(cRead+1, std::memory_order_release);
    return true;
}

template <typename DataType>
bool RingBuffer<DataType>::push(const DataType& aData) noexcept {
    return push_impl(aData);
}

template <typename DataType>
bool RingBuffer<DataType>::push(DataType&& data) noexcept {
    return push_impl(std::move(data));
}

template <typename DataType>
template <typename U>
bool RingBuffer<DataType>::push_impl(U&& aData) noexcept{
    auto cWrite = mReservedWrite.load(std::memory_order_relaxed);
    for (;;) {
        if (cWrite - mRead.load(std::memory_order_acquire) >= mCapacity) {
            return false;
        }
        // Claim only if there is space. Never roll back a shared ticket:
        // another producer may already have reserved the following position.
        if (mReservedWrite.compare_exchange_weak(
            cWrite, cWrite + 1,
            std::memory_order_relaxed, std::memory_order_relaxed)) {
            break;
        }
    }
    mBuffer[cWrite & mMaxIndex] = std::forward<U>(aData);
    // Publish in reservation order. A delayed earlier producer blocks this
    // loop, so the algorithm is mutex-free, not formally lock-free.
    auto cExpected {cWrite};
    while (!mWrite.compare_exchange_weak(
        cExpected,
        cWrite + 1,
        std::memory_order_release,
        std::memory_order_relaxed)) {
        cExpected = cWrite;
    }
    return true;
}

template <typename DataType>
bool RingBuffer<DataType>::is_empty() const noexcept{
    return mRead.load(std::memory_order_acquire) == mWrite.load(std::memory_order_acquire);
}


#endif //LFRBLOGGING_RINGBUFFER_H
