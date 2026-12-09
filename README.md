# Chronicle

Chronicle is an asynchronous C++23 logging library that uses custom lock-free
ring buffers to support **multiple producers and a single logging consumer**.
Each producer writes to its own single-producer, single-consumer (SPSC) buffer,
and one background worker drains the buffers and writes messages to disk.

Once a producer is registered, enqueueing takes no locks and performs no
allocation. A full buffer rejects the message rather than waiting for space.
Producer registration and file I/O are not lock-free.

## Usage

```cpp
#include "AsyncLogger/AsyncLogger.hpp"

AsyncLogger logger("application.log");
auto producer = logger.register_producer();

if (!producer.log(LogMessage(LogLevel::INFO, "Hello, Chronicle!", 1))) {
    // The buffer is full or the logger has stopped.
}

logger.stop(); // Drains queued messages and joins the logging worker.
```

Use a separate producer handle for each producer thread. Messages stay in order
within each producer's buffer, but there is no global ordering across producers.
Finish all producer threads before stopping or destroying the logger.

## Build

```sh
cmake -S . -B build -DCHRONICLE_BUILD_EXAMPLES=ON
cmake --build build --parallel 2
```
