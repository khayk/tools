#include <duplicates/StagePrinter.h>
#include <core/utils/Str.h>

#include <array>
#include <format>
#include <string_view>

using namespace std::literals;
using core::str::humanizeBytes;
using core::str::humanizeDuration;

namespace tools::dups {
namespace {

// ANSI escape codes
constexpr auto RESET = "\x1b[0m"sv;
constexpr auto BOLD = "\x1b[1m"sv;
constexpr auto DIM = "\x1b[2m"sv;
constexpr auto GREEN = "\x1b[32m"sv;
constexpr auto CYAN = "\x1b[36m"sv;
constexpr auto HIDE_CURSOR = "\x1b[?25l"sv; // Otherwise it blinks over the spinner
constexpr auto SHOW_CURSOR = "\x1b[?25h"sv;

struct StageNames
{
    std::string_view active;
    std::string_view done;
};

constexpr StageNames stageNames(Stage stage)
{
    switch (stage)
    {
        case Stage::Scan:
            return {.active = "Scanning", .done = "Scanned"};
        case Stage::Prepare:
            return {.active = "Reading sizes", .done = "Read sizes of"};
        case Stage::Screen:
            return {.active = "Comparing starts", .done = "Compared starts of"};
        case Stage::Calculate:
            return {.active = "Hashing", .done = "Hashed"};
    }
    return {.active = "Unknown", .done = "Unknown"};
}

// Moves only when the progress is updated, so it stops if the work is stuck
std::string_view spinner(std::chrono::milliseconds elapsed)
{
    constexpr std::array frames =
        {"⠋"sv, "⠙"sv, "⠹"sv, "⠸"sv, "⠼"sv, "⠴"sv, "⠦"sv, "⠧"sv, "⠇"sv, "⠏"sv};
    return frames.at(static_cast<size_t>(elapsed / 100ms) % frames.size());
}

size_t percentOf(size_t done, size_t total)
{
    // A file may grow after its size was read, hence done can exceed total
    return done >= total ? 100 : done * 100 / total;
}

void printBar(size_t percent, std::ostream& os)
{
    constexpr size_t width = 20;
    const size_t filled = percent * width / 100;

    os << GREEN;
    for (size_t i = 0; i < width; ++i)
    {
        if (i == filled)
        {
            os << RESET << DIM;
        }
        os << "━";
    }
    os << RESET;
}

void printSpeed(const StageInfo& info,
                std::chrono::milliseconds elapsed,
                std::ostream& os)
{
    // Too early to tell the speed
    if (elapsed < 1s)
    {
        return;
    }

    const size_t speed = info.bytes * 1000 / static_cast<size_t>(elapsed.count());
    os << std::format("{}/s  ", humanizeBytes(speed));

    if (speed == 0 || info.bytes >= info.totalBytes)
    {
        return;
    }

    const std::chrono::seconds left((info.totalBytes - info.bytes) / speed);
    if (left > 0s)
    {
        os << std::format("{} left  ", humanizeDuration(left));
    }
}

} // namespace

void printStage(const StageInfo& info,
                std::chrono::milliseconds elapsed,
                std::ostream& os)
{
    os << HIDE_CURSOR << ' ' << CYAN << spinner(elapsed) << RESET << ' '
       << stageNames(info.stage).active << "  ";

    // The total is not known while scanning
    if (info.totalFiles == 0)
    {
        os << DIM << info.files << " files" << RESET;
        return;
    }

    const bool inBytes = info.totalBytes > 0;
    const size_t percent = inBytes ? percentOf(info.bytes, info.totalBytes)
                                   : percentOf(info.files, info.totalFiles);
    printBar(percent, os);
    os << std::format(" {:3}%  ", percent) << DIM;

    if (inBytes)
    {
        os << std::format("{} / {}  ",
                          humanizeBytes(info.bytes),
                          humanizeBytes(info.totalBytes));
        printSpeed(info, elapsed, os);
    }

    os << std::format("{} / {} files", info.files, info.totalFiles) << RESET;
}

void printStageDone(const StageInfo& info,
                    std::chrono::milliseconds elapsed,
                    std::ostream& os)
{
    // Not "✔", terminals draw it as a wide emoji covering the space after it
    os << ' ' << GREEN << "✓" << RESET << ' ' << stageNames(info.stage).done << ' '
       << BOLD;

    if (info.totalBytes > 0)
    {
        os << humanizeBytes(info.bytes) << " in ";
    }

    os << info.files << " files" << RESET << DIM << " in " << humanizeDuration(elapsed)
       << RESET << SHOW_CURSOR;
}

} // namespace tools::dups
