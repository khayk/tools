#include <gtest/gtest.h>

#include <duplicates/DuplicateOperation.h>
#include <duplicates/DuplicateDetector.h>
#include <duplicates/Config.h>
#include <duplicates/Progress.h>
#include <core/utils/File.h>
#include <core/utils/LogCapture.h>
#include <filesystem>

using namespace core;

namespace tools::dups {

namespace {

void writeFiles(const fs::path& dir)
{
    file::write(dir / "a.txt", "hello");
    file::write(dir / "b.txt", "hello");
    file::write(dir / "c.txt", "world");
    file::write(dir / "d.txt", "world");
    file::write(dir / "e.txt", "unique");
}

} // namespace

class DuplicateOperationTest : public ::testing::Test
{
    void SetUp() override
    {
        fs::create_directories(cfg.dataDir());
        fs::create_directories(cfg.cacheDir());
        fs::create_directories(scanDir);
        applyDefaults(cfg);
    }

protected:
    utl::LogCaptureSt log;
    file::TempDir tmp{"dups"};
    fs::path scanDir{tmp.path() / "scan"};
    Config cfg{tmp.path() / "data", tmp.path() / "cache"};
    Progress progress{nullptr};
};

TEST_F(DuplicateOperationTest, ScanDirectoriesAddsFiles)
{
    DuplicateDetector detector;

    writeFiles(scanDir);
    cfg.addScanDir(scanDir);

    scanDirectories(cfg, detector, progress);

    EXPECT_EQ(detector.numFiles(), 5);
    EXPECT_TRUE(log.contains("Discovered files: 5"));
}

TEST_F(DuplicateOperationTest, DetectDuplicatesSkipsWhenConfigured)
{
    DuplicateDetector detector;

    cfg.setSkipDetection(true);
    cfg.addScanDir(scanDir);

    writeFiles(scanDir);
    detectDuplicates(cfg, detector, progress);

    EXPECT_EQ(detector.numGroups(), 0);
    EXPECT_TRUE(log.contains("Skip duplicate detection"));
}

TEST_F(DuplicateOperationTest, DetectDuplicatesFindsDuplicateGroups)
{
    DuplicateDetector detector;
    std::ostringstream oss;
    Progress prg(&oss, std::chrono::milliseconds(0));

    cfg.addScanDir(scanDir);
    writeFiles(scanDir);

    scanDirectories(cfg, detector, prg);
    detectDuplicates(cfg, detector, prg);

    EXPECT_EQ(detector.numGroups(), 2);
    EXPECT_FALSE(oss.str().empty());
}

TEST_F(DuplicateOperationTest, EachStageLeavesItsFinalStateOnOwnLine)
{
    DuplicateDetector detector;
    std::ostringstream oss;
    Progress prg(&oss, std::chrono::hours(1));

    cfg.addScanDir(scanDir);
    writeFiles(scanDir);

    scanDirectories(cfg, detector, prg);
    detectDuplicates(cfg, detector, prg);

    EXPECT_EQ(oss.str(),
              "Scanning: 5 files\x1b[K\n"
              "Reading sizes: 5 / 5 files (100%)\x1b[K\n"
              "Comparing file starts: 4 / 4 files (100%)\x1b[K\n"
              "Hashing: 20.00 B / 20.00 B (100%), 4 / 4 files\x1b[K\n");
}

TEST_F(DuplicateOperationTest, OutputFilesSkipsWhenPathEmpty)
{
    DuplicateDetector detector;

    outputFiles({}, detector);

    EXPECT_TRUE(log.contains("Skip dumping"));
}

TEST_F(DuplicateOperationTest, OutputFilesWritesScannedPaths)
{
    DuplicateDetector detector;

    cfg.addScanDir(scanDir);
    writeFiles(scanDir);

    scanDirectories(cfg, detector, progress);
    outputFiles(cfg.allFilesPath(), detector);

    const auto& out = cfg.allFilesPath();
    EXPECT_TRUE(fs::exists(out));
    EXPECT_GT(fs::file_size(out), 0);
}

TEST_F(DuplicateOperationTest, ReportDuplicatesWritesGroupEntries)
{
    DuplicateDetector detector;

    cfg.addScanDir(scanDir);

    writeFiles(scanDir);
    scanDirectories(cfg, detector, progress);
    detectDuplicates(cfg, detector, progress);

    const auto& out = cfg.allFilesPath();
    reportDuplicates(out, detector);

    EXPECT_TRUE(fs::exists(out));
    EXPECT_GT(fs::file_size(out), 0);
}

TEST(PrintStageTest, ShowsWhatIsDoneAndLeft)
{
    using namespace std::literals;

    const auto print = [](const StageInfo& info, std::chrono::milliseconds elapsed) {
        std::ostringstream oss;
        printStage(info, elapsed, oss);
        return oss.str();
    };
    constexpr size_t mb = 1024UL * 1024;

    EXPECT_EQ(print({.stage = Stage::Prepare, .files = 1, .totalFiles = 4}, 5s),
              "Reading sizes: 1 / 4 files (25%)");
    EXPECT_EQ(print({.stage = Stage::Screen, .files = 4, .totalFiles = 4}, 5s),
              "Comparing file starts: 4 / 4 files (100%)");

    StageInfo info {.stage = Stage::Calculate,
                    .files = 3,
                    .totalFiles = 8,
                    .bytes = 100 * mb,
                    .totalBytes = 400 * mb};
    const std::string done = "Hashing: 100.00 Mb / 400.00 Mb (25%), 3 / 8 files";

    // The speed is not known in the beginning
    EXPECT_EQ(print(info, 999ms), done);
    EXPECT_EQ(print(info, 2s), done + ", 50.00 Mb/s, 6s left");

    // Nothing is read yet
    info.bytes = 0;
    EXPECT_EQ(print(info, 2s),
              "Hashing: 0.00 B / 400.00 Mb (0%), 3 / 8 files, 0.00 B/s");

    // A file has grown in the meantime
    info.bytes = 500 * mb;
    EXPECT_EQ(print(info, 2s),
              "Hashing: 500.00 Mb / 400.00 Mb (100%), 3 / 8 files, 250.00 Mb/s");
}

} // namespace tools::dups
