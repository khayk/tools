#include <core/utils/FileAppender.h>

#include <format>
#include <stdexcept>

namespace core::file {

Appender::Appender(Clock::duration flushInterval)
    : flushInterval_(flushInterval)
    , lastFlush_(Clock::now())
{
}

void Appender::append(const fs::path& file, std::string_view data)
{
    if (file != path_)
    {
        // Assigning closes (and flushes) the previous file
        out_ = std::ofstream(file, std::ios::app | std::ios::binary);
        path_ = file;
    }

    out_.write(data.data(), static_cast<std::streamsize>(data.size()));

    if (Clock::now() - lastFlush_ >= flushInterval_)
    {
        flush();
    }

    if (!out_)
    {
        path_.clear(); // reopen on the next append
        throw std::runtime_error(
            std::format("Unable to append to: {}", file.string()));
    }
}

void Appender::flush()
{
    out_.flush();
    lastFlush_ = Clock::now();
}

} // namespace core::file
