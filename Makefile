CXX ?= c++
AR ?= ar
CXXFLAGS ?= -O2 -Wall -Wextra -Wpedantic
BUILD_DIR ?= build/make
PREFIX ?= /usr/local

LIB_SOURCES := src/AsyncLogger/AsyncLogger.cpp \
               src/AsyncLogger/LogLevel.cpp \
               src/AsyncLogger/LogMessage.cpp
DEMO_SOURCES := Examples/demo.cpp benchmarks/AsyncBenchmarker.cpp
LIB_OBJECTS := $(LIB_SOURCES:%.cpp=$(BUILD_DIR)/%.o)
DEMO_OBJECTS := $(DEMO_SOURCES:%.cpp=$(BUILD_DIR)/%.o)
OBJECTS := $(LIB_OBJECTS) $(DEMO_OBJECTS)
DEPS := $(OBJECTS:.o=.d)
LIBRARY := $(BUILD_DIR)/libchronicle.a
DEMO := $(BUILD_DIR)/ChronicleDemo

.PHONY: all library demo clean install

all: library demo

library: $(LIBRARY)

demo: $(DEMO)

$(LIBRARY): $(LIB_OBJECTS)
	$(AR) rcs "$@" $(LIB_OBJECTS)

$(DEMO): $(DEMO_OBJECTS) $(LIBRARY)
	$(CXX) $(CXXFLAGS) -std=c++23 -pthread $(LDFLAGS) -o "$@" $(DEMO_OBJECTS) $(LIBRARY) $(LDLIBS)

$(BUILD_DIR)/%.o: %.cpp Makefile
	mkdir -p "$(@D)"
	$(CXX) $(CPPFLAGS) -Iinclude $(CXXFLAGS) -std=c++23 -pthread -MMD -MP -c "$<" -o "$@"

install: all
	install -d "$(DESTDIR)$(PREFIX)/lib" "$(DESTDIR)$(PREFIX)/bin" \
		"$(DESTDIR)$(PREFIX)/include/AsyncLogger" "$(DESTDIR)$(PREFIX)/include/RingBuffer"
	install -m 644 "$(LIBRARY)" "$(DESTDIR)$(PREFIX)/lib/"
	install -m 755 "$(DEMO)" "$(DESTDIR)$(PREFIX)/bin/"
	install -m 644 include/AsyncLogger/*.hpp "$(DESTDIR)$(PREFIX)/include/AsyncLogger/"
	install -m 644 include/RingBuffer/*.hpp "$(DESTDIR)$(PREFIX)/include/RingBuffer/"

# Remove only files produced by this Makefile, not other build artifacts.
clean:
	rm -f $(OBJECTS) $(DEPS) "$(LIBRARY)" "$(DEMO)"

-include $(DEPS)
