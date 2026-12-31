#include <gtest/gtest.h>

#include <duplicates/Ansi.h>
#include <duplicates/StagePrinter.h>

#include <format>
#include <regex>
#include <sstream>
#include <string>

using namespace std::literals;

namespace tools::dups {
namespace {

constexpr size_t MB = 1024UL * 1024;

using Printer = decltype(printStage);

std::string print(Printer& printer,
                  const StageInfo& info,
                  std::chrono::milliseconds elapsed)
{
    std::ostringstream oss;
    printer(info, elapsed, oss);

    // The escape codes are not interesting here
    return std::regex_replace(oss.str(), std::regex("\x1b\\[[?0-9]*[a-z]"), "");
}

StageInfo hashing()
{
    return {.stage = Stage::Calculate,
            .files = 3,
            .totalFiles = 8,
            .bytes = 100 * MB,
            .totalBytes = 400 * MB};
}

} // namespace

TEST(StagePrinterTest, ScanningHasNoTotal)
{
    const StageInfo info {.stage = Stage::Scan, .files = 7};

    EXPECT_EQ(print(printStage, info, 0ms), "⠋ Scanning  7 files");
    EXPECT_EQ(print(printStageDone, info, 120ms), "✓ Scanned 7 files in 120ms");
}

TEST(StagePrinterTest, FilesAreCounted)
{
    StageInfo info {.stage = Stage::Prepare, .files = 1, .totalFiles = 4};
    EXPECT_EQ(print(printStage, info, 100ms),
              "⠙ Reading sizes  ━━━━━━━━━━━━━━━━━━━━  25%  1 / 4 files");

    info.files = 4;
    EXPECT_EQ(print(printStageDone, info, 1s), "✓ Read sizes of 4 files in 1s");

    info.stage = Stage::Screen;
    EXPECT_EQ(print(printStageDone, info, 1s), "✓ Compared starts of 4 files in 1s");
}

TEST(StagePrinterTest, HashingShowsSpeedAndTimeLeft)
{
    const auto info = hashing();
    const auto start =
        "⠋ Hashing  ━━━━━━━━━━━━━━━━━━━━  25%  100.00 Mb / 400.00 Mb  "s;

    EXPECT_EQ(print(printStage, info, 2s), start + "50.00 Mb/s  6s left  3 / 8 files");

    // The speed is not known in the beginning
    EXPECT_EQ(print(printStage, info, 50ms), start + "3 / 8 files");

    EXPECT_EQ(print(printStageDone, info, 2s), "✓ Hashed 100.00 Mb in 3 files in 2s");
}

TEST(StagePrinterTest, HashingWithoutProgress)
{
    auto info = hashing();
    info.bytes = 0;

    EXPECT_EQ(print(printStage, info, 2s),
              "⠋ Hashing  ━━━━━━━━━━━━━━━━━━━━   0%  0.00 B / 400.00 Mb  0.00 B/s  "
              "3 / 8 files");
}

TEST(StagePrinterTest, FileGrowsWhileHashing)
{
    auto info = hashing();
    info.bytes = 500 * MB;

    EXPECT_EQ(print(printStage, info, 2s),
              "⠋ Hashing  ━━━━━━━━━━━━━━━━━━━━ 100%  500.00 Mb / 400.00 Mb  "
              "250.00 Mb/s  3 / 8 files");
}

TEST(StagePrinterTest, BarIsColoredUpToThePercent)
{
    std::ostringstream oss;
    printStage({.stage = Stage::Prepare, .files = 1, .totalFiles = 10}, 0ms, oss);

    // Two cells of 20 are filled
    EXPECT_TRUE(oss.str().contains(
        std::format("{}━━{}{}━", ansi::GREEN, ansi::RESET, ansi::DIM)));
}

} // namespace tools::dups
