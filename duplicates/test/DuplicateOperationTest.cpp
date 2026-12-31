#include <gtest/gtest.h>

#include <duplicates/DuplicateOperation.h>
#include <duplicates/DuplicateDetector.h>
#include <duplicates/Config.h>
#include <duplicates/Progress.h>
#include <core/utils/File.h>
#include <core/utils/LogCapture.h>
#include <filesystem>
#include <sstream>
#include <string>
#include <vector>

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
    file::TempDir tmp {"dups"};
    fs::path scanDir {tmp.path() / "scan"};
    Config cfg {tmp.path() / "data", tmp.path() / "cache"};
    Progress progress {nullptr};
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

TEST_F(DuplicateOperationTest, ScanDirectoriesSkipsTheTrash)
{
    const auto trash = scanDir / ".Trashes" / "501";

    for (const auto& dir : {trash,
                            scanDir / ".Trash",
                            scanDir / ".Trash-1000" / "files",
                            scanDir / "$RECYCLE.BIN",
                            scanDir / ".local" / "share" / "Trash",
                            scanDir / "Trash"}) // just a directory of the user
    {
        fs::create_directories(dir);
        file::write(dir / "file.txt", "hello");
    }

    DuplicateDetector detector;
    cfg.addScanDir(scanDir);
    scanDirectories(cfg, detector, progress);
    EXPECT_EQ(detector.numFiles(), 1);

    // Unless the user asks to scan it
    DuplicateDetector inTrash;
    cfg.setScanDirs({trash});
    scanDirectories(cfg, inTrash, progress);
    EXPECT_EQ(inTrash.numFiles(), 1);
}

TEST_F(DuplicateOperationTest, ScanDirectoriesSkipsFilesOfPrograms)
{
    const auto library = scanDir / "Photos.photoslibrary";
    for (const auto& file : {scanDir / ".git" / "config",
                             scanDir / "node_modules" / "lib" / "index.js",
                             scanDir / "Tool.app" / "tool",
                             library / "a.jpg",
                             scanDir / "photos" / ".DS_Store",
                             // Only similar names
                             scanDir / ".gitignore",
                             scanDir / "my.github" / "a.txt",
                             scanDir / "node_modules.txt",
                             scanDir / "app" / "a.txt"})
    {
        fs::create_directories(file.parent_path());
        file::write(file, "hello");
    }

    DuplicateDetector detector;
    cfg.addScanDir(scanDir);
    scanDirectories(cfg, detector, progress);
    EXPECT_EQ(detector.numFiles(), 4);

    // It is scanned when it is asked for
    DuplicateDetector libraryDetector;
    cfg.setScanDirs({library});
    scanDirectories(cfg, libraryDetector, progress);
    EXPECT_EQ(libraryDetector.numFiles(), 1);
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

    std::vector<std::string> lines;
    std::istringstream iss(oss.str());
    for (std::string line; std::getline(iss, line);)
    {
        lines.push_back(line);
    }

    ASSERT_EQ(lines.size(), 4U);
    EXPECT_TRUE(lines[0].contains("Scanned"));
    EXPECT_TRUE(lines[1].contains("Read sizes"));
    EXPECT_TRUE(lines[2].contains("Compared starts"));
    EXPECT_TRUE(lines[3].contains("Hashed"));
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

} // namespace tools::dups
