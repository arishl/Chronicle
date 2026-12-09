//
// Created by Aris Lemmenes on 11/12/25.
//
#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <stdexcept>
#include <type_traits>
#include <unistd.h>
#include <fcntl.h>
#include <sys/uio.h>

#include "../../include/AsyncLogger/AsyncLogger.hpp"


AsyncLogger::AsyncLogger(const FileName& aFilename) {
    mFD = open(aFilename.c_str(),
               O_WRONLY | O_CREAT | O_APPEND,
               0644);
    if (mFD < 0) {
        throw std::runtime_error("Failed to open log file");
    }
    static_assert(std::is_nothrow_copy_assignable_v<LogMessage>);
    try {
        mWorker = std::thread(&AsyncLogger::worker_loop, this);
    } catch (...) {
        close(mFD);
        throw;
    }
}

AsyncLogger::~AsyncLogger() {
    stop();
    if (mFD >= 0) {
        close(mFD);
    }
}

bool AsyncLogger::Producer::log(const LogMessage& aLogMessage) noexcept {
    return mQueue && mControl->mRunning.load(std::memory_order_acquire)
        && mQueue->mBuffer.push(aLogMessage);
}

bool AsyncLogger::Producer::log(const LogLevel aLevel, const char* aMessage,
                                const ThreadID aThreadID) {
    return log(LogMessage(aLevel, aMessage, aThreadID));
}

AsyncLogger::Producer AsyncLogger::register_producer() {
    std::lock_guard cLock(mRegistrationMutex);
    if (!mControl->mRunning.load(std::memory_order_acquire)) {
        throw std::logic_error("Cannot register a producer after logger stop");
    }
    auto cQueue = std::make_shared<ProducerQueue>();
    cQueue->mNext = mHead.load(std::memory_order_relaxed);
    mQueues.push_back(cQueue);
    // Append-only registry: the worker never locks or accesses mQueues.
    mHead.store(cQueue.get(), std::memory_order_release);
    return Producer(mControl, std::move(cQueue));
}

bool AsyncLogger::log(const LogMessage& aLogMessage) {
    if (!mControl->mRunning.load(std::memory_order_acquire)) {
        return false;
    }
    // Strong control identities prevent address-reuse/ABA bugs when a logger
    // is destroyed and another logger is created on the same thread/address.
    thread_local std::vector<Producer> cProducers;
    for (auto& cProducer : cProducers) {
        if (cProducer.mControl.get() == mControl.get()) {
            return cProducer.log(aLogMessage);
        }
    }
    // Retire cached handles for stopped loggers on the registration slow path.
    std::erase_if(cProducers, [](const Producer& aProducer) {
        return !aProducer.mControl->mRunning.load(std::memory_order_acquire);
    });
    cProducers.push_back(register_producer());
    return cProducers.back().log(aLogMessage);
}

bool AsyncLogger::log(const LogLevel aLevel, const char* aMessage,
                      const ThreadID aThreadID) {
    return log(LogMessage(aLevel, aMessage, aThreadID));
}

void AsyncLogger::stop() {
    std::lock_guard cStopLock(mStopMutex);
    {
        // Synchronize with registration so the final sweep includes every
        // successfully registered queue. Producers must already be quiescent.
        std::lock_guard cRegistrationLock(mRegistrationMutex);
        mControl->mRunning.store(false, std::memory_order_release);
    }
    if (mWorker.joinable()) {
        mWorker.join();
    }
}

size_t AsyncLogger::format_timestamp(char* aOut, uint64_t aTimestampMS) {
    thread_local CachedTime cCachedTime;

    const uint64_t seconds = aTimestampMS / 1000;
    const uint64_t ms = aTimestampMS % 1000;

    if (cCachedTime.second != seconds) {
        cCachedTime.second = seconds;

        auto t = static_cast<time_t>(seconds);
        std::tm tm{};
#if defined(_WIN32)
        localtime_s(&tm, &t);
#else
        localtime_r(&t, &tm);
#endif

        char* p = cCachedTime.formatted;
        p += write_int(p, tm.tm_year + 1900, 4);
        *p++ = '-';
        p += write_int(p, tm.tm_mon + 1, 2);
        *p++ = '-';
        p += write_int(p, tm.tm_mday, 2);
        *p++ = ' ';
        p += write_int(p, tm.tm_hour, 2);
        *p++ = ':';
        p += write_int(p, tm.tm_min, 2);
        *p++ = ':';
        p += write_int(p, tm.tm_sec, 2);
        *p = '\0';
    }

    char* p = aOut;
    const char* src = cCachedTime.formatted;
    while (*src)
        *p++ = *src++;

    *p++ = '.';
    p += write_int(p, static_cast<uint32_t>(ms), 3);

    return p - aOut;
}

void AsyncLogger::flush_batch(std::vector<Line>& aLocalBuffer) const {
    std::vector<iovec> cIOVec;
    cIOVec.reserve(aLocalBuffer.size());
    for (auto& [cLen, cData] : aLocalBuffer) {
        cIOVec.push_back(iovec{cData, cLen});
    }
    size_t cFirst = 0;
    while (cFirst < cIOVec.size()) {
        const auto cWritten = writev(mFD, cIOVec.data() + cFirst,
                                    static_cast<int>(cIOVec.size() - cFirst));
        if (cWritten < 0 && errno == EINTR) {
            continue;
        }
        if (cWritten <= 0) {
            break; // Disk errors are not currently reported through the API.
        }
        auto cRemaining = static_cast<size_t>(cWritten);
        while (cFirst < cIOVec.size() && cRemaining >= cIOVec[cFirst].iov_len) {
            cRemaining -= cIOVec[cFirst++].iov_len;
        }
        if (cFirst < cIOVec.size()) {
            auto& cIO = cIOVec[cFirst];
            cIO.iov_base = static_cast<char*>(cIO.iov_base) + cRemaining;
            cIO.iov_len -= cRemaining;
        }
    }
    aLocalBuffer.clear();
}

void AsyncLogger::worker_loop() {
    static constexpr size_t MAX_BATCH_BYTES = 32 * 1024;
    static constexpr size_t MAX_BATCH_LINES = 128;
    static constexpr size_t MESSAGES_PER_QUEUE = 32;
    std::vector<Line> cLocalBuffer;
    cLocalBuffer.reserve(MAX_BATCH_LINES);
    size_t cBatchBytes = 0;
    for (;;) {
        // Load running before the head: after observing stop, the head includes
        // all completed registrations. Queues remain alive until worker join.
        const bool cRunning = mControl->mRunning.load(std::memory_order_acquire);
        bool cGotMsg = false;
        for (auto* cQueue = mHead.load(std::memory_order_acquire);
             cQueue != nullptr; cQueue = cQueue->mNext) {
            // A bounded quota prevents a busy producer from starving others.
            for (size_t i = 0; i < MESSAGES_PER_QUEUE; ++i) {
                LogMessage cMsg{};
                if (!cQueue->mBuffer.pop(cMsg)) {
                    break;
                }
                cGotMsg = true;
                char cTS[32];
                const size_t cTSLen = format_timestamp(cTS, cMsg.mTimestamp);
                const char* cLevelStr = LogLevel::to_string(cMsg.mLevel);
                Line& cLine = cLocalBuffer.emplace_back();
                const int cLen = std::snprintf(
                    cLine.mData, sizeof(cLine.mData), "%.*s %s [T%u] %s\n",
                    static_cast<int>(cTSLen), cTS, cLevelStr,
                    cMsg.mThreadID, cMsg.mMessage);
                cLine.mLen = cLen < 0 ? 0 : static_cast<Line::Length>(
                    std::min(static_cast<size_t>(cLen), sizeof(cLine.mData) - 1));
                cBatchBytes += cLine.mLen;
                if (cBatchBytes >= MAX_BATCH_BYTES || cLocalBuffer.size() >= MAX_BATCH_LINES) {
                    flush_batch(cLocalBuffer);
                    cBatchBytes = 0;
                }
            }
        }
        if (!cGotMsg) {
            // Flush low-volume traffic too, rather than waiting for a full batch.
            flush_batch(cLocalBuffer);
            cBatchBytes = 0;
            if (!cRunning) {
                break;
            }
            std::this_thread::sleep_for(std::chrono::microseconds(30));
        }
    }
}
