#include <duplicates/DuplicateDeletion.h>
#include <duplicates/DeletionStrategy.h>
#include <duplicates/Progress.h>
#include <duplicates/Menu.h>
#include <core/utils/Number.h>
#include <core/utils/File.h>
#include <core/utils/FmtExt.h>

#include <algorithm>
#include <iterator>
#include "core/utils/Str.h"

#include <spdlog/spdlog.h>

namespace tools::dups {
namespace {

// Returns true if `path` is `base` itself or nested below it. Comparison is done
// component-by-component (via lexically_relative), so a sibling directory that
// merely shares a textual prefix - e.g. "backup_keep" against a base of "backup" -
// is correctly rejected. A plain substring test would wrongly accept it.
bool isWithin(const fs::path& base, const fs::path& path)
{
    if (base.empty())
    {
        return false;
    }

    const auto rel = path.lexically_relative(base);

    // Empty means the relation could not be expressed (e.g. unrelated roots);
    // a leading ".." means `path` sits outside `base`.
    return !rel.empty() && *rel.begin() != "..";
}

bool findPath(const PathsSet& delDirs, const fs::path& path)
{
    return std::ranges::any_of(delDirs, [&path](const auto& deleteDir) {
        return isWithin(deleteDir, path);
    });
};


template <typename Paths>
void displayPaths(const std::string_view desc, const Paths& paths, std::ostream& out)
{
    out << desc << '\n';
    size_t i = 0;
    for (const auto& path : paths.paths())
    {
        out << "    " << std::setw(2) << ++i << ". "
            << std::quoted(core::file::path2s(path)) << '\n';
    }

    if (paths.paths().empty())
    {
        out << "    " << "Path list is empty\n";
    }
}

void menuOption(Menu& menu, std::string_view title, char key, Action action)
{
    std::string menuLabel = std::format("[{}] {}", key, title);

    menu.add(menuLabel, Matchers::Key(key), std::move(action));
}

void menuOption(Menu& menu, size_t count, Action action)
{
    std::string menuLabel = std::format("[?] Number between 1 and {}", count);

    menu.add(menuLabel,
             Matchers::Range(1, static_cast<int>(count)),
             std::move(action));
}

void openDirectories(const PathsVec& files, const DirOpener& opener)
{
    std::unordered_set<fs::path> uniqueDirs;

    for (const auto& file : files)
    {
        uniqueDirs.insert(file.parent_path());
    }

    for (const auto& dir : uniqueDirs)
    {
        opener(dir);
    }
}

PathsVec createDirectoriesList(const PathsVec& files)
{
    PathsVec dirs;
    fs::path prefix;
    std::map<fs::path, int> frequency;

    for (const auto& file : files)
    {
        prefix.clear();
        for (const auto& part : file)
        {
            prefix /= part;
            ++frequency[prefix];
        }

        frequency[file] = std::numeric_limits<int>::max(); // exclude full paths
    }

    for (const auto& [p, count] : frequency)
    {
        if (count == 1)
        {
            dirs.push_back(p);
        }
    }

    return dirs;
}

// Handles the console rendering logic
void displayPathOptions(std::ostream& out, const PathsVec& paths)
{
    const size_t maxVisible = 10;
    const int width = static_cast<int>(core::num::digits(paths.size()));

    for (size_t i = 0; i < paths.size(); ++i)
    {
        if (i < maxVisible - 1 || i == paths.size() - 1)
        {
            out << std::setw(width + 1) << (i + 1) << ": "
                << std::quoted(core::file::path2s(paths[i])) << '\n';
        }
        else if (i == maxVisible - 1)
        {
            out << std::setw(width + 1) << " " << ": ...\n";
        }
    }
}

void displayPathOptions(std::string& out, const PathsVec& paths)
{
    std::ostringstream oss;
    displayPathOptions(oss, paths);
    out = oss.str();
}

template <typename Paths>
Navigation addPaths(const PathsVec& files,
                    std::string_view listName,
                    Paths& paths,
                    UserIO& io)
{
    auto dirs = createDirectoriesList(files);

    if (dirs.empty())
    {
        spdlog::info("The generated list of suggested paths is empty");
        return Navigation::Continue;
    }

    std::string out;
    displayPathOptions(out, dirs);
    io.printText(out);

    Menu menu(listName);

    menuOption(menu, dirs.size(), [&](UserIO& io) {
        auto index = core::num::s2num<size_t>(io.currentPrompt());
        paths.add(dirs[index - 1]);
        return Navigation::Continue;
    });

    return io.run(menu);
}

template <typename Paths>
Navigation deletePaths(std::string_view listName, Paths& paths, UserIO& io)
{
    if (paths.empty())
    {
        spdlog::info("Path list is empty");
        return Navigation::Continue;
    }

    PathsVec dirs;
    std::string out;
    const auto& input = paths.paths();
    std::copy(input.begin(), input.end(), std::back_inserter(dirs));
    displayPathOptions(out, dirs);
    io.printText(out);

    Menu menu(listName);

    menuOption(menu, paths.size(), [&](UserIO& io) {
        // Range matcher guarantees index is in [1, dirs.size()], so access is safe
        auto index = core::num::s2num<size_t>(io.currentPrompt());
        spdlog::info("Removing item: {}", dirs[index - 1]);
        paths.paths().erase(dirs[index - 1]);
        return Navigation::Back;
    });

    return io.run(menu);
}

std::string concat(std::string_view lhs, std::string_view rhs)
{
    std::string str(lhs);
    str.append(rhs);
    return str;
}

template <typename Paths>
Navigation editConfig(const PathsVec& files,
                      std::string_view listName,
                      Paths& paths,
                      UserIO& io)
{
    Menu menu(std::format("Edit {}", listName));

    menuOption(menu, "Add to list", 'a', [&](UserIO& io) {
        return addPaths(files, concat("Add to ", listName), paths, io);
    });

    menuOption(menu, "Delete from list", 'd', [&](UserIO& io) {
        return deletePaths(concat("Delete from ", listName), paths, io);
    });

    return io.run(menu);
}

} // namespace

void deleteFiles(const IDeletionStrategy& strategy, PathsVec& files)
{
    for (const auto& file : files)
    {
        try
        {
            strategy.remove(file);
        }
        catch (const std::exception& e)
        {
            spdlog::error("Error '{}' while deleting file '{}'", e.what(), file);
        }
    }

    files.clear();
};

bool deduceTheOneToKeep(const IDeletionStrategy& strategy,
                        PathsVec& files,
                        KeepFromPaths& keepFromPaths)
{
    // Find the first file that should be kept
    auto it = std::ranges::find_if(files, [&](const auto& file) {
        return findPath(keepFromPaths.paths(), file.parent_path());
    });

    // If no file needs to be kept, we can't "deduce the one," so we exit
    if (it == files.end())
    {
        return false;
    }

    // Check if there is a SECOND file that matches (ambiguity check)
    auto nextMatch = std::find_if(std::next(it), files.end(), [&](const auto& file) {
        return findPath(keepFromPaths.paths(), file.parent_path());
    });

    if (nextMatch != files.end())
    {
        return false; // Multiple candidates found; conflict!
    }

    // Move the 'keep' file out of the deletion list
    // We swap it to the end and pop it so 'files' now only contains targets for
    // deletion
    std::iter_swap(it, std::prev(files.end()));
    files.pop_back();
    deleteFiles(strategy, files);

    return true;
}

bool isDuplicateNamingPattern(const IDeletionStrategy& strategy, PathsVec& files)
{
    if (2 > files.size())
    {
        return false;
    }

    // find the file with a shortest name
    auto it = files.begin();
    auto shortest = it->stem();
    for (auto it2 = files.begin(); it2 != files.end(); ++it2)
    {
        auto tmp = (*it2).stem();
        if (shortest.native().size() > tmp.native().size())
        {
            shortest = tmp;
            it = it2;
        }
    }

    const auto& ss = shortest.native();
    std::regex r(R"((\(\d+\)|_copy|copy)$)");

    for (const auto& file : files)
    {
        auto tmp = file.stem();
        if (tmp != shortest)
        {
            auto p = tmp.native().find(ss);
            if (p != 0)
            {
                return false;
            }

            const auto& ns = tmp.native();
#ifdef _WIN32
            std::string_view sv(core::str::ws2s(ns));
#else
            std::string_view sv(ns);
#endif
            sv.remove_prefix(ss.size());

            if (sv.size() < 2)
            {
                return false;
            }

            sv = core::str::trim(sv);
            if (!std::regex_search(std::string(sv), r))
            {
                return false;
            }
        }
    }

    std::iter_swap(it, std::prev(files.end()));
    files.pop_back();
    deleteFiles(strategy, files);

    return true;
}

Flow deleteInteractively(PathsVec& files, DeletionContext& ctx)
{
    // Try automatic resolution first
    if (deduceTheOneToKeep(ctx.strategy(), files, ctx.keepFromPaths()))
    {
        return Flow::Done;
    }

    // From these name.txt, name(1).txt, name(2).txt ... only name.txt will be
    // preserved
    // @todo:hayk - if pattern emerges that tells we need to run various checks based
    // on different conditions, we might use template method design pattern to delegate
    // the decision to user defined logic
    if (isDuplicateNamingPattern(ctx.strategy(), files))
    {
        return Flow::Done;
    }

    displayPathOptions(ctx.io().out(), files);

    Menu menu("Enter a number to keep, or select an action");

    menuOption(menu, files.size(), [&](UserIO& io) {
        // User has chosen the number to KEEP.
        auto index = core::num::s2num<size_t>(io.currentPrompt());

        // Range matcher guarantees index is in [1, files.size()], so access is safe
        std::swap(files[index - 1], files.back());
        files.pop_back();
        deleteFiles(ctx.strategy(), files);
        return Navigation::Done;
    });

    menuOption(menu, "Ignore", 'i', [&](UserIO&) {
        spdlog::info("Ignoring group...");
        ctx.ignoredPaths().add(files);
        // The group is resolved; move on to the next one instead of
        // re-displaying this menu for the same group.
        return Navigation::Done;
    });

    menuOption(menu, "Open directories", 'o', [&](UserIO&) {
        openDirectories(files, ctx.dirOpener());
        return Navigation::Continue;
    });

    menuOption(menu, "Edit keep-from list", 'k', [&](UserIO& io) {
        return editConfig(files, "keep-from list", ctx.keepFromPaths(), io);
    });

    menuOption(menu, "Edit delete-from list", 'd', [&](UserIO& io) {
        return editConfig(files, "delete-from list", ctx.deleteFromPaths(), io);
    });

    menuOption(menu, "View keep/delete list", 'v', [&](UserIO&) {
        displayPaths("Keep from paths:", ctx.keepFromPaths(), ctx.io().out());
        displayPaths("Delete from paths:", ctx.deleteFromPaths(), ctx.io().out());
        return Navigation::Continue;
    });

    auto navigation = ctx.io().run(menu, false);
    return navigation == Navigation::Quit ? Flow::Quit : Flow::Done;
}


DeletionContext::DeletionContext(const IDeletionStrategy& strategy,
                               Progress& progress,
                               StreamIO& io,
                               DeletionState& state)
    : strategy_ {strategy}
    , progress_ {progress}
    , io_ {io}
    , state_ {state}
    , openDir_ {core::file::openDirectory}
{
}

const IDeletionStrategy& DeletionContext::strategy() const noexcept
{
    return strategy_;
}

Progress& DeletionContext::progress() noexcept
{
    return progress_;
}

StreamIO& DeletionContext::io() noexcept
{
    return io_;
}

IgnoredPaths& DeletionContext::ignoredPaths() noexcept
{
    return state_.ignored;
}

KeepFromPaths& DeletionContext::keepFromPaths() noexcept
{
    return state_.keepFrom;
}

DeleteFromPaths& DeletionContext::deleteFromPaths() noexcept
{
    return state_.deleteFrom;
}

void DeletionContext::setDirOpener(DirOpener fn) noexcept
{
    openDir_ = std::move(fn);
}

const DirOpener& DeletionContext::dirOpener() const noexcept
{
    return openDir_;
}

class GroupProcessor
{
    DeletionContext& ctx_;
    bool sensitiveToExternalEvents_ = false;
    PathsVec autoDelete_;
    PathsVec selective_;

public:
    GroupProcessor(DeletionContext& ctx)
        : ctx_(ctx)
    {
    }

    // The entry point for the loop
    bool process(const DupGroup& group, size_t groupIdx, size_t totalGroups)
    {
        auto flow = Flow::Retry;

        updateProgress(groupIdx, totalGroups);

        while (flow == Flow::Retry)
        {
            categorizeFiles(group.entries);

            // Safety: If every file is in a "DeleteFrom" path, we must treat them
            // as selective to avoid deleting the entire group by accident.
            if (selective_.empty())
            {
                selective_ = std::move(autoDelete_);
                autoDelete_.clear();
            }
            else
            {
                // Delete the "unwanted" ones immediately, keeping the "selective" ones
                // for review
                deleteFiles(ctx_.strategy(), autoDelete_);
            }

            flow = handleReview(group);
        }

        return flow != Flow::Quit;
    }

private:
    void updateProgress(size_t current, size_t total)
    {
        ctx_.progress().update([&](auto& os) {
            os << "Processing group " << current << " of " << total << '\n';
        });
    }

    void categorizeFiles(const std::vector<DupEntry>& entries)
    {
        autoDelete_.clear();
        selective_.clear();
        for (const auto& e : entries)
        {
            if (sensitiveToExternalEvents_ && !fs::exists(e.file))
            {
                continue;
            }
            if (ctx_.ignoredPaths().contains(e.file))
            {
                continue;
            }

            if (findPath(ctx_.deleteFromPaths().paths(), e.file.parent_path()))
            {
                autoDelete_.push_back(e.file);
            }
            else
            {
                selective_.push_back(e.file);
            }
        }
    }

    Flow handleReview(const DupGroup& group)
    {
        if (selective_.size() <= 1)
        {
            return Flow::Done;
        }

        ctx_.io().out() << "Size: " << group.entries.front().size
                        << " SHA256: " << group.entries.front().sha256 << '\n';

        std::ranges::sort(selective_);
        return deleteInteractively(selective_, ctx_);
    }
};

// The main function is now very clean
void deleteDuplicates(const IDuplicateGroups& duplicates, DeletionContext& ctx)
{
    GroupProcessor processor {ctx};
    size_t total = duplicates.numGroups();

    duplicates.enumGroups([&, i = 0ULL](const DupGroup& group) mutable {
        return processor.process(group, ++i, total);
    });
}

} // namespace tools::dups
