#include "AsyncLogger/LogLevel.hpp"
#include <array>
#include <random>
#include <unordered_map>

struct LevelInfo {
    std::string mName;
    std::string mColor;
};

static std::unordered_map<LogLevel::LevelID, LevelInfo> sRegistry = {
    {0, {"[TRACE]", "\033[37m"}},
    {1, {"[DEBUG]", "\033[36m"}},
    {2, {"[INFO]", "\033[32m"}},
    {3, {"[WARN]", "\033[33m"}},
    {4, {"[ERROR]", "\033[31m"}}
};

const char* random_color() {
    static constexpr std::array<const char*, 6> cColors = {
        "\033[35m", "\033[36m", "\033[37m",
        "\033[91m", "\033[92m", "\033[94m"
    };
    static std::mt19937 cGenerator{std::random_device{}()};
    std::uniform_int_distribution<size_t> cDistribution{0, cColors.size() - 1};
    return cColors[cDistribution(cGenerator)];
}

LogLevel::LogLevel(const LevelType aValue, const LevelName& aName)
    : mValue(aValue) {
    register_level(aValue, aName);
}

void LogLevel::register_level(const LevelType aValue, const LevelName& aName) {
    if (const auto it = sRegistry.find(aValue); it != sRegistry.end())
        it->second.mName = aName;
    else
        sRegistry[aValue] = {aName, random_color()};
}

const char* LogLevel::to_string(const LogLevel aValue) {
    if (const auto it = sRegistry.find(aValue.mValue); it != sRegistry.end())
        return it->second.mName.c_str();
    return "[UNDEFINED]";
}

const char* LogLevel::color_of(const LogLevel aValue) {
    if (const auto it = sRegistry.find(aValue.mValue); it != sRegistry.end())
        return it->second.mColor.c_str();
    return "";
}

LogLevel LogLevel::TRACE{0, "[TRACE]"};
LogLevel LogLevel::DEBUG{1, "[DEBUG]"};
LogLevel LogLevel::INFO{2, "[INFO]"};
LogLevel LogLevel::WARN{3, "[WARN]"};
LogLevel LogLevel::ERROR{4, "[ERROR]"};
