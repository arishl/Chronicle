#include "AsyncBenchmarker.hpp"
#include "AsyncLogger/AsyncLogger.hpp"
#include <chrono>
#include <fstream>
#include <iostream>
#include <thread>

bool AsyncBenchmarker::benchmark_async() {
    AsyncLogger logger{"async_log.txt"};
    const LogLevel AUDIT{32, "[AUDIT]"};
    const LogLevel SQLITE{35, "[SQLITE]"};
    const auto start_async = std::chrono::high_resolution_clock::now();
    auto cProducer = logger.register_producer();
    for (int i = 0; i < 50; ++i) {
        LogMessage msg(AUDIT, "Async log message", i);
        LogMessage msg1(LogLevel::TRACE, "Async log message", i);
        LogMessage msg2(SQLITE, "Async log message", i);
        for (int u = 0; u < 30000; ++u) {
            cProducer.log(msg1);
            cProducer.log(msg);
            cProducer.log(msg2);
            cProducer.log(LogLevel::DEBUG, "Async log message", i);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    logger.stop();
    const auto async_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::high_resolution_clock::now() - start_async).count();
    std::cout << "Async logging took: " << async_ms << " ms\n";

    return true;
}

bool AsyncBenchmarker::benchmark_generic() {
    const auto start_sync = std::chrono::high_resolution_clock::now();
    {
        std::ofstream file("sync_log.txt");
        for (int i = 0; i < 50; ++i) {
            for (int u = 0; u < 30000; ++u) {
                file << "Sync log message " << i << '\n';
                file.flush();
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    const auto sync_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::high_resolution_clock::now() - start_sync).count();
    std::cout << "Sync logging took: " << sync_ms << " ms\n";

    return true;
}

bool AsyncBenchmarker::benchmark_all() {
    std::cout << "\n========== Logging Benchmarks ==========\n";
    benchmark_async();
    benchmark_generic();
    std::cout << "\n========================================\n";

    return true;
}
