#include <duplicates/Preset.h>
#include <duplicates/DuplicateDeletion.h>
#include <core/utils/File.h>
#include <core/utils/FmtExt.h>
#include <core/utils/Str.h>

#include <spdlog/spdlog.h>
#include <toml++/toml.h>

#include <chrono>
#include <concepts>
#include <cstdint>
#include <format>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <vector>

namespace tools::dups {
namespace {

using std::chrono::milliseconds;

// Calls the visitor with the name, comment, getter and setter of each setting
template <typename Visitor>
void forEachSetting(const Visitor& visit)
{
    visit("scan_directories",
          "Directories to scan",
          &Config::scanDirs,
          &Config::setScanDirs);
    visit("exclusion_patterns",
          "Files and directories matching these regular expressions are not scanned",
          &Config::exclusionPatterns,
          &Config::setExclusionPatterns);
    visit("dirs_to_keep_from",
          "Prefer to keep the files from these directories",
          &Config::dirsToKeepFrom,
          &Config::setDirsToKeepFrom);
    visit("dirs_to_delete_from",
          "Delete the files from these directories if there is a copy elsewhere",
          &Config::dirsToDeleteFrom,
          &Config::setDirsToDeleteFrom);
    visit("ignored_files",
          "Never ask about these files",
          &Config::ignoredFiles,
          &Config::setIgnoredFiles);
    visit("remove_empty_dirs",
          "Remove the directories left empty by the deletion",
          &Config::removeEmptyDirs,
          &Config::setRemoveEmptyDirs);
    visit("min_file_size_bytes",
          "Skip smaller files, 1 skips only the empty ones",
          &Config::minFileSizeBytes,
          &Config::setMinFileSizeBytes);
    visit("max_file_size_bytes",
          "Skip larger files",
          &Config::maxFileSizeBytes,
          &Config::setMaxFileSizeBytes);
    visit("threads",
          "Threads hashing the files, 0 uses all CPUs",
          &Config::threads,
          &Config::setThreads);
    visit("update_freq_ms",
          "How often to show the progress, 0 shows every update",
          &Config::updateFrequency,
          &Config::setUpdateFrequency);
}

[[noreturn]] void fail(const toml::source_region& where, std::string_view what)
{
    throw std::runtime_error(std::format("line {}: {}", where.begin.line, what));
}

template <std::integral T>
void fromToml(const toml::node& node, T& number)
{
    const auto value = node.value<T>();
    if (!node.is_integer() || !value)
    {
        fail(node.source(), "a whole number is expected");
    }
    number = *value;
}

void fromToml(const toml::node& node, bool& flag)
{
    const auto value = node.value_exact<bool>();
    if (!value)
    {
        fail(node.source(), "true or false is expected");
    }
    flag = *value;
}

void fromToml(const toml::node& node, milliseconds& ms)
{
    uint64_t count {};
    fromToml(node, count);
    ms = milliseconds(count);
}

template <typename T>
void fromToml(const toml::node& node, std::vector<T>& items)
{
    const auto* arr = node.as_array();
    if (arr == nullptr || (!arr->empty() && !arr->is_homogeneous<std::string>()))
    {
        fail(node.source(), "a list of strings is expected");
    }

    for (const auto& item : *arr)
    {
        const auto text = item.value_or(std::string());
        if constexpr (std::is_same_v<T, fs::path>)
        {
            // TOML is UTF-8, but Windows reads a plain string in its own code page
            items.emplace_back(core::str::stou8(text));
        }
        else
        {
            items.push_back(text);
        }
    }
}

auto toToml(std::integral auto number)
{
    return number;
}

auto toToml(milliseconds ms)
{
    return ms.count();
}

template <typename T>
auto toToml(const std::vector<T>& items)
{
    toml::array arr;
    for (const auto& item : items)
    {
        if constexpr (std::is_same_v<T, fs::path>)
        {
            arr.push_back(core::file::path2s(item));
        }
        else
        {
            arr.push_back(item);
        }
    }
    return arr;
}

// Protects other files, such as a photo, from being overwritten
void checkExtension(const fs::path& file)
{
    if (file.extension() != ".toml")
    {
        throw std::invalid_argument(
            std::format("The preset must be a .toml file, given: '{}'", file));
    }
}

toml::table readTable(const fs::path& file)
{
    std::string text;
    std::error_code ec;
    if (!core::file::read(file, text, ec))
    {
        throw std::system_error(ec);
    }

    try
    {
        return toml::parse(text);
    }
    catch (const toml::parse_error& e)
    {
        fail(e.source(), e.description());
    }
}

template <typename Getter, typename Setter>
void watch(const fs::path& file, PathsImpl& rules, Getter get, Setter set)
{
    rules.onChange([=](const PathsVec& changed, bool added) {
        try
        {
            // Read the file again, the settings of this run also have the flags
            Config cfg(".", ".");
            applyDefaults(cfg);
            loadPreset(file, cfg);

            auto paths = (cfg.*get)();
            for (const auto& path : changed)
            {
                std::erase(paths, path);
                if (added)
                {
                    paths.push_back(path);
                }
            }

            (cfg.*set)(paths);
            savePreset(file, cfg);
        }
        catch (const std::exception& e)
        {
            // The changed rule still works in this run
            spdlog::error("Failed to update the preset {}: {}", file, e.what());
        }
    });
}

} // namespace

void loadPreset(const fs::path& file, Config& cfg)
{
    checkExtension(file);

    try
    {
        auto table = readTable(file);

        forEachSetting([&](auto name, auto, auto get, auto set) {
            if (const auto* node = table.get(name))
            {
                std::remove_cvref_t<decltype((cfg.*get)())> value {};
                fromToml(*node, value);
                (cfg.*set)(value);
                table.erase(name);
            }
        });

        if (!table.empty())
        {
            const auto& key = table.begin()->first;
            fail(key.source(), std::format("unknown setting '{}'", key.str()));
        }
    }
    catch (const std::exception& e)
    {
        throw std::runtime_error(
            std::format("Failed to load the preset '{}': {}", file, e.what()));
    }
}

void savePreset(const fs::path& file, const Config& cfg)
{
    checkExtension(file);

    std::ostringstream oss;
    oss << std::boolalpha
        << "# Updated by duplicates, your comments are not preserved\n";
    forEachSetting([&](auto name, auto comment, auto get, auto) {
        oss << std::format("\n# {}\n{} = ", comment, name) << toToml((cfg.*get)())
            << '\n';
    });

    core::file::write(file, oss.str());
}

void watchChanges(const fs::path& file, DeletionState& rules)
{
    watch(file, rules.keepFrom, &Config::dirsToKeepFrom, &Config::setDirsToKeepFrom);
    watch(file,
          rules.deleteFrom,
          &Config::dirsToDeleteFrom,
          &Config::setDirsToDeleteFrom);
    watch(file, rules.ignored, &Config::ignoredFiles, &Config::setIgnoredFiles);
}

} // namespace tools::dups
