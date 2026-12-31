#pragma once

#include <vector>
#include <string>
#include <filesystem>
#include <chrono>

namespace fs = std::filesystem;

namespace tools::dups {

class Config
{
public:
    Config(fs::path dataDir, fs::path cacheDir);

    const std::vector<fs::path>& scanDirs() const noexcept;
    void setScanDirs(std::vector<fs::path> dirs);
    void addScanDir(fs::path dir);

    const std::vector<fs::path>& dirsToKeepFrom() const noexcept;
    void setDirsToKeepFrom(std::vector<fs::path> dirs);
    void addDirToKeepFrom(fs::path dir);

    const std::vector<fs::path>& dirsToDeleteFrom() const noexcept;
    void setDirsToDeleteFrom(std::vector<fs::path> dirs);
    void addDirToDeleteFrom(fs::path dir);

    const std::vector<fs::path>& ignoredFiles() const noexcept;
    void setIgnoredFiles(std::vector<fs::path> files);

    const std::vector<std::string>& exclusionPatterns() const noexcept;
    void setExclusionPatterns(const std::vector<std::string>& patterns);
    void addExclusionPattern(const std::string& pattern);

    const fs::path& dataDir() const noexcept;
    const fs::path& cacheDir() const noexcept;

    /**
     * @brief Holds a directory for each run that deleted something
     */
    const fs::path& runsDir() const noexcept;

    const fs::path& allFilesPath() const noexcept;
    void setAllFilesPath(fs::path path);

    const fs::path& dupFilesPath() const noexcept;
    void setDupFilesPath(fs::path path);

    /**
     * @brief File the settings are loaded from, empty if there is none
     */
    const fs::path& presetPath() const noexcept;
    void setPresetPath(fs::path path);

    const fs::path& logDir() const noexcept;
    void setLogDir(fs::path path);

    const fs::path& logFilename() const noexcept;
    void setLogFilename(fs::path filename);

    size_t minFileSizeBytes() const noexcept;
    void setMinFileSizeBytes(size_t bytes);

    size_t maxFileSizeBytes() const noexcept;
    void setMaxFileSizeBytes(size_t bytes);

    /**
     * @brief Number of threads hashing the files, 0 uses all CPUs
     */
    unsigned threads() const noexcept;

    /**
     * @brief Set the number of threads, throws if it exceeds the number of CPUs
     */
    void setThreads(unsigned count);

    std::chrono::milliseconds updateFrequency() const noexcept;
    void setUpdateFrequency(std::chrono::milliseconds freq);

    bool skipDetection() const noexcept;
    void setSkipDetection(bool value);

    bool dryRun() const noexcept;
    void setDryRun(bool value);

    /**
     * @brief Whether to remove the directories left empty by the deletion
     */
    bool removeEmptyDirs() const noexcept;
    void setRemoveEmptyDirs(bool value);

    /**
     * @brief Whether to skip what the rules don't resolve instead of asking the user
     */
    bool rulesOnly() const noexcept;
    void setRulesOnly(bool value);

private:
    std::vector<fs::path> scanDirs_;
    std::vector<fs::path> dirsToKeepFrom_;
    std::vector<fs::path> dirsToDeleteFrom_;
    std::vector<fs::path> ignoredFiles_;
    std::vector<std::string> exclusionPatterns_;
    fs::path dataDir_;
    fs::path cacheDir_;
    fs::path runsDir_;
    fs::path allFilesPath_;
    fs::path dupFilesPath_;
    fs::path presetPath_;
    fs::path logDir_;
    fs::path logFilename_;
    size_t minFileSizeBytes_ {};
    size_t maxFileSizeBytes_ {};
    unsigned threads_ {};
    std::chrono::milliseconds updateFrequency_ {};
    bool skipDetection_ {false};
    bool dryRun_ {false};
    bool removeEmptyDirs_ {false};
    bool rulesOnly_ {false};
};

void logConfig(const Config& cfg);

void applyDefaults(Config& cfg);

/**
 * @brief Check that the directories exist
 *
 * Throws if a directory to scan is missing. Warns if a keep or delete directory is
 * missing, because it may be on a drive which is not connected.
 */
void validateDirs(const Config& cfg);

} // namespace tools::dups
