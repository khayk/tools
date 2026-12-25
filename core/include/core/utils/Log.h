#pragma once

#include <spdlog/spdlog.h>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string_view>

namespace fs = std::filesystem;

namespace core::utl {

fs::path makeLogFilename(std::string_view appName);

enum class ConsoleStream : uint8_t
{
    Stdout,
    Stderr, // keeps stdout free for the program's output
};

// consoleLevel can only make the console quieter than logLevel, which covers both
// the console and the file.
void configureLogger(const fs::path& logsDir,
                     const fs::path& logFilename,
                     spdlog::level::level_enum logLevel = spdlog::level::trace,
                     ConsoleStream consoleStream = ConsoleStream::Stdout,
                     spdlog::level::level_enum consoleLevel = spdlog::level::trace);

// Deletes all but the newest `keep` files of appName, as named by makeLogFilename.
void removeOldLogs(const fs::path& logsDir, std::string_view appName, size_t keep);

void logBuildInfo(std::string_view version,
                  std::string_view commitSha,
                  std::string_view buildTime,
                  spdlog::level::level_enum level = spdlog::level::info);

class MuteLogger
{
    spdlog::level::level_enum prevLevel_ {spdlog::get_level()};

public:
    MuteLogger();
    ~MuteLogger();
};


} // namespace core::utl