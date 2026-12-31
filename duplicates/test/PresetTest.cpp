#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <duplicates/DuplicateDeletion.h>
#include <duplicates/Preset.h>
#include <core/utils/File.h>
#include <core/utils/LogCapture.h>

#include <chrono>
#include <string>

using testing::ElementsAre;

namespace tools::dups {

using namespace core;

class PresetTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        applyDefaults(cfg);
    }

    static std::string quoted(const fs::path& path)
    {
        return "'" + file::path2s(path) + "'";
    }

    static std::string read(const fs::path& path)
    {
        std::string text;
        std::error_code ec;
        file::read(path, text, ec);
        return text;
    }

    // The settings a new run gets from the preset alone
    Config reload() const
    {
        Config fresh(tmp.path() / "data", tmp.path() / "cache");
        applyDefaults(fresh);
        loadPreset(preset, fresh);
        return fresh;
    }

    utl::LogCaptureSt log;
    file::TempDir tmp {"preset"};
    fs::path preset {tmp.path() / "photos.toml"};
    fs::path photos {tmp.path() / "photos"};
    fs::path backup {tmp.path() / "backup"};
    fs::path other {tmp.path() / "other"};
    Config cfg {tmp.path() / "data", tmp.path() / "cache"};
    DeletionState rules;
};

TEST_F(PresetTest, SavedSettingsAreLoaded)
{
    cfg.setScanDirs({photos, backup});
    cfg.setExclusionPatterns({R"(\.(log|zip)$)", "it's \"quoted\""});
    cfg.addDirToKeepFrom(photos);
    cfg.addDirToDeleteFrom(backup);
    cfg.setIgnoredFiles({photos / fs::path(u8"Ծաղիկ 'n \"rose\".jpg")});
    cfg.setMinFileSizeBytes(10);
    cfg.setMaxFileSizeBytes(20);
    cfg.setThreads(1);
    cfg.setUpdateFrequency(std::chrono::milliseconds(30));
    cfg.setRemoveEmptyDirs(true);

    savePreset(preset, cfg);
    const auto loaded = reload();

    EXPECT_EQ(loaded.scanDirs(), cfg.scanDirs());
    EXPECT_EQ(loaded.exclusionPatterns(), cfg.exclusionPatterns());
    EXPECT_EQ(loaded.dirsToKeepFrom(), cfg.dirsToKeepFrom());
    EXPECT_EQ(loaded.dirsToDeleteFrom(), cfg.dirsToDeleteFrom());
    EXPECT_EQ(loaded.ignoredFiles(), cfg.ignoredFiles());
    EXPECT_EQ(loaded.minFileSizeBytes(), 10U);
    EXPECT_EQ(loaded.maxFileSizeBytes(), 20U);
    EXPECT_EQ(loaded.threads(), 1U);
    EXPECT_EQ(loaded.updateFrequency(), std::chrono::milliseconds(30));
    EXPECT_TRUE(loaded.removeEmptyDirs());
}

TEST_F(PresetTest, RunModesAreNotSaved)
{
    cfg.setDryRun(true);
    cfg.setRulesOnly(true);
    savePreset(preset, cfg);

    EXPECT_FALSE(read(preset).contains("dry_run"));
    EXPECT_FALSE(reload().dryRun());
    EXPECT_FALSE(read(preset).contains("rules_only"));
    EXPECT_FALSE(reload().rulesOnly());
}

TEST_F(PresetTest, MissingSettingsHaveDefaults)
{
    file::write(preset, "scan_directories = [" + quoted(photos) + "]\n");

    const auto loaded = reload();
    EXPECT_THAT(loaded.scanDirs(), ElementsAre(photos));
    EXPECT_TRUE(loaded.dirsToKeepFrom().empty());
    EXPECT_EQ(loaded.minFileSizeBytes(), cfg.minFileSizeBytes());
    EXPECT_EQ(loaded.maxFileSizeBytes(), cfg.maxFileSizeBytes());
    EXPECT_EQ(loaded.exclusionPatterns(), cfg.exclusionPatterns());
}

TEST_F(PresetTest, DefaultExclusionsCanBeRemoved)
{
    ASSERT_FALSE(cfg.exclusionPatterns().empty());
    file::write(preset, "exclusion_patterns = []\n");
    EXPECT_TRUE(reload().exclusionPatterns().empty());
}

TEST_F(PresetTest, OnlyTheChangedRuleIsSaved)
{
    cfg.addScanDir(photos);
    cfg.setMinFileSizeBytes(10);
    savePreset(preset, cfg);

    // 'backup' is given by a flag of this run, it is not in the preset
    rules.deleteFrom.add(backup);
    watchChanges(preset, rules);

    rules.keepFrom.add(photos);
    rules.ignored.add(PathsVec {other / "a", other / "b"});
    EXPECT_THAT(reload().scanDirs(), ElementsAre(photos));
    EXPECT_EQ(reload().minFileSizeBytes(), 10U);
    EXPECT_THAT(reload().dirsToKeepFrom(), ElementsAre(photos));
    EXPECT_THAT(reload().ignoredFiles(), ElementsAre(other / "a", other / "b"));
    EXPECT_TRUE(reload().dirsToDeleteFrom().empty());

    rules.keepFrom.remove(photos);
    EXPECT_TRUE(reload().dirsToKeepFrom().empty());
}

TEST_F(PresetTest, FlagAddedAgainInTheMenuIsSaved)
{
    savePreset(preset, cfg);
    rules.deleteFrom.add(backup);
    watchChanges(preset, rules);

    rules.deleteFrom.add(backup);
    EXPECT_THAT(reload().dirsToDeleteFrom(), ElementsAre(backup));
}

TEST_F(PresetTest, FailedUpdateKeepsTheRule)
{
    watchChanges(tmp.path() / "missing.toml", rules);

    EXPECT_NO_THROW(rules.keepFrom.add(photos));
    EXPECT_EQ(rules.keepFrom.size(), 1U);
    EXPECT_TRUE(log.contains("Failed to update the preset", spdlog::level::err));
}

TEST_F(PresetTest, InvalidFilesAreRefused)
{
    for (const std::string content : {"dry_run = true\n",
                                      "dirs_to_keep_from = 'one'\n",
                                      "dirs_to_keep_from = [1]\n",
                                      "min_file_size_bytes = '1'\n",
                                      "min_file_size_bytes = -1\n",
                                      "remove_empty_dirs = 1\n",
                                      "not a toml"})
    {
        SCOPED_TRACE(content);
        file::write(preset, content);
        EXPECT_THROW(loadPreset(preset, cfg), std::runtime_error);
    }

    EXPECT_THROW(loadPreset(tmp.path() / "missing.toml", cfg), std::runtime_error);
    EXPECT_THROW(loadPreset(tmp.path() / "photos.txt", cfg), std::invalid_argument);
    EXPECT_THROW(savePreset(tmp.path() / "photos.txt", cfg), std::invalid_argument);
}

TEST_F(PresetTest, ErrorsHaveTheLine)
{
    for (const std::string line : {"threads 1", "threads = 'one'", "unknown = 1"})
    {
        SCOPED_TRACE(line);
        file::write(preset, "min_file_size_bytes = 1\n" + line + "\n");
        try
        {
            loadPreset(preset, cfg);
            ADD_FAILURE() << "The preset is not valid";
        }
        catch (const std::runtime_error& e)
        {
            EXPECT_THAT(e.what(), testing::HasSubstr("line 2: "));
        }
    }
}

} // namespace tools::dups
