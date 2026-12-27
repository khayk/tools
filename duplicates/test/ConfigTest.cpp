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
    EXPECT_EQ(cfg.maxFileSizeBytes(), 10UL * 1024 * 1024 * 1024);
    EXPECT_EQ(cfg.updateFrequency(), std::chrono::milliseconds(100));
    EXPECT_FALSE(cfg.allFilesPath().empty());
    EXPECT_FALSE(cfg.dupFilesPath().empty());
    EXPECT_FALSE(cfg.ignFilesPath().empty());
    EXPECT_FALSE(cfg.dryRun());
}

// ─── missing path setters / getters ──────────────────────────────────────────

TEST(ConfigTest, SetDirsToDeleteFromReplacesExisting)
{
    Config cfg("/data", "/cache");
    cfg.addDirToDeleteFrom("/old");
    cfg.setDirsToDeleteFrom({"/new1", "/new2"});
    EXPECT_EQ(cfg.dirsToDeleteFrom().size(), 2U);
}

TEST(ConfigTest, KeepFilesPath)
{
    Config cfg("/data", "/cache");
    cfg.setKeepFilesPath("keep.txt");
    EXPECT_EQ(cfg.keepFilesPath(), cfg.dataDir() / "keep.txt");
}

TEST(ConfigTest, DelFilesPath)
{
    Config cfg("/data", "/cache");
    cfg.setDelFilesPath("delete.txt");
    EXPECT_EQ(cfg.delFilesPath(), cfg.dataDir() / "delete.txt");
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

// ─── applyOverrides ───────────────────────────────────────────────────────────

TEST(ConfigTest, ApplyOverridesIgnoresMissingFile)
{
    Config cfg("/data", "/cache");
    core::utl::LogCaptureSt capture;

    applyDefaults(cfg);
    EXPECT_NO_THROW(applyOverrides("/non/existent/file.toml", cfg));
    EXPECT_TRUE(capture.contains("Missing config file: /non/existent/file.toml"));
}

TEST(ConfigTest, ApplyOverridesIgnoresEmptyPath)
{
    Config cfg("/data", "/cache");
    applyDefaults(cfg);
    EXPECT_NO_THROW(applyOverrides("", cfg));
}

TEST(ConfigTest, ApplyOverridesReadsTomlValues)
{
    core::file::TempDir tmp("cfg-test");
    const auto cfgFile = tmp.path() / "test.toml";
    core::file::write(cfgFile,
                      "min_file_size_bytes = 2048\n"
                      "max_file_size_bytes = 999999\n"
                      "threads = 1\n"
                      "dry_run = false\n"
                      "scan_directories = [\"/tmp/scans\"]\n"
                      "exclusion_patterns = [\"pattern\"]\n"
                      "dirs_to_keep_from = []\n"
                      "dirs_to_delete_from = []\n");

    Config cfg("/data", "/cache");
    core::utl::LogCaptureSt capture;

    applyDefaults(cfg);
    applyOverrides(cfgFile, cfg);

    EXPECT_TRUE(capture.contains("Overriding config from file:"));

    EXPECT_EQ(cfg.minFileSizeBytes(), 2048U);
    EXPECT_EQ(cfg.maxFileSizeBytes(), 999'999U);
    EXPECT_EQ(cfg.threads(), 1U);
    EXPECT_FALSE(cfg.dryRun());
    EXPECT_EQ(cfg.scanDirs().size(), 1U);
    EXPECT_EQ(cfg.exclusionPatterns().size(), 1U);
}

TEST(ConfigTest, ApplyOverridesReadsDirAndFilePaths)
{
    core::file::TempDir tmp("cfg-paths-test");
    const auto cfgFile = tmp.path() / "paths.toml";
    core::file::write(cfgFile,
                      "dirs_to_keep_from   = [\"keep/a\"]\n"
                      "dirs_to_delete_from = [\"delete/b\"]\n"
                      "all_files = \"custom_all.txt\"\n"
                      "dup_files = \"custom_dup.txt\"\n"
                      "ign_files = \"custom_ign.txt\"\n"
                      "scan_directories = []\n"
                      "exclusion_patterns = []\n");

    Config cfg("/data", "/cache");
    core::utl::LogCaptureSt capture;

    applyDefaults(cfg);
    applyOverrides(cfgFile, cfg);

    EXPECT_TRUE(capture.contains("Overriding config from file:"));

    ASSERT_EQ(cfg.dirsToKeepFrom().size(), 1U);
    EXPECT_EQ(cfg.dirsToKeepFrom().front(), NORM_PATH / "keep/a");

    ASSERT_EQ(cfg.dirsToDeleteFrom().size(), 1U);
    EXPECT_EQ(cfg.dirsToDeleteFrom().front(), NORM_PATH / "delete/b");

    EXPECT_EQ(cfg.allFilesPath(), cfg.dataDir() / "custom_all.txt");
    EXPECT_EQ(cfg.dupFilesPath(), cfg.dataDir() / "custom_dup.txt");
    EXPECT_EQ(cfg.ignFilesPath(), cfg.dataDir() / "custom_ign.txt");
}

TEST(ConfigTest, ApplyOverridesHandlesMinimalFileWithoutArrays)
{
    // A hand-written minimal config that omits every array key. Each
    // config[...].as_array() returns null for these, so dereferencing it
    // unconditionally would crash. The override must simply leave the
    // corresponding collections untouched.
    core::file::TempDir tmp("cfg-minimal-test");
    const auto cfgFile = tmp.path() / "minimal.toml";
    core::file::write(cfgFile, "min_file_size_bytes = 4096\n");

    Config cfg("/data", "/cache");
    core::utl::LogCaptureSt capture;

    applyDefaults(cfg);
    EXPECT_NO_THROW(applyOverrides(cfgFile, cfg));

    EXPECT_EQ(cfg.minFileSizeBytes(), 4096U);
    EXPECT_TRUE(cfg.scanDirs().empty());
    EXPECT_TRUE(cfg.dirsToKeepFrom().empty());
    EXPECT_TRUE(cfg.dirsToDeleteFrom().empty());
    EXPECT_TRUE(cfg.exclusionPatterns().empty());
}

TEST(ConfigTest, ApplyOverridesReportsMalformedToml)
{
    // A syntactically broken line (missing '='). The override must fail loudly
    // with an actionable message rather than aborting with a terse parser error.
    core::file::TempDir tmp("cfg-bad-test");
    const auto cfgFile = tmp.path() / "bad.toml";
    core::file::write(cfgFile, "min_file_size_bytes 1024\n");

    Config cfg("/data", "/cache");
    core::utl::LogCaptureSt capture;

    applyDefaults(cfg);
    EXPECT_THROW(applyOverrides(cfgFile, cfg), std::exception);
    EXPECT_TRUE(capture.contains("Invalid TOML in config file"));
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

TEST(ConfigTest, ValidateDirsRejectsMissingDirs)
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

    Config keep("/data", "/cache");
    keep.addDirToKeepFrom(missing);
    EXPECT_THROW(validateDirs(keep), std::runtime_error);

    Config del("/data", "/cache");
    del.addDirToDeleteFrom(missing);
    EXPECT_THROW(validateDirs(del), std::runtime_error);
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
}

} // namespace tools::dups
