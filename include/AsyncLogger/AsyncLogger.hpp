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
#include "../RingBuffer/RingBuffer.hpp"
#include "LogLevel.hpp"
#include "LogMessage.hpp"

class AsyncLogger {
    struct Control {
        std::atomic<bool> mRunning{true};
        RingBuffer<LogMessage> mBuffer{1024};
    };
    static_assert(std::atomic<bool>::is_always_lock_free);

public:
    using ThreadID = uint32_t;
    using FileName = std::string;

    // Move-only. Use each handle from just one producer at a time.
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
        explicit Producer(std::shared_ptr<Control> control)
            : mControl{std::move(control)} {}
        std::shared_ptr<Control> mControl;
        RingBuffer<LogMessage>::Scratch mScratch;
    };

    explicit AsyncLogger(const FileName& aFilename);
    ~AsyncLogger();
    // Registration allocates a private scratch message. Register before the hot path.
    [[nodiscard]] Producer register_producer();
    // Compatibility API: first use per thread allocates a scratch message.
    bool log(const LogMessage& aLogMessage);
    bool log(LogLevel aLevel, const char* aMessage, ThreadID aThreadID);
    // Producers must be quiescent before stop(). Drains accepted messages.
    void stop();

private:
    std::shared_ptr<Control> mControl = std::make_shared<Control>();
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
