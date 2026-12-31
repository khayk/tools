#include <gtest/gtest.h>

#include <duplicates/Config.h>
#include <core/utils/Trash.h>

#include <core/utils/File.h>
#include <core/utils/Log.h>
#include <core/utils/LogCapture.h>

#include <algorithm>
#include <chrono>
#include <stdexcept>
#include <thread>

namespace tools::dups {

const auto NORM_PATH = fs::absolute(".").lexically_normal();

// ─── construction ─────────────────────────────────────────────────────────────

TEST(ConfigTest, ConstructorAppendsDuplicatesSubdir)
{
    Config cfg("data", "cache");

    EXPECT_EQ(cfg.dataDir(), NORM_PATH / "data/duplicates");
    EXPECT_EQ(cfg.cacheDir(), NORM_PATH / "cache/duplicates");
    EXPECT_EQ(cfg.runsDir(),
              core::file::isTrashSupported() ? cfg.dataDir() / "runs"
                                             : cfg.cacheDir());
    EXPECT_EQ(cfg.logDir(), NORM_PATH / "data/duplicates/logs");
}

TEST(ConfigTest, InitialStateHasEmptyCollectionsAndZeroSizes)
{
    Config cfg("/data", "/cache");
    EXPECT_TRUE(cfg.scanDirs().empty());
    EXPECT_TRUE(cfg.dirsToKeepFrom().empty());
    EXPECT_TRUE(cfg.dirsToDeleteFrom().empty());
    EXPECT_TRUE(cfg.exclusionPatterns().empty());
    EXPECT_EQ(cfg.minFileSizeBytes(), 0U);
    EXPECT_EQ(cfg.maxFileSizeBytes(), 0U);
    EXPECT_FALSE(cfg.skipDetection());
    EXPECT_FALSE(cfg.dryRun());
}

// ─── scan dirs ───────────────────────────────────────────────────────────────

TEST(ConfigTest, AddScanDirNormalizesPath)
{
    Config cfg("data", "cache");
    cfg.addScanDir("tmp/foo/../bar");

    ASSERT_EQ(cfg.scanDirs().size(), 1U);
    EXPECT_EQ(cfg.scanDirs().front(), NORM_PATH / "tmp/bar");
}

TEST(ConfigTest, SetScanDirsReplacesExisting)
{
    Config cfg("/data", "/cache");
    cfg.addScanDir("/a");
    cfg.setScanDirs({"/b", "/c"});
    EXPECT_EQ(cfg.scanDirs().size(), 2U);
}

// ─── keep / delete dirs ───────────────────────────────────────────────────────

TEST(ConfigTest, AddDirToKeepFrom)
{
    Config cfg("/data", "/cache");
    cfg.addDirToKeepFrom("keep/this");

    ASSERT_EQ(cfg.dirsToKeepFrom().size(), 1U);
    EXPECT_EQ(cfg.dirsToKeepFrom().front(), NORM_PATH / "keep/this");
}

TEST(ConfigTest, AddDirToDeleteFrom)
{
    Config cfg("/data", "/cache");
    cfg.addDirToDeleteFrom("delete/this");
    ASSERT_EQ(cfg.dirsToDeleteFrom().size(), 1U);
    EXPECT_EQ(cfg.dirsToDeleteFrom().front(), NORM_PATH / "delete/this");
}

TEST(ConfigTest, SetDirsToKeepFromReplacesExisting)
{
    Config cfg("/data", "/cache");
    cfg.addDirToKeepFrom("/old");
    cfg.setDirsToKeepFrom({"/new1", "/new2"});
    EXPECT_EQ(cfg.dirsToKeepFrom().size(), 2U);
}

// ─── exclusion patterns ───────────────────────────────────────────────────────

TEST(ConfigTest, AddExclusionPatternIncreasesCount)
{
    Config cfg("/data", "/cache");
    cfg.addExclusionPattern(".*\\.tmp");
    cfg.addExclusionPattern(".*\\.log");
    EXPECT_EQ(cfg.exclusionPatterns().size(), 2U);
}

TEST(ConfigTest, SetExclusionPatternsReplacesExisting)
{
    Config cfg("/data", "/cache");
    cfg.addExclusionPattern(".*\\.tmp");
    cfg.setExclusionPatterns({".*\\.bak"});
    EXPECT_EQ(cfg.exclusionPatterns().size(), 1U);
}

// ─── auxiliary file paths ─────────────────────────────────────────────────────

TEST(ConfigTest, RelativeFilePathPrefixedWithDataDir)
{
    Config cfg("/data", "/cache");
    cfg.setAllFilesPath("all.txt");
    EXPECT_EQ(cfg.allFilesPath(), cfg.dataDir() / "all.txt");
}

TEST(ConfigTest, AbsoluteFilePathKeptAsIs)
{
    Config cfg("/data", "/cache");

#ifdef _WIN32
    cfg.setAllFilesPath("M:/absolute/all.txt");
    EXPECT_EQ(cfg.allFilesPath(), fs::path("M:/absolute/all.txt"));
#else
    cfg.setAllFilesPath("/absolute/all.txt");
    EXPECT_EQ(cfg.allFilesPath(), fs::path("/absolute/all.txt"));
#endif
}

TEST(ConfigTest, EmptyFilePathRemainsEmpty)
{
    Config cfg("/data", "/cache");
    cfg.setAllFilesPath("");
    EXPECT_TRUE(cfg.allFilesPath().empty());
}

// ─── scalars ─────────────────────────────────────────────────────────────────

TEST(ConfigTest, FileSizeBounds)
{
    Config cfg("/data", "/cache");
    cfg.setMinFileSizeBytes(512);
    cfg.setMaxFileSizeBytes(1024UL * 1024);
    EXPECT_EQ(cfg.minFileSizeBytes(), 512U);
    EXPECT_EQ(cfg.maxFileSizeBytes(), 1024UL * 1024);
}

TEST(ConfigTest, UpdateFrequency)
{
    Config cfg("/data", "/cache");
    cfg.setUpdateFrequency(std::chrono::milliseconds(250));
    EXPECT_EQ(cfg.updateFrequency(), std::chrono::milliseconds(250));
}

TEST(ConfigTest, ThreadsAreLimitedByCpus)
{
    Config cfg("/data", "/cache");
    const auto cpus = std::max(1U, std::thread::hardware_concurrency());

    cfg.setThreads(cpus);
    EXPECT_EQ(cfg.threads(), cpus);

    EXPECT_THROW(cfg.setThreads(cpus + 1), std::invalid_argument);
    EXPECT_EQ(cfg.threads(), cpus);

    cfg.setThreads(0);
    EXPECT_EQ(cfg.threads(), 0U);
}

TEST(ConfigTest, SkipDetectionAndDryRun)
{
    Config cfg("/data", "/cache");
    cfg.setSkipDetection(true);
    cfg.setDryRun(false);
    EXPECT_TRUE(cfg.skipDetection());
    EXPECT_FALSE(cfg.dryRun());
}

// ─── applyDefaults ────────────────────────────────────────────────────────────

TEST(ConfigTest, ApplyDefaultsSetsExpectedValues)
{
    Config cfg("/data", "/cache");
    applyDefaults(cfg);
    EXPECT_EQ(cfg.minFileSizeBytes(), 1U);
    EXPECT_EQ(cfg.maxFileSizeBytes(), 10ULL * 1024 * 1024 * 1024);
    EXPECT_EQ(cfg.updateFrequency(), std::chrono::milliseconds(100));
    EXPECT_FALSE(cfg.allFilesPath().empty());
    EXPECT_FALSE(cfg.dupFilesPath().empty());
    EXPECT_TRUE(cfg.presetPath().empty());
    EXPECT_FALSE(cfg.dryRun());
    EXPECT_FALSE(cfg.removeEmptyDirs());
    EXPECT_FALSE(cfg.rulesOnly());
}

// ─── missing path setters / getters ──────────────────────────────────────────

TEST(ConfigTest, SetDirsToDeleteFromReplacesExisting)
{
    Config cfg("/data", "/cache");
    cfg.addDirToDeleteFrom("/old");
    cfg.setDirsToDeleteFrom({"/new1", "/new2"});
    EXPECT_EQ(cfg.dirsToDeleteFrom().size(), 2U);
}

TEST(ConfigTest, PresetPath)
{
    Config cfg("/data", "/cache");
    EXPECT_TRUE(cfg.presetPath().empty());

    cfg.setPresetPath("presets/photos.toml");
    EXPECT_EQ(cfg.presetPath(), NORM_PATH / "presets/photos.toml");
}

TEST(ConfigTest, AddedTwiceIsKeptOnce)
{
    Config cfg("/data", "/cache");
    for (int i = 0; i < 2; ++i)
    {
        cfg.addScanDir("/a");
        cfg.addDirToKeepFrom("/b/../b");
        cfg.addDirToDeleteFrom("/c");
        cfg.addExclusionPattern("\\.log$");
    }

    EXPECT_EQ(cfg.scanDirs().size(), 1U);
    EXPECT_EQ(cfg.dirsToKeepFrom().size(), 1U);
    EXPECT_EQ(cfg.dirsToDeleteFrom().size(), 1U);
    EXPECT_EQ(cfg.exclusionPatterns().size(), 1U);
}

TEST(ConfigTest, SetLogDir)
{
    Config cfg("/data", "/cache");
    cfg.setLogDir("/custom/logs");
    EXPECT_EQ(cfg.logDir(), fs::path("/custom/logs"));
}

TEST(ConfigTest, LogFilenameSetAndGet)
{
    Config cfg("/data", "/cache");
    cfg.setLogFilename("app.log");
    EXPECT_EQ(cfg.logFilename(), fs::path("app.log"));
}

// ─── validateDirs ────────────────────────────────────────────────────────────

TEST(ConfigTest, ValidateDirsAcceptsExistingDirs)
{
    core::file::TempDir tmp("cfg-dirs-test");
    Config cfg("/data", "/cache");
    EXPECT_NO_THROW(validateDirs(cfg));

    cfg.addScanDir(tmp.path());
    cfg.addDirToKeepFrom(tmp.path());
    cfg.addDirToDeleteFrom(tmp.path());
    EXPECT_NO_THROW(validateDirs(cfg));
}

TEST(ConfigTest, ValidateDirsRejectsMissingScanDirs)
{
    core::file::TempDir tmp("cfg-dirs-test");
    const auto missing = tmp.path() / "missing";
    const auto file = tmp.path() / "file.txt";
    core::file::write(file, "text");

    Config scan("/data", "/cache");
    scan.setScanDirs({tmp.path(), missing});
    EXPECT_THROW(validateDirs(scan), std::runtime_error);

    scan.setScanDirs({file});
    EXPECT_THROW(validateDirs(scan), std::runtime_error);
}

TEST(ConfigTest, ValidateDirsWarnsAboutMissingRules)
{
    core::file::TempDir tmp("cfg-dirs-test");
    Config cfg("/data", "/cache");
    cfg.addDirToKeepFrom(tmp.path() / "unplugged");
    cfg.addDirToDeleteFrom(tmp.path() / "removed");

    core::utl::LogCaptureSt capture;
    EXPECT_NO_THROW(validateDirs(cfg));
    EXPECT_TRUE(capture.contains("unplugged", spdlog::level::warn));
    EXPECT_TRUE(capture.contains("removed", spdlog::level::warn));
}

// ─── logConfig ───────────────────────────────────────────────────────────────

TEST(ConfigTest, LogConfigEmitsExpectedFields)
{
    Config cfg("/data", "/cache");
    cfg.setMinFileSizeBytes(512);
    cfg.setMaxFileSizeBytes(2048);
    cfg.setDryRun(false);
    cfg.setDirsToKeepFrom({"keep/dir1", "keep/dir2"});

    core::utl::LogCaptureSt capture;
    logConfig(cfg);

    EXPECT_TRUE(capture.contains("Min file size bytes"));
    EXPECT_TRUE(capture.contains("512"));
    EXPECT_TRUE(capture.contains("Max file size bytes"));
    EXPECT_TRUE(capture.contains("2048"));
    EXPECT_TRUE(capture.contains("Dry run"));
    EXPECT_TRUE(capture.contains("Cache directory"));
    EXPECT_TRUE(capture.contains("Scan directories"));
    EXPECT_TRUE(capture.contains("dir1"));
    EXPECT_TRUE(capture.contains("dir2"));

    // A preset hides these from the command, so they are always shown
    EXPECT_FALSE(capture.contains("Scan directories", spdlog::level::info));
    cfg.setPresetPath("photos.toml");
    logConfig(cfg);
    EXPECT_TRUE(capture.contains("Scan directories", spdlog::level::info));
}

} // namespace tools::dups
