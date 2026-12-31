#include <duplicates/Config.h>
#include <core/utils/FmtExt.h>
#include <core/utils/Dirs.h>
#include <core/utils/File.h>
#include <core/utils/Log.h>
#include <core/utils/Trash.h>

#include <chrono>
#include <filesystem>
#include <algorithm>
#include <format>
#include <stdexcept>
#include <thread>

namespace tools::dups {
namespace {

std::string concat(const std::vector<std::string>& vec, const std::string& sep)
{
    std::string res;

    for (const auto& item : vec)
    {
        if (!res.empty())
        {
            res.append(sep);
        }
        res.append(item);
    }

    return res;
}

std::string concat(const std::vector<fs::path>& vec, const std::string& sep)
{
    std::vector<std::string> strVec;
    strVec.reserve(vec.size());

    std::ranges::transform(vec, std::back_inserter(strVec), [](const fs::path& p) {
        return core::file::path2s(p);
    });
    return concat(strVec, sep);
}

// Ensure that auxilary files are located under the application data directory
void adjustPath(const fs::path& dataDir, fs::path& path)
{
    if (!path.empty() && !path.is_absolute())
    {
        path = dataDir / path.filename();
    }
};

void normalizePath(fs::path& path)
{
    path = fs::absolute(path).lexically_normal();
}

void normalizePaths(std::vector<fs::path>& paths)
{
    for (auto& path : paths)
    {
        normalizePath(path);
    }
}

// The same item can be both in the preset and on the command line
template <typename T>
void addUnique(std::vector<T>& items, T item)
{
    if (std::ranges::find(items, item) == items.end())
    {
        items.push_back(std::move(item));
    }
}

} // namespace

Config::Config(fs::path dataDir, fs::path cacheDir)
    : dataDir_(std::move(dataDir))
    , cacheDir_(std::move(cacheDir))
{
    constexpr std::string_view appName = "duplicates";

    normalizePath(dataDir_);
    normalizePath(cacheDir_);

    dataDir_ = dataDir_ / appName;
    cacheDir_ = cacheDir_ / appName;
    logDir_ = dataDir_ / "logs";

    // With the trash only the journals are there, otherwise also the deleted files
    runsDir_ = core::file::isTrashSupported() ? dataDir_ / "runs" : cacheDir_;
    logFilename_ = core::utl::makeLogFilename(appName);
}

const std::vector<fs::path>& Config::scanDirs() const noexcept
{
    return scanDirs_;
}

void Config::setScanDirs(std::vector<fs::path> dirs)
{
    normalizePaths(dirs);
    scanDirs_ = std::move(dirs);
}

void Config::addScanDir(fs::path dir)
{
    normalizePath(dir);
    addUnique(scanDirs_, std::move(dir));
}

const std::vector<fs::path>& Config::dirsToKeepFrom() const noexcept
{
    return dirsToKeepFrom_;
}

void Config::setDirsToKeepFrom(std::vector<fs::path> dirs)
{
    normalizePaths(dirs);
    dirsToKeepFrom_ = std::move(dirs);
}

void Config::addDirToKeepFrom(fs::path dir)
{
    normalizePath(dir);
    addUnique(dirsToKeepFrom_, std::move(dir));
}

const std::vector<fs::path>& Config::dirsToDeleteFrom() const noexcept
{
    return dirsToDeleteFrom_;
}

void Config::setDirsToDeleteFrom(std::vector<fs::path> dirs)
{
    normalizePaths(dirs);
    dirsToDeleteFrom_ = std::move(dirs);
}

void Config::addDirToDeleteFrom(fs::path dir)
{
    normalizePath(dir);
    addUnique(dirsToDeleteFrom_, std::move(dir));
}

const std::vector<fs::path>& Config::ignoredFiles() const noexcept
{
    return ignoredFiles_;
}

void Config::setIgnoredFiles(std::vector<fs::path> files)
{
    normalizePaths(files);
    ignoredFiles_ = std::move(files);
}

const std::vector<std::string>& Config::exclusionPatterns() const noexcept
{
    return exclusionPatterns_;
}

void Config::setExclusionPatterns(const std::vector<std::string>& patterns)
{
    exclusionPatterns_ = patterns;
}

void Config::addExclusionPattern(const std::string& pattern)
{
    addUnique(exclusionPatterns_, pattern);
}

const fs::path& Config::dataDir() const noexcept
{
    return dataDir_;
}

const fs::path& Config::cacheDir() const noexcept
{
    return cacheDir_;
}

const fs::path& Config::runsDir() const noexcept
{
    return runsDir_;
}

const fs::path& Config::allFilesPath() const noexcept
{
    return allFilesPath_;
}

void Config::setAllFilesPath(fs::path path)
{
    allFilesPath_ = std::move(path);
    adjustPath(dataDir(), allFilesPath_);
}

const fs::path& Config::dupFilesPath() const noexcept
{
    return dupFilesPath_;
}

void Config::setDupFilesPath(fs::path path)
{
    dupFilesPath_ = std::move(path);
    adjustPath(dataDir(), dupFilesPath_);
}

const fs::path& Config::presetPath() const noexcept
{
    return presetPath_;
}

void Config::setPresetPath(fs::path path)
{
    normalizePath(path);
    presetPath_ = std::move(path);
}

const fs::path& Config::logDir() const noexcept
{
    return logDir_;
}

void Config::setLogDir(fs::path path)
{
    logDir_ = std::move(path);
}

const fs::path& Config::logFilename() const noexcept
{
    return logFilename_;
}

void Config::setLogFilename(fs::path filename)
{
    logFilename_ = std::move(filename);
}

size_t Config::minFileSizeBytes() const noexcept
{
    return minFileSizeBytes_;
}

void Config::setMinFileSizeBytes(size_t bytes)
{
    minFileSizeBytes_ = bytes;
}

size_t Config::maxFileSizeBytes() const noexcept
{
    return maxFileSizeBytes_;
}

void Config::setMaxFileSizeBytes(size_t bytes)
{
    maxFileSizeBytes_ = bytes;
}

unsigned Config::threads() const noexcept
{
    return threads_;
}

void Config::setThreads(unsigned count)
{
    // The number of CPUs is reported as 0 when it is not known
    const auto cpus = std::max(1U, std::thread::hardware_concurrency());
    if (count > cpus)
    {
        throw std::invalid_argument(
            std::format("The number of threads must be between 0 and {}, given: {}",
                        cpus,
                        count));
    }

    threads_ = count;
}

std::chrono::milliseconds Config::updateFrequency() const noexcept
{
    return updateFrequency_;
}

void Config::setUpdateFrequency(std::chrono::milliseconds freq)
{
    updateFrequency_ = freq;
}

bool Config::skipDetection() const noexcept
{
    return skipDetection_;
}

void Config::setSkipDetection(bool value)
{
    skipDetection_ = value;
}

bool Config::dryRun() const noexcept
{
    return dryRun_;
}

void Config::setDryRun(bool value)
{
    dryRun_ = value;
}

bool Config::removeEmptyDirs() const noexcept
{
    return removeEmptyDirs_;
}

void Config::setRemoveEmptyDirs(bool value)
{
    removeEmptyDirs_ = value;
}

bool Config::rulesOnly() const noexcept
{
    return rulesOnly_;
}

void Config::setRulesOnly(bool value)
{
    rulesOnly_ = value;
}

// --------------------------------------------------------------------------------------
//                                 HELPER FUNCTIONS
// --------------------------------------------------------------------------------------

void applyDefaults(Config& cfg)
{
    cfg.setMinFileSizeBytes(1UL);
    cfg.setMaxFileSizeBytes(10ULL * 1024 * 1024 * 1024);
    cfg.setThreads(0);
    cfg.setUpdateFrequency(std::chrono::milliseconds(100));
    cfg.setAllFilesPath("all.txt");
    cfg.setDupFilesPath("duplicates.txt");
    cfg.setDryRun(false);
    cfg.setRemoveEmptyDirs(false);
    cfg.setRulesOnly(false);

    // These belong to a program, deleting a file inside can break it
    cfg.setExclusionPatterns({
        R"([/\\](\.git|\.svn|\.hg|node_modules)$)",
        R"(\.(app|photoslibrary)$)",                     // Directories on macOS
        R"([/\\](\.DS_Store|Thumbs\.db|desktop\.ini)$)", // Created by the system
    });
}

void logConfig(const Config& cfg)
{
    constexpr std::string_view pattern = "{:<27}: '{}'";

    // A preset hides what the run is going to do, so show it
    const auto level =
        cfg.presetPath().empty() ? spdlog::level::trace : spdlog::level::info;

    spdlog::trace(pattern, "Log file", cfg.logDir() / cfg.logFilename());
    spdlog::trace(pattern, "All files path", cfg.allFilesPath());
    spdlog::trace(pattern, "Duplicate files path", cfg.dupFilesPath());
    spdlog::log(level, pattern, "Preset path", cfg.presetPath());
    spdlog::log(level, pattern, "Scan directories", concat(cfg.scanDirs(), ", "));
    // There are default ones, so show them before every scan
    spdlog::log(cfg.scanDirs().empty() ? level : spdlog::level::info,
                pattern,
                "Exclusion patterns",
                concat(cfg.exclusionPatterns(), ", "));
    spdlog::log(level,
                pattern,
                "Directories to keep from",
                concat(cfg.dirsToKeepFrom(), ", "));
    spdlog::log(level,
                pattern,
                "Directories to delete from",
                concat(cfg.dirsToDeleteFrom(), ", "));
    spdlog::log(level, pattern, "Ignored files", cfg.ignoredFiles().size());
    spdlog::log(level, pattern, "Remove empty directories", cfg.removeEmptyDirs());
    spdlog::trace(pattern, "Cache directory", cfg.cacheDir());
    spdlog::trace(pattern, "Runs directory", cfg.runsDir());
    spdlog::trace(pattern, "Min file size bytes", cfg.minFileSizeBytes());
    spdlog::trace(pattern, "Max file size bytes", cfg.maxFileSizeBytes());
    spdlog::trace(pattern, "Threads (0 - all CPUs)", cfg.threads());
    spdlog::trace(pattern, "Dry run", cfg.dryRun());
    spdlog::trace(pattern, "Rules only", cfg.rulesOnly());
}

void validateDirs(const Config& cfg)
{
    for (const auto& dir : cfg.scanDirs())
    {
        if (!fs::is_directory(dir))
        {
            throw std::runtime_error(
                std::format("The scan directory does not exist: '{}'", dir));
        }
    }

    for (const auto& dirs : {cfg.dirsToKeepFrom(), cfg.dirsToDeleteFrom()})
    {
        for (const auto& dir : dirs)
        {
            if (!fs::is_directory(dir))
            {
                spdlog::warn("The keep or delete directory does not exist: '{}'", dir);
            }
        }
    }
}

} // namespace tools::dups
