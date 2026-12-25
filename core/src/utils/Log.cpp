
#include <core/utils/File.h>
#include <core/utils/Log.h>

#include <spdlog/sinks/basic_file_sink.h>
#include <spdlog/sinks/ostream_sink.h>
#include <spdlog/sinks/stdout_color_sinks.h>

#include <algorithm>
#include <format>
#include <vector>

namespace core::utl {

fs::path makeLogFilename(std::string_view appName)
{
    const auto now = std::chrono::system_clock::now();
    const auto time = std::chrono::system_clock::to_time_t(now);

    std::tm tm {};
#ifdef _WIN32
    localtime_s(&tm, &time);
#else
    localtime_r(&time, &tm);
#endif

    std::ostringstream oss;
    oss << appName << "_" << std::put_time(&tm, "%Y%m%d_%H%M%S") << ".log";

    return oss.str();
}

void configureLogger(const fs::path& logsDir,
                     const fs::path& logFilename,
                     spdlog::level::level_enum logLevel,
                     ConsoleStream consoleStream,
                     spdlog::level::level_enum consoleLevel)
{
    namespace sinks = spdlog::sinks;
    namespace level = spdlog::level;

    spdlog::sink_ptr consoleSink;
    if (consoleStream == ConsoleStream::Stderr)
    {
        consoleSink = std::make_shared<sinks::stderr_color_sink_mt>();
    }
    else
    {
        consoleSink = std::make_shared<sinks::stdout_color_sink_mt>();
    }
    consoleSink->set_level(consoleLevel);
    consoleSink->set_pattern("%^[%L] %v%$");

    auto fileSink = std::make_shared<sinks::basic_file_sink_mt>(
        file::path2s(logsDir / logFilename));
    fileSink->set_level(logLevel);
    fileSink->set_pattern("[%Y-%m-%d %H:%M:%S.%e][%=5t][%L]  %v"); // [%s:%# | %!]

    auto logger = std::make_shared<spdlog::logger>(
        "multi_sink",
        spdlog::sinks_init_list {consoleSink, fileSink});
    logger->set_level(logLevel);
    spdlog::set_default_logger(logger);
    spdlog::flush_every(std::chrono::seconds(10));
}

void removeOldLogs(const fs::path& logsDir, std::string_view appName, size_t keep)
{
    const auto prefix = std::format("{}_", appName);
    std::vector<fs::path> logs;
    std::error_code ec;

    for (fs::directory_iterator it(logsDir, ec), end; !ec && it != end;
         it.increment(ec))
    {
        const auto& path = it->path();
        if (path.extension() == ".log" &&
            file::path2s(path.filename()).starts_with(prefix))
        {
            logs.push_back(path);
        }
    }

    // The timestamp in the name makes the lexicographic order chronological
    std::ranges::sort(logs, std::ranges::greater {});

    for (size_t i = keep; i < logs.size(); ++i)
    {
        if (!fs::remove(logs[i], ec) && ec)
        {
            spdlog::warn("Unable to remove old log '{}': {}",
                         file::path2s(logs[i]),
                         ec.message());
        }
    }
}

void logBuildInfo(std::string_view version,
                  std::string_view commitSha,
                  std::string_view buildTime,
                  spdlog::level::level_enum level)
{
    spdlog::log(level, "Version:    {}", version);
    spdlog::log(level, "Commit SHA: {}", commitSha);
    spdlog::log(level, "Build time: {}", buildTime);
}

MuteLogger::MuteLogger()
{
    spdlog::set_level(spdlog::level::level_enum::off);
}

MuteLogger::~MuteLogger()
{
    spdlog::set_level(prevLevel_);
}


} // namespace core::utl
