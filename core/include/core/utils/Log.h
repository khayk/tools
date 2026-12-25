#pragma once

#include <spdlog/sinks/sink.h>
#include <spdlog/spdlog.h>

#include <cstddef>
#include <filesystem>
#include <string_view>
#include <vector>

namespace fs = std::filesystem;

namespace core::utl {

fs::path makeLogFilename(std::string_view appName);

// Places a log can go to, in the format common to all the tools
spdlog::sink_ptr makeStdoutSink();
spdlog::sink_ptr makeStderrSink(); // keeps stdout free for the program's output
spdlog::sink_ptr makeFileSink(const fs::path& file);

// Makes a logger writing to the given sinks the default one. A sink can have its own
// level, to get less than the others.
void configureLogger(const std::vector<spdlog::sink_ptr>& sinks,
                     spdlog::level::level_enum level = spdlog::level::trace);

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