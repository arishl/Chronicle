//
// Created by Aris Lemmenes on 11/12/25.
//

#ifndef LFRBLOGGING_ASYNCLOGGER_H
#define LFRBLOGGING_ASYNCLOGGER_H

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>
#include "../RingBuffer/SpscRingBuffer.hpp"
#include "LogLevel.hpp"
#include "LogMessage.hpp"

class AsyncLogger {
    struct Control {
        std::atomic<bool> mRunning{true};
    };
    struct ProducerQueue {
        SpscRingBuffer<LogMessage> mBuffer{1024};
        ProducerQueue* mNext = nullptr; // Immutable after publication.
    };
    static_assert(std::atomic<bool>::is_always_lock_free);
    static_assert(std::atomic<ProducerQueue*>::is_always_lock_free);

public:
    using ThreadID = uint32_t;
    using FileName = std::string;

    // Move-only. Use each handle from just one producer at a time. The logger
    // retains its queue until destruction, even if this handle is destroyed.
    class Producer {
    public:
        Producer(const Producer&) = delete;
        Producer& operator=(const Producer&) = delete;
        Producer(Producer&&) noexcept = default;
        Producer& operator=(Producer&&) noexcept = default;
        bool log(const LogMessage& aLogMessage) noexcept;
        bool log(LogLevel aLevel, const char* aMessage, ThreadID aThreadID);
    private:
        friend class AsyncLogger;
        Producer(std::shared_ptr<Control> aControl, std::shared_ptr<ProducerQueue> aQueue)
            : mControl{std::move(aControl)}, mQueue{std::move(aQueue)} {}
        std::shared_ptr<Control> mControl;
        std::shared_ptr<ProducerQueue> mQueue;
    };

    explicit AsyncLogger(const FileName& aFilename);
    ~AsyncLogger();
    // Registration allocates and takes a mutex. Register before the hot path.
    [[nodiscard]] Producer register_producer();
    // Compatibility API: first use per thread/logger registers automatically.
    bool log(const LogMessage& aLogMessage);
    bool log(LogLevel aLevel, const char* aMessage, ThreadID aThreadID);
    // Producers must be quiescent before stop(). Drains accepted messages.
    void stop();

private:
    std::shared_ptr<Control> mControl = std::make_shared<Control>();
    std::vector<std::shared_ptr<ProducerQueue>> mQueues;
    std::atomic<ProducerQueue*> mHead{nullptr};
    std::mutex mRegistrationMutex;
    std::mutex mStopMutex;
    int mFD;
    std::thread mWorker;

    struct Line {
        using Length = uint32_t;
        Length mLen;
        char mData[512];
    };

    struct CachedTime {
        uint64_t second = 0;
        char formatted[32] = {0};
    };

    static size_t format_timestamp(char* aOut, uint64_t aTimestampMS);
    void flush_batch(std::vector<Line>& aLocalBuffer) const;
    void worker_loop();
};

inline size_t write_int(char* aOut, uint32_t aValue, const int aWidth) {
    for (int i = aWidth - 1; i >= 0; --i) {
        aOut[i] = '0' + (aValue % 10);
        aValue /= 10;
    }
    return aWidth;
}

#endif //LFRBLOGGING_ASYNCLOGGER_H
