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

## How the ring makes progress

Each slot holds a 64-bit generation/state stamp and a payload address.
A producer prepares a complete message in private storage. One lock-free
16-byte compare-and-exchange publishes the message and marks the slot
ready. The producer takes the old empty payload for its next call.

- Before publication a stalled writer owns no position in the FIFO.
- After publication another writer or the reader can advance the tail.
  A failed strong CAS means another operation changed shared state.
- The single reader acquires the ready slot, copies the value and releases
  the slot for its next lap. The next successful producer acquires that
  release before reusing the old payload. A stale writer never reads the
  contents behind an address it failed to claim.

For example, a two-slot ring uses tickets 0, 1, 2, 3 in order. Tickets 0
and 2 both use slot 0. Its stamp starts at 0 (empty for ticket 0), becomes
1 (ready for ticket 0), then 4 (empty for ticket 2) when the reader recycles
it. A producer still expecting stamp 0 cannot overwrite the next lap.

As with finite version counters, an operation must not span a full cycle
of 2^63 publications. The ring requires a 64-bit target and always-lock-free
64-bit and 16-byte atomics. Unsupported builds fail at compile time.

The progress guarantee applies to ring push/pop with preallocated scratch
and nonblocking payload assignment, including Producer::log(const LogMessage&).
An individual producer can lose repeated CAS races. Registration, thread-local
initialization, shutdown and disk I/O are outside the guarantee. Acceptance
does not guarantee disk persistence.

For direct RingBuffer use, pass each producer its own Scratch to avoid
first-use allocation. Never share a scratch object across simultaneous or
recursive calls. A failed push can leave an rvalue moved from.
Use an lvalue if the caller intends to retry. Only one thread may pop.

## Build and test

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

Tests pause producers before and after publication, exercise producer and
consumer helping, check repeated wraparound at capacity one, verify payloads
and FIFO per writer under contention, and check the drained log on disk.
