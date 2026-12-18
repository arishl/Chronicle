#pragma once

#include <cstdint>
#include <string>

class LogLevel {
public:
    using LevelID = uint32_t;
    using LevelType = uint32_t;
    using LevelName = std::string;
    LogLevel() = default;
    explicit LogLevel(LevelType aValue, const LevelName& aName);
    static void register_level(LevelType aValue, const LevelName& aName);
    static const char* to_string(LogLevel aValue);
    static const char* color_of(LogLevel aValue);

    static LogLevel TRACE;
    static LogLevel DEBUG;
    static LogLevel INFO;
    static LogLevel WARN;
    static LogLevel ERROR;

private:
    LevelType mValue;
};
