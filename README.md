# Chronicle

Chronicle is a C++23 library for log messages.
One background thread writes messages to a file.

## Build

Use GNU Make and a C++23 compiler.
The system must support POSIX and lock-free 16-byte atomic operations.

```sh
make -j2
```

Output files:
- `build/make/libchronicle.a`: library
- `build/make/ChronicleDemo`: performance benchmark

Use `make library` to build only the library.
Use `make clean` to remove build output from Make.

## Use

```cpp
#include "AsyncLogger/AsyncLogger.hpp"

AsyncLogger logger("application.log");
auto producer = logger.register_producer();

if (!producer.log(LogLevel::INFO, "Ready", 1)) {
    // The message was not accepted.
}

logger.stop();
```

Link your application:

```sh
c++ -std=c++23 -pthread -Iinclude application.cpp build/make/libchronicle.a -o application
```

## Limits

- Use each producer handle from one thread at a time.
- Complete all producer calls before you stop or destroy the logger.
- Set custom log levels before concurrent use.
- All producers share 1,024 message slots.
- `log()` returns `false` if the queue is full or the logger has stopped.
- Message text is limited to 255 characters.
- A successful `log()` call does not confirm a successful file write.
