#include <duplicates/Restore.h>
#include <core/utils/Crypto.h>
#include <core/utils/File.h>
#include <core/utils/FmtExt.h>

#include <spdlog/spdlog.h>

#include <algorithm>
#include <format>
#include <optional>
#include <regex>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace tools::dups {
namespace {

/// Left in a run directory whose restore did not complete, so listings can tell
/// a partly restored run (journal reduced to the pending entries) from a fresh one.
constexpr std::string_view PARTIAL_MARKER = "restore_incomplete";

constexpr std::string_view LATEST = "latest";

enum class Action : uint8_t
{
    Restore,
    DropIdentical,
    Conflict,
    Missing,
    Unreachable
};

bool pathTaken(const fs::path& path)
{
    // Look at the link itself: a dangling symlink still occupies the path and
    // must not be overwritten. Throws if the path can't be checked (e.g. no
    // permission), which is not the same as nothing being there.
    return fs::exists(fs::symlink_status(path));
}

bool sameContent(const fs::path& a, const fs::path& b)
{
    if (!fs::is_regular_file(a) || !fs::is_regular_file(b) ||
        fs::file_size(a) != fs::file_size(b))
    {
        return false;
    }

    return core::crypto::fileSha256(a) == core::crypto::fileSha256(b);
}

Action classify(const JournalEntry& entry)
{
    if (!pathTaken(entry.backup))
    {
        // An emptied trash still has its directory, a disconnected drive doesn't
        return fs::exists(entry.backup.parent_path()) ? Action::Missing
                                                      : Action::Unreachable;
    }

    if (!pathTaken(entry.original))
    {
        return Action::Restore;
    }

    return sameContent(entry.original, entry.backup) ? Action::DropIdentical
                                                     : Action::Conflict;
}

/**
 * @brief Remove what the trash remembers about a file that just left it. Windows and
 *        Linux do it only for the files restored in the file manager.
 */
void removeTrashRecord([[maybe_unused]] const fs::path& backup)
{
#ifdef _WIN32
    // $Recycle.Bin\<user>\$R123456.txt is described by $I123456.txt next to it
    const auto dir = backup.parent_path();
    auto name = backup.filename().wstring();

    // The case differs between drives
    if (name.starts_with(L"$R") &&
        _wcsicmp(dir.parent_path().filename().c_str(), L"$Recycle.Bin") == 0)
    {
        name[1] = L'I';
        std::error_code ec; // the file is already restored, so not worth failing
        fs::remove(dir / name, ec);
    }
#elif defined(__linux__)
    // Trash/files/a.txt is described by Trash/info/a.txt.trashinfo
    const auto dir = backup.parent_path();
    if (dir.filename() == "files")
    {
        auto name = backup.filename();
        name += ".trashinfo";
        std::error_code ec; // the file is already restored, so not worth failing
        fs::remove(dir.parent_path() / "info" / name, ec);
    }
#endif
}

void moveBack(const JournalEntry& entry)
{
    fs::create_directories(entry.original.parent_path());

    // The original was checked to be absent just before. On POSIX rename would
    // still replace a file created in that short window; this tool does not
    // guard against concurrent writers to the same path.
    std::error_code ec;
    fs::rename(entry.backup, entry.original, ec);

    if (ec)
    {
        // Typically a cross-device move. copy_options::none refuses to overwrite,
        // so a file that appeared at the original path meanwhile is preserved.
        fs::copy_file(entry.backup, entry.original, fs::copy_options::none);
        fs::remove(entry.backup);
    }
}

void process(const JournalEntry& entry, bool dryRun, RestoreReport& report)
{
    try
    {
        switch (classify(entry))
        {
            case Action::Restore:
                if (!dryRun)
                {
                    moveBack(entry);
                    removeTrashRecord(entry.backup);
                }
                spdlog::info("{}: {}",
                             dryRun ? "Would restore" : "Restored",
                             entry.original);
                report.restored.push_back(entry);
                break;

            case Action::DropIdentical:
                if (!dryRun)
                {
                    fs::remove(entry.backup);
                    removeTrashRecord(entry.backup);
                }
                spdlog::info("Already present with identical content: {}",
                             entry.original);
                report.identical.push_back(entry);
                break;

            case Action::Conflict:
                spdlog::warn("Conflict, a different file exists at: {}, backup kept "
                             "at: {}",
                             entry.original,
                             entry.backup);
                report.conflicts.push_back(entry);
                break;

            case Action::Missing:
                spdlog::warn("Backup not found: {}, skipping: {}",
                             entry.backup,
                             entry.original);
                report.missing.push_back(entry);
                break;

            case Action::Unreachable:
                spdlog::warn("Backup not reachable, is the drive connected? {}",
                             entry.backup);
                report.unreachable.push_back(entry);
                break;
        }
    }
    catch (const std::exception& ex)
    {
        spdlog::error("Failed to restore: {}, error: {}", entry.original, ex.what());
        report.failed.push_back({entry, ex.what()});
    }
}

void rewriteJournal(const fs::path& journal, const RestoreReport& report)
{
    // Write the pending entries next to the journal and swap it in, so the
    // journal is never left half-written.
    const auto tmp = fs::path(journal).concat(".tmp");
    fs::remove(tmp);
    {
        JournalWriter writer(tmp);
        for (const auto& entry : report.conflicts)
        {
            writer.append(entry);
        }
        for (const auto& failure : report.failed)
        {
            writer.append(failure.entry);
        }
        for (const auto& entry : report.unreachable)
        {
            writer.append(entry);
        }
    }
    fs::rename(tmp, journal);
}

void removeEmptyDirs(const fs::path& runDir)
{
    std::error_code ec;
    for (const auto& dirEntry : fs::directory_iterator(runDir, ec))
    {
        if (dirEntry.is_directory(ec))
        {
            fs::remove(dirEntry.path(), ec); // fails harmlessly when not empty
        }
    }
}

void cleanUp(const fs::path& runDir,
             const fs::path& journal,
             size_t malformed,
             RestoreReport& report)
{
    const auto marker = runDir / PARTIAL_MARKER;

    // These lines may be the only trace of files that are not restored
    if (malformed > 0)
    {
        core::file::write(marker, "");
        throw std::runtime_error(
            std::format("The journal is kept, it has unreadable lines: {}",
                        malformed));
    }

    // Each step is ordered so that stopping after it leaves a state that a
    // repeated restore handles: a run marked partial whose journal still lists
    // already restored entries just skips them, whereas the opposite order could
    // present a partly restored run as an untouched one.
    if (report.complete())
    {
        fs::remove(marker);
        fs::remove(journal);
    }
    else
    {
        core::file::write(marker, "");
        rewriteJournal(journal, report);
    }

    removeEmptyDirs(runDir);

    // Only an empty run directory is removed: anything unexpected left inside
    // (e.g. a backup no journal entry points to) is kept rather than destroyed.
    std::error_code ec;
    report.runDirRemoved = fs::remove(runDir, ec);
}

/// "deleted_" + "YYYYMMDD_HHMMSS", see BackupAndDelete
constexpr size_t STAMP_POS = 8;
constexpr size_t STAMP_LEN = 15;

/**
 * @brief Parse a run directory name "deleted_YYYYMMDD_HHMMSS[_n]".
 * @return The run's start time as "YYYY-MM-DD HH:MM:SS", or std::nullopt if
 *         @p name is not a run name.
 */
std::optional<std::string> runTime(const std::string& name)
{
    static const std::regex pattern(
        R"(deleted_(\d{4})(\d{2})(\d{2})_(\d{2})(\d{2})(\d{2})(?:_\d{1,9})?)");

    std::smatch m;
    if (!std::regex_match(name, m, pattern))
    {
        return std::nullopt;
    }

    return std::format("{}-{}-{} {}:{}:{}",
                       m[1].str(),
                       m[2].str(),
                       m[3].str(),
                       m[4].str(),
                       m[5].str(),
                       m[6].str());
}

/**
 * @brief Chronological sort key of a valid run id: the stamp, then the numeric
 *        suffix that tells apart runs started within the same second.
 */
std::pair<std::string_view, unsigned long> runOrder(const std::string& id)
{
    const auto suffixPos = STAMP_POS + STAMP_LEN + 1; // after "_"
    return {
        std::string_view(id).substr(STAMP_POS, STAMP_LEN),
        id.size() > suffixPos ? std::stoul(id.substr(suffixPos)) : 0UL,
    };
}

std::optional<size_t> countEntries(const fs::path& journal)
{
    try
    {
        return readJournal(journal).size();
    }
    catch (const std::exception& ex)
    {
        spdlog::warn("Unable to read journal: {}, error: {}", journal, ex.what());
        return std::nullopt;
    }
}

} // namespace

size_t RestoreReport::total() const noexcept
{
    return restored.size() + identical.size() + conflicts.size() + missing.size() +
           unreachable.size() + failed.size();
}

bool RestoreReport::complete() const noexcept
{
    return conflicts.empty() && failed.empty() && unreachable.empty();
}

RestoreReport restoreRun(const fs::path& runDir, const RestoreOptions& opts)
{
    const auto journal = runDir / JOURNAL_FILE_NAME;

    if (!fs::is_regular_file(journal))
    {
        throw std::runtime_error(
            std::format("Not a run directory, journal not found: {}", journal));
    }

    size_t malformed = 0;
    const auto entries = readJournal(journal, &malformed);
    spdlog::trace("{} {} entries from: {}",
                  opts.dryRun ? "Checking" : "Restoring",
                  entries.size(),
                  runDir);

    RestoreReport report;
    size_t done = 0;
    const auto print = [&](std::ostream& os) {
        os << "Restoring: " << done << " out of " << entries.size();
    };

    for (const auto& entry : entries)
    {
        process(entry, opts.dryRun, report);
        ++done;

        if (opts.progress)
        {
            opts.progress->update(print);
        }
    }

    if (opts.progress)
    {
        opts.progress->finish(print);
    }

    if (!opts.dryRun)
    {
        // Files have been moved by now: a failure to tidy up must not discard
        // the report, which is the only account of what happened.
        try
        {
            cleanUp(runDir, journal, malformed, report);
        }
        catch (const std::exception& ex)
        {
            spdlog::error("Failed to clean up run directory: {}, error: {}",
                          runDir,
                          ex.what());
            report.cleanupError = ex.what();
        }
    }

    spdlog::trace("Restored: {}, identical: {}, conflicts: {}, missing: {}, "
                  "unreachable: {}, failed: {}",
                  report.restored.size(),
                  report.identical.size(),
                  report.conflicts.size(),
                  report.missing.size(),
                  report.unreachable.size(),
                  report.failed.size());

    return report;
}

std::vector<RunInfo> listRuns(const fs::path& backupDir)
{
    std::vector<RunInfo> runs;
    std::error_code ec;

    // A missing backup directory simply means nothing was ever deleted. Any
    // other problem must surface: reporting "no runs" for a directory that is
    // merely unreadable would suggest the backups are gone.
    if (!fs::exists(backupDir))
    {
        return runs;
    }

    for (const auto& dirEntry : fs::directory_iterator(backupDir))
    {
        auto name = core::file::path2s(dirEntry.path().filename());
        auto time = runTime(name);
        const auto journal = dirEntry.path() / JOURNAL_FILE_NAME;

        if (!time || !dirEntry.is_directory(ec) || !fs::is_regular_file(journal, ec))
        {
            continue;
        }

        runs.push_back({
            .id = std::move(name),
            .dir = dirEntry.path(),
            .time = std::move(*time),
            .entries = countEntries(journal),
            .partial = fs::exists(dirEntry.path() / PARTIAL_MARKER, ec),
        });
    }

    std::ranges::sort(runs, std::ranges::greater {}, [](const RunInfo& run) {
        return runOrder(run.id);
    });

    return runs;
}

RunInfo findRun(const fs::path& backupDir, std::string_view spec)
{
    auto runs = listRuns(backupDir);

    if (runs.empty())
    {
        throw std::runtime_error(
            std::format("No restorable runs found in: {}", backupDir));
    }

    if (spec == LATEST)
    {
        return std::move(runs.front());
    }

    const auto it = std::ranges::find(runs, spec, &RunInfo::id);
    if (it == runs.end())
    {
        throw std::runtime_error(std::format(
            "Run not found: '{}', use --list-runs to see the available runs",
            spec));
    }

    return std::move(*it);
}

} // namespace tools::dups
