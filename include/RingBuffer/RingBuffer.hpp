#pragma once

#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <type_traits>
#include <utility>

template<class T>
class RingBuffer {
    using Ticket = std::uint64_t;
    static constexpr Ticket empty(Ticket t) { return 2 * t; }
    static constexpr Ticket ready(Ticket t) { return 2 * t + 1; }

    struct alignas(16) Slot {
        Ticket stamp;
        std::uintptr_t address;

        T* payload() const { return reinterpret_cast<T*>(address); }
    };
    static_assert(std::atomic<Slot>::is_always_lock_free &&
                  std::atomic<Ticket>::is_always_lock_free,
                  "Chronicle requires lock-free 16-byte and 64-bit atomics");

    struct Cell {
        std::atomic<Slot> slot{Slot{}};
        ~Cell() {
            const auto current = slot.load(std::memory_order_relaxed);
            if (current.address) delete current.payload();
        }
    };

public:
    class Scratch {
        friend class RingBuffer;
        std::unique_ptr<T> value = std::make_unique<T>();
    };

    explicit RingBuffer(std::size_t capacity) : mCapacity(capacity) {
        if (!std::has_single_bit(capacity) || capacity >= (Ticket{1} << 62))
            throw std::invalid_argument("Expected a power-of-two capacity below 2^62");

        mCells = std::make_unique<Cell[]>(capacity);
        for (Ticket i = 0; i < capacity; ++i) {
            const Slot initial{empty(i), reinterpret_cast<std::uintptr_t>(new T{})};
            mCells[i].slot.store(initial, std::memory_order_relaxed);
        }
    }

    bool push(const T& value) { return push(localScratch(), value); }
    bool push(T&& value) { return push(localScratch(), std::move(value)); }

    template<class U>
    bool push(Scratch& scratch, U&& value) noexcept(std::is_nothrow_assignable_v<T&, U&&>) {
        if (!scratch.value) return false;
        *scratch.value = std::forward<U>(value);
        for (;;) {
            const Ticket tail = mTail.load(std::memory_order_relaxed);
            auto& slot = slotAt(tail);
            auto current = slot.load(std::memory_order_acquire);

            if (current.stamp == ready(tail - mCapacity)) return false;
            if (current.stamp == ready(tail)) {
                advanceTail(tail);
                continue;
            }
            if (current.stamp != empty(tail)) continue;

            const auto address = reinterpret_cast<std::uintptr_t>(scratch.value.release());
            const Slot message{ready(tail), address};
            if (!slot.compare_exchange_strong(current, message, std::memory_order_acq_rel)) {
                scratch.value.reset(message.payload());
                continue;
            }
            scratch.value.reset(current.payload());
            advanceTail(tail);
            return true;
        }
    }

    [[nodiscard]] bool pop(T& out) noexcept(std::is_nothrow_copy_assignable_v<T>) {
        const Ticket head = mHead.load(std::memory_order_relaxed);
        auto& slot = slotAt(head);
        const auto message = slot.load(std::memory_order_acquire);
        if (message.stamp != ready(head)) return false;

        advanceTail(head);
        out = *static_cast<const T*>(message.payload());
        slot.store({empty(head + mCapacity), message.address}, std::memory_order_release);
        mHead.store(head + 1, std::memory_order_release);
        return true;
    }

    [[nodiscard]] bool is_empty() const noexcept {
        for (;;) {
            const Ticket head = mHead.load(std::memory_order_acquire);
            const auto stamp = slotAt(head).load(std::memory_order_acquire).stamp;
            if (stamp == empty(head)) return true;
            if (stamp == ready(head)) return false;

            const auto next = slotAt(head + 1).load(std::memory_order_acquire);
            if (mHead.load(std::memory_order_acquire) == head)
                return next.stamp == empty(head + 1);
        }
    }

private:
    static Scratch& localScratch() {
        thread_local Scratch scratch;
        return scratch;
    }

    std::atomic<Slot>& slotAt(Ticket ticket) const noexcept {
        return mCells[ticket & (mCapacity - 1)].slot;
    }

    void advanceTail(Ticket ticket) noexcept {
        mTail.compare_exchange_strong(ticket, ticket + 1, std::memory_order_relaxed);
    }

    const Ticket mCapacity;
    std::unique_ptr<Cell[]> mCells;
    alignas(64) std::atomic<Ticket> mTail{0};
    alignas(64) std::atomic<Ticket> mHead{0};
};
