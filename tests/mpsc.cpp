#include "AsyncLogger/AsyncLogger.hpp"
#include <array>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <latch>
#include <string>
#include <thread>
#include <vector>
#include <unistd.h>

#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "%s:%d: %s\n", \
    __FILE__, __LINE__, #expr); std::abort(); } } while (false)

namespace {
void boundaries() {
    for (auto n : {0, 3}) {
        try { RingBuffer<int> bad(n); CHECK(false); }
        catch (const std::invalid_argument&) {}
    }
    for (auto n : {1, 2, 16}) {
        RingBuffer<int> ring(n);
        int out = -1;
        for (int lap = 0; lap < 1000; ++lap) {
            CHECK(ring.is_empty() && !ring.pop(out));
            for (int i = 0; i < n; ++i) CHECK(ring.push(i));
            CHECK(!ring.is_empty() && !ring.push(99));
            for (int i = 0; i < n; ++i) CHECK(ring.pop(out) && out == i);
        }
    }
}

struct Gate {
    std::latch paused{1}, resume{1};
    void stall() {
        paused.count_down();
        resume.wait();
    }
};
thread_local Gate* gate = nullptr;
void pauseAfterPublish() noexcept { if (gate) gate->stall(); }
struct Value {
    int id = 0;
    Value& operator=(int n) noexcept { id = n; return *this; }
    Value& operator=(const Value& other) noexcept {
        if (gate) gate->stall();
        id = other.id;
        return *this;
    }
};

template<bool after, bool consumerFirst = false>
void progress() {
    using Queue = RingBuffer<Value, after ? pauseAfterPublish : nullptr>;
    Queue ring(2);
    Gate pause;
    std::thread slow([&] {
        typename Queue::Scratch scratch;
        if constexpr (after) {
            // Pause only at the post-publication hook.
            gate = &pause;
            CHECK(ring.push(scratch, 1));
        } else {
            gate = &pause;
            CHECK(ring.push(scratch, Value{1}));
        }
    });
    pause.paused.wait();
    Value out;
    if constexpr (consumerFirst) CHECK(ring.pop(out) && out.id == 1);
    CHECK(ring.push(Value{2}));
    if constexpr (after && !consumerFirst) CHECK(ring.pop(out) && out.id == 1);
    CHECK(ring.pop(out) && out.id == 2);
    // Recycle both slots many times while one producer is suspended.
    for (int i = 3; i < 1003; ++i)
        CHECK(ring.push(Value{i}) && ring.pop(out) && out.id == i);
    pause.resume.count_down();
    slow.join();
    if constexpr (!after) CHECK(ring.pop(out) && out.id == 1);
    CHECK(ring.is_empty());
}

struct Record {
    int producer, sequence;
    std::array<int, 64> payload;
};
void stress(int capacity) {
    constexpr int writers = 8, count = 20000;
    RingBuffer<Record> ring(capacity);
    std::latch start(writers);
    std::vector<std::thread> threads;
    for (int w = 0; w < writers; ++w) {
        threads.emplace_back([&, w] {
            RingBuffer<Record>::Scratch scratch;
            start.arrive_and_wait();
            for (int i = 0; i < count; ++i) {
                Record item{w, i, {}};
                item.payload.fill(w * count + i);
                while (!ring.push(scratch, item)) std::this_thread::yield();
            }
        });
    }
    std::array<int, writers> next{};
    for (int n = 0; n < writers * count; ++n) {
        Record r{};
        while (!ring.pop(r)) std::this_thread::yield();
        CHECK(r.producer >= 0 && r.producer < writers);
        CHECK(r.sequence == next[r.producer]++);
        for (int x : r.payload) CHECK(x == r.producer * count + r.sequence);
    }
    for (auto& t : threads) t.join();
    for (auto n : next) CHECK(n == count);
    CHECK(ring.is_empty());
}

void logger() {
    const auto path = "chronicle-test-" + std::to_string(getpid()) + ".log";
    std::remove(path.c_str());
    constexpr int writers = 4, count = 2000;
    AsyncLogger logger(path);
    auto retained = logger.register_producer();
    std::vector<std::thread> threads;
    for (int w = 0; w < writers; ++w) {
        threads.emplace_back([&,w] {
            auto handle = logger.register_producer();
            for (int i = 0; i < count; ++i) {
                LogMessage msg(LogLevel::INFO, std::to_string(i).c_str(), w);
                while (!(w % 2 ? handle.log(msg) : logger.log(msg))) std::this_thread::yield();
            }
        });
    }
    for (auto& t : threads) t.join();
    logger.stop();
    logger.stop();
    CHECK(!retained.log(LogLevel::INFO, "late", 0));
    CHECK(!logger.log(LogLevel::INFO, "late", 0));
    std::ifstream in(path);
    std::array<int, writers> next{};
    for (std::string line; std::getline(in, line);) {
        int w, i;
        auto pos = line.find("[T");
        CHECK(pos != std::string::npos);
        CHECK(std::sscanf(line.c_str()+pos, "[T%d] %d", &w, &i) == 2);
        CHECK(w >= 0 && w < writers && i == next[w]++);
    }
    for (auto n : next) CHECK(n == count);
    CHECK(std::remove(path.c_str()) == 0);
}
}

int main() {
    boundaries();
    progress<false>();
    progress<true>();
    progress<true, true>();
    stress(1);
    stress(8);
    stress(1024);
    logger();
    auto late = [] {
        AsyncLogger temp("/dev/null");
        return temp.register_producer();
    }();
    CHECK(!late.log(LogLevel::INFO, "after destruction", 0));
}
