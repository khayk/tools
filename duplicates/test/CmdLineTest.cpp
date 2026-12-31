#include <gtest/gtest.h>

#include <duplicates/CmdLine.h>
#include <duplicates/Config.h>
#include <duplicates/DeletionStrategy.h>
#include <duplicates/Preset.h>
#include <duplicates/Restore.h>

#include <core/utils/File.h>
#include <core/utils/Log.h>

#include <cxxopts.hpp>
#include <chrono>
#include <optional>
#include <sstream>
#include <vector>

namespace tools::dups {
namespace {

cxxopts::ParseResult parse(std::vector<const char*> args)
{
    cxxopts::Options opts("duplicates", "test");
    defineOptions(opts);
    return opts.parse(static_cast<int>(args.size()), args.data());
}

struct SilentConfig : testing::Test
{
    core::utl::MuteLogger mute;
    core::file::TempDir tmp {"dups"};
    Config cfg {"/data", "/cache"};

    std::string makeDir(std::string_view name) const
    {
        const auto dir = tmp.path() / name;
        fs::create_directories(dir);
        return dir.string();
    }
};

} // namespace

TEST(CmdLineTest, DefineOptionsDoesNotThrow)
{
    cxxopts::Options opts("duplicates", "test");
    EXPECT_NO_THROW(defineOptions(opts));
}

TEST(CmdLineTest, VersionOption)
{
    EXPECT_TRUE(parse({"duplicates", "--version"}).contains("version"));
    EXPECT_TRUE(parse({"duplicates", "-v"}).contains("version"));
    EXPECT_FALSE(parse({"duplicates"}).contains("version"));
}

TEST_F(SilentConfig, PopulateConfigAppliesDefaultSizes)
{
    auto result = parse({"duplicates"});
    populateConfig(result, cfg);
    EXPECT_EQ(cfg.minFileSizeBytes(), 1U);
    EXPECT_EQ(cfg.maxFileSizeBytes(), 10ULL * 1024 * 1024 * 1024);

    // The defaults shown by --help must be the ones in effect
    EXPECT_EQ(cfg.minFileSizeBytes(), result["min-size"].as<uint64_t>());
    EXPECT_EQ(cfg.maxFileSizeBytes(), result["max-size"].as<uint64_t>());
    EXPECT_EQ(cfg.updateFrequency(), std::chrono::milliseconds(100));
}

TEST_F(SilentConfig, ScanDirOption)
{
    const auto a = makeDir("a");
    const auto b = makeDir("b");
    auto result =
        parse({"duplicates", "--scan-dir", a.c_str(), "--scan-dir", b.c_str()});
    populateConfig(result, cfg);
    EXPECT_EQ(cfg.scanDirs().size(), 2U);
}

TEST_F(SilentConfig, FlagIsNotTakenAsValue)
{
    // cxxopts takes "--dry-run" as the value, leaving dry run off.
    for (const auto* flag : {"--scan-dir",
                             "--keep-path",
                             "--delete-path",
                             "--exclude",
                             "--all-files",
                             "--dup-files",
                             "--preset",
                             "--save-preset",
                             "--restore"})
    {
        SCOPED_TRACE(flag);
        auto result = parse({"duplicates", flag, "--dry-run"});
        EXPECT_THROW(populateConfig(result, cfg), std::invalid_argument);
    }
}

TEST_F(SilentConfig, MissingDirIsRejected)
{
    const auto missing = (tmp.path() / "missing").string();
    for (const auto* flag : {"--scan-dir", "--keep-path", "--delete-path"})
    {
        SCOPED_TRACE(flag);
        auto result = parse({"duplicates", flag, missing.c_str()});
        EXPECT_THROW(populateConfig(result, cfg), std::runtime_error);
    }
}

TEST_F(SilentConfig, DryRunOption)
{
    auto result = parse({"duplicates", "--dry-run"});
    populateConfig(result, cfg);
    EXPECT_TRUE(cfg.dryRun());
}

TEST_F(SilentConfig, RemoveEmptyDirsOption)
{
    populateConfig(parse({"duplicates"}), cfg);
    EXPECT_FALSE(cfg.removeEmptyDirs());

    populateConfig(parse({"duplicates", "--remove-empty-dirs"}), cfg);
    EXPECT_TRUE(cfg.removeEmptyDirs());

    // The flag can also turn off the setting of a preset
    const auto file = (tmp.path() / "photos.toml").string();
    savePreset(file, cfg);
    populateConfig(
        parse({"duplicates", "--preset", file.c_str(), "--remove-empty-dirs=false"}),
        cfg);
    EXPECT_FALSE(cfg.removeEmptyDirs());
}

TEST_F(SilentConfig, RulesOnlyOption)
{
    populateConfig(parse({"duplicates"}), cfg);
    EXPECT_FALSE(cfg.rulesOnly());

    populateConfig(parse({"duplicates", "--rules-only"}), cfg);
    EXPECT_TRUE(cfg.rulesOnly());
}

TEST_F(SilentConfig, DryRunDefaultsToRealDeletionWithoutFlag)
{
    // Without an explicit --dry-run, the authoritative default (false) must hold.
    // Guards against the CLI default silently driving (and flipping) the value.
    auto result = parse({"duplicates"});
    populateConfig(result, cfg);
    EXPECT_FALSE(cfg.dryRun());
}

TEST_F(SilentConfig, MinSizeOption)
{
    auto result = parse({"duplicates", "--min-size", "4096"});
    populateConfig(result, cfg);
    EXPECT_EQ(cfg.minFileSizeBytes(), 4096U);
}

TEST_F(SilentConfig, MaxSizeOption)
{
    auto result = parse({"duplicates", "--max-size", "1000000"});
    populateConfig(result, cfg);
    EXPECT_EQ(cfg.maxFileSizeBytes(), 1'000'000U);
}

TEST_F(SilentConfig, ThreadsOption)
{
    populateConfig(parse({"duplicates"}), cfg);
    EXPECT_EQ(cfg.threads(), 0U);

    populateConfig(parse({"duplicates", "--threads", "1"}), cfg);
    EXPECT_EQ(cfg.threads(), 1U);
}

TEST_F(SilentConfig, UpdateFreqOption)
{
    auto result = parse({"duplicates", "--update-freq", "500"});
    populateConfig(result, cfg);
    EXPECT_EQ(cfg.updateFrequency(), std::chrono::milliseconds(500));
}

TEST_F(SilentConfig, ExcludeOption)
{
    populateConfig(parse({"duplicates"}), cfg);
    auto expected = cfg.exclusionPatterns();
    EXPECT_FALSE(expected.empty());

    populateConfig(parse({"duplicates", "--exclude", "pat1", "--exclude", "pat2"}),
                   cfg);
    expected.insert(expected.end(), {"pat1", "pat2"});
    EXPECT_EQ(cfg.exclusionPatterns(), expected);
}

TEST_F(SilentConfig, ClearExclusionsOption)
{
    // The position of the flag doesn't matter
    populateConfig(parse({"duplicates", "--exclude", "mine", "--clear-exclusions"}),
                   cfg);
    EXPECT_EQ(cfg.exclusionPatterns(), std::vector<std::string> {"mine"});

    // The ones of the preset are also dropped
    const auto file = (tmp.path() / "photos.toml").string();
    savePreset(file, cfg);
    populateConfig(
        parse({"duplicates", "--preset", file.c_str(), "--clear-exclusions"}),
        cfg);
    EXPECT_TRUE(cfg.exclusionPatterns().empty());
}

TEST_F(SilentConfig, KeepAndDeletePathOptions)
{
    const auto a = makeDir("a");
    const auto b = makeDir("b");
    auto result =
        parse({"duplicates", "--keep-path", a.c_str(), "--delete-path", b.c_str()});
    populateConfig(result, cfg);
    EXPECT_EQ(cfg.dirsToKeepFrom().size(), 1U);
    EXPECT_EQ(cfg.dirsToDeleteFrom().size(), 1U);
}

TEST_F(SilentConfig, FlagsAreAppliedOnTopOfThePreset)
{
    const auto a = makeDir("a");
    const auto b = makeDir("b");
    const auto file = (tmp.path() / "photos.toml").string();
    cfg.addScanDir(a);
    cfg.addExclusionPattern("one");
    cfg.setMinFileSizeBytes(10);
    cfg.setMaxFileSizeBytes(20);
    savePreset(file, cfg);

    Config merged("/data", "/cache");
    populateConfig(parse({"duplicates",
                          "--preset",
                          file.c_str(),
                          "--scan-dir",
                          b.c_str(),
                          "--exclude",
                          "two",
                          "--min-size",
                          "15"}),
                   merged);

    EXPECT_EQ(merged.presetPath(), fs::path(file));
    EXPECT_EQ(merged.scanDirs(), (std::vector<fs::path> {a, b}));
    EXPECT_EQ(merged.exclusionPatterns(), (std::vector<std::string> {"one", "two"}));
    EXPECT_EQ(merged.minFileSizeBytes(), 15U);
    EXPECT_EQ(merged.maxFileSizeBytes(), 20U);
}

TEST_F(SilentConfig, MissingPresetIsRejected)
{
    const auto file = (tmp.path() / "typo.toml").string();
    auto result = parse({"duplicates", "--preset", file.c_str()});
    EXPECT_THROW(populateConfig(result, cfg), std::runtime_error);
}

TEST_F(SilentConfig, SavePresetOption)
{
    const auto file = (tmp.path() / "photos.toml").string();
    const auto a = makeDir("a");
    const auto b = makeDir("b");
    const auto save = [&](std::vector<const char*> args) {
        args.insert(args.begin(), "duplicates");
        const auto result = parse(std::move(args));
        Config config("/data", "/cache");
        populateConfig(result, config);
        return runSavePreset(result, config);
    };

    EXPECT_FALSE(save({"--scan-dir", a.c_str()}));
    EXPECT_FALSE(fs::exists(file));
    EXPECT_TRUE(save({"--scan-dir", a.c_str(), "--save-preset", file.c_str()}));

    // Change the preset
    EXPECT_TRUE(save({"--preset",
                      file.c_str(),
                      "--scan-dir",
                      b.c_str(),
                      "--save-preset",
                      file.c_str()}));

    loadPreset(file, cfg);
    EXPECT_EQ(cfg.scanDirs(), (std::vector<fs::path> {a, b}));

    // Replace it
    EXPECT_TRUE(save({"--scan-dir", b.c_str(), "--save-preset", file.c_str()}));
    loadPreset(file, cfg);
    EXPECT_EQ(cfg.scanDirs(), (std::vector<fs::path> {b}));
}

TEST_F(SilentConfig, MetricsFileFlagTriggersReview)
{
    // The hidden --metrics-file flag loads the listed paths and reports usage,
    // signalling the caller to exit.
    core::file::write(tmp.path() / "files.txt", "\"/a/b\"\n/c/d\n");
    const std::string path = (tmp.path() / "files.txt").string();

    auto result = parse({"duplicates", "--metrics-file", path.c_str()});
    EXPECT_TRUE(runMetricsReview(result));
}

TEST_F(SilentConfig, NoMetricsFileSkipsReview)
{
    auto result = parse({"duplicates"});
    EXPECT_FALSE(runMetricsReview(result));
}

TEST_F(SilentConfig, FilePathOptions)
{
    const auto base = fs::temp_directory_path();
    const auto allPath = (base / "all.txt").string();
    const auto dupPath = (base / "dup.txt").string();

    auto result = parse({"duplicates",
                         "--all-files",
                         allPath.c_str(),
                         "--dup-files",
                         dupPath.c_str()});
    populateConfig(result, cfg);
    EXPECT_EQ(cfg.allFilesPath(), base / "all.txt");
    EXPECT_EQ(cfg.dupFilesPath(), base / "dup.txt");
}

namespace {

class RestoreCommands : public testing::Test
{
protected:
    core::utl::MuteLogger mute_;
    core::file::TempDir tmp_ {"dups"};
    Config cfg_ {tmp_.path() / "data", tmp_.path() / "cache"};
    std::ostringstream out_;

    /// Create a file and delete it the way a normal run would.
    fs::path deleteFile(std::string_view name, std::string_view text)
    {
        auto file = tmp_.path() / name;
        core::file::write(file, text);
        BackupAndDelete(cfg_.runsDir()).remove(file);
        return file;
    }

    std::optional<int> run(std::vector<const char*> args)
    {
        args.insert(args.begin(), "duplicates");
        Progress progress(nullptr);
        return runRestoreCommands(parse(std::move(args)), cfg_, progress, out_);
    }
};

} // namespace

TEST_F(RestoreCommands, NotRequested)
{
    EXPECT_EQ(run({}), std::nullopt);
    EXPECT_EQ(run({"--dry-run"}), std::nullopt);
    EXPECT_TRUE(out_.str().empty());
}

TEST_F(RestoreCommands, ListWithoutRuns)
{
    EXPECT_EQ(run({"--list-runs"}), 0);
    EXPECT_TRUE(out_.str().contains("No restorable runs"));
}

TEST_F(RestoreCommands, ListShowsRuns)
{
    deleteFile("a.txt", "alpha");

    EXPECT_EQ(run({"--list-runs"}), 0);

    const auto runs = listRuns(cfg_.runsDir());
    ASSERT_EQ(runs.size(), 1U);
    EXPECT_TRUE(out_.str().contains(runs.front().id));
    EXPECT_TRUE(out_.str().contains("pending"));
}

TEST_F(RestoreCommands, RestoreLatest)
{
    const auto file = deleteFile("a.txt", "alpha");

    EXPECT_EQ(run({"--restore", "latest"}), 0);
    EXPECT_TRUE(fs::exists(file));
    EXPECT_TRUE(out_.str().contains("Restored: 1,"));
    EXPECT_TRUE(listRuns(cfg_.runsDir()).empty());
}

TEST_F(RestoreCommands, RestoreById)
{
    const auto file = deleteFile("a.txt", "alpha");
    const auto id = listRuns(cfg_.runsDir()).front().id;

    EXPECT_EQ(run({"--restore", id.c_str()}), 0);
    EXPECT_TRUE(fs::exists(file));
}

TEST_F(RestoreCommands, DryRunRestoresNothing)
{
    const auto file = deleteFile("a.txt", "alpha");
    cfg_.setDryRun(true);

    EXPECT_EQ(run({"--restore", "latest"}), 0);
    EXPECT_FALSE(fs::exists(file));
    EXPECT_TRUE(out_.str().contains("Would restore: 1,"));
    EXPECT_EQ(listRuns(cfg_.runsDir()).size(), 1U);
}

TEST_F(RestoreCommands, IncompleteRestoreReturnsTwo)
{
    const auto file = deleteFile("a.txt", "alpha");
    core::file::write(file, "something else");

    EXPECT_EQ(run({"--restore", "latest"}), 2);

    const auto& text = out_.str();
    EXPECT_TRUE(text.contains("conflicts: 1"));
    EXPECT_TRUE(text.contains(core::file::path2s(file)));
    EXPECT_TRUE(text.contains("again"));
}

TEST_F(RestoreCommands, DryRunWithConflictReturnsZero)
{
    const auto file = deleteFile("a.txt", "alpha");
    core::file::write(file, "something else");
    cfg_.setDryRun(true);

    // The conflict is reported, but a dry run leaves nothing behind.
    EXPECT_EQ(run({"--restore", "latest"}), 0);
    EXPECT_TRUE(out_.str().contains("conflicts: 1"));
    EXPECT_FALSE(out_.str().contains("again"));
}

TEST_F(RestoreCommands, ListFailsWhenRunsDirCannotBeListed)
{
    fs::create_directories(cfg_.runsDir().parent_path());
    core::file::write(cfg_.runsDir(), "not a directory");

    EXPECT_THROW(run({"--list-runs"}), fs::filesystem_error);
    EXPECT_FALSE(out_.str().contains("No restorable runs"));
}

TEST_F(RestoreCommands, UnknownRunThrows)
{
    deleteFile("a.txt", "alpha");
    EXPECT_THROW(run({"--restore", "deleted_20000101_000000"}), std::runtime_error);
}

} // namespace tools::dups
