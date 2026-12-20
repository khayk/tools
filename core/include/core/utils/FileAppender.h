#pragma once

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string_view>

namespace fs = std::filesystem;

namespace core::file {

/**
 * @brief Appends to a file that stays open between calls, saving an open+close
 * per append. Appending to another path closes the current file first.
 *
 * Data is flushed once flushInterval has passed since the last flush (zero
 * flushes on every append). The interval is checked on append, so a pending
 * tail waits for the next append, flush() or destruction. Not thread-safe.
 */
class Appender
{
public:
    using Clock = std::chrono::steady_clock;

    explicit Appender(Clock::duration flushInterval = {});

    void append(const fs::path& file, std::string_view data);
    void flush();

private:
    Clock::duration flushInterval_;
    Clock::time_point lastFlush_;
    fs::path path_;
    std::ofstream out_;
};

} // namespace core::file
