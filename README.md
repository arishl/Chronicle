# Chronicle

Chronicle is a C++23 asynchronous logger with one shared, bounded, lock-free
multiple-producer, single-consumer (MPSC) ring. One worker drains accepted
messages in publication order and batches writes to disk.

## Usage

```cpp
#include "AsyncLogger/AsyncLogger.hpp"

AsyncLogger logger("application.log");
auto producer = logger.register_producer();
LogMessage message(LogLevel::INFO, "Hello, Chronicle!", 1);
if (!producer.log(message)) {
    // Count a drop, retry later, or use another sink.
}
logger.stop();
```

Register one handle per producer before the hot path. Finish all producer
calls before stopping or destroying the logger. Stop drains the ring and
joins the worker. Handles reject further messages after shutdown. Direct
logger.log calls allocate scratch storage on first use per thread.

All producers share **1,024 slots total**. A burst from one producer can
fill the ring. Enqueue returns false on a full ring. FIFO follows the
successful atomic publications, which can differ from timestamp order.
Configure custom log levels before concurrent use.

## Build and test

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

Tests pause producers before and after publication, exercise producer and
consumer helping, check repeated wraparound at capacity one, verify payloads
and FIFO per writer under contention, and check the drained log on disk.
