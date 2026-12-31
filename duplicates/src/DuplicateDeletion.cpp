#include <duplicates/DuplicateDeletion.h>
#include <duplicates/DeletionStrategy.h>
#include <duplicates/Progress.h>
#include <duplicates/Menu.h>
#include <core/utils/Number.h>
#include <core/utils/File.h>
#include <core/utils/FmtExt.h>
#include <core/utils/Str.h>

#include <algorithm>
#include <iterator>
#include <regex>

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


// The user can write the same directory differently, e.g. "." or "photos/"
bool isAnyOf(const fs::path& dir, const auto& dirs)
{
    return std::ranges::any_of(dirs, [&dir](const auto& other) {
        std::error_code ec;
        return fs::equivalent(dir, other, ec);
    });
}

bool removeIfEmpty(const fs::path& dir)
{
    // Finder creates it in the directories it displays
    constexpr std::string_view finderFile = ".DS_Store";

    for (const auto& entry : fs::directory_iterator(dir))
    {
        if (entry.path().filename() != finderFile)
        {
            return false;
        }
    }

    fs::remove(dir / finderFile);
    fs::remove(dir);
    spdlog::info("Removed the empty directory: {}", dir);
    return true;
}

// The lists contradict each other about such a file, only the user can decide
bool isInBothLists(const fs::path& file, DeletionContext& ctx)
{
    const auto dir = file.parent_path();
    return findPath(ctx.keepFromPaths().paths(), dir) &&
           findPath(ctx.deleteFromPaths().paths(), dir);
}

// Returns true if `file` is next to `original` and its name differs only by a copy
// marker at the end: "name (1)", "name(1)", "name copy", "name_copy", "namecopy"
bool isCopyOf(const fs::path& original, const fs::path& file)
{
    if (file.parent_path() != original.parent_path() ||
        file.extension() != original.extension())
    {
        return false;
    }

    static const std::regex marker(R"( *(\(\d+\)|_?copy))");
    const auto originalName = core::file::path2s(original.stem());
    const auto name = core::file::path2s(file.stem());

    return name.starts_with(originalName) &&
           std::regex_match(name.substr(originalName.size()), marker);
}

template <typename Paths>
void displayPaths(const std::string_view desc, const Paths& paths, std::ostream& out)
{
    out << '\n' << desc << '\n';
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
    std::string menuLabel = std::format("({})  {}", key, title);

    menu.add(menuLabel, Matchers::Key(key), std::move(action));
}

void menuOption(Menu& menu, size_t count, Action action)
{
    menu.add("", Matchers::Range(1, static_cast<int>(count)), std::move(action));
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

// Numbers the paths. The directory they have in common is displayed only once, so it
// is easy to see how they differ.
std::string describePaths(const PathsVec& paths)
{
    const size_t maxVisible = 10;
    const auto width = core::num::digits(paths.size()) + 2;
    auto dir = paths.front().parent_path();

    while (dir.has_relative_path() &&
           !std::ranges::all_of(paths, [&dir](const auto& path) {
               return isWithin(dir, path.parent_path());
           }))
    {
        dir = dir.parent_path();
    }

    const bool hasCommonDir = dir.has_relative_path();
    std::string text = hasCommonDir ? core::file::path2s(dir / "") + "\n\n" : "\n";

    for (size_t i = 0; i < paths.size(); ++i)
    {
        if (i < maxVisible - 1 || i == paths.size() - 1)
        {
            const auto path =
                hasCommonDir ? paths[i].lexically_relative(dir) : paths[i];
            text += std::format("  {:>{}}  {}\n",
                                std::format("({})", i + 1),
                                width,
                                core::file::path2s(path));
        }
        else if (i == maxVisible - 1)
        {
            text += "  ...\n";
        }
    }

    return text;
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

    Menu menu(listName, describePaths(dirs));

    menuOption(menu, dirs.size(), [&](UserIO& io) {
        auto index = core::num::s2num<size_t>(io.currentPrompt());
        spdlog::info("Adding item: {}", dirs[index - 1]);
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
    const auto& input = paths.paths();
    std::copy(input.begin(), input.end(), std::back_inserter(dirs));

    Menu menu(listName, describePaths(dirs));

    menuOption(menu, paths.size(), [&](UserIO& io) {
        // Range matcher guarantees index is in [1, dirs.size()], so access is safe
        auto index = core::num::s2num<size_t>(io.currentPrompt());
        spdlog::info("Removing item: {}", dirs[index - 1]);
        paths.remove(dirs[index - 1]);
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

    // Leave the menu of the group too, the edited list may resolve it
    return io.run(menu) == Navigation::Quit ? Navigation::Quit : Navigation::Back;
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

// Keeps the original and deletes the others if all of them are clearly its copies
bool deduceTheOriginal(const IDeletionStrategy& strategy, PathsVec& files)
{
    if (files.size() < 2)
    {
        return false;
    }

    // Every copy has a longer name than the original
    auto original = std::ranges::min_element(files, {}, [](const auto& file) {
        return file.stem().native().size();
    });

    for (auto it = files.begin(); it != files.end(); ++it)
    {
        if (it != original && !isCopyOf(*original, *it))
        {
            return false;
        }
    }

    std::iter_swap(original, std::prev(files.end()));
    files.pop_back();
    deleteFiles(strategy, files);

    return true;
}

Flow deleteInteractively(PathsVec& files,
                         DeletionContext& ctx,
                         const std::string& details)
{
    const bool contradictory = std::ranges::any_of(files, [&ctx](const auto& file) {
        return isInBothLists(file, ctx);
    });

    // Try automatic resolution first: keep the only file from the keep paths, or
    // from name.txt, name(1).txt, name(2).txt ... only name.txt. Ask if in doubt.
    // @todo:hayk - if pattern emerges that tells we need to run various checks based
    // on different conditions, we might use template method design pattern to delegate
    // the decision to user defined logic
    if (!contradictory &&
        (deduceTheOneToKeep(ctx.strategy(), files, ctx.keepFromPaths()) ||
         deduceTheOriginal(ctx.strategy(), files)))
    {
        return Flow::Done;
    }

    if (ctx.rulesOnly())
    {
        return Flow::Skipped;
    }

    Menu menu("Which one do you want to keep?", details + describePaths(files));

    menuOption(menu, files.size(), [&](UserIO& io) {
        // User has chosen the number to KEEP.
        auto index = core::num::s2num<size_t>(io.currentPrompt());

        // Range matcher guarantees index is in [1, files.size()], so access is safe
        std::swap(files[index - 1], files.back());
        files.pop_back();
        deleteFiles(ctx.strategy(), files);
        return Navigation::Done;
    });

    menuOption(menu, "Ignore this group", 'i', [&](UserIO&) {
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

    menuOption(menu, "View keep/delete lists", 'v', [&](UserIO&) {
        ctx.io().printTitle("View keep/delete lists");
        displayPaths("Keep from paths:", ctx.keepFromPaths(), ctx.io().out());
        displayPaths("Delete from paths:", ctx.deleteFromPaths(), ctx.io().out());
        return Navigation::Continue;
    });

    auto navigation = ctx.io().run(menu, false);
    if (navigation == Navigation::Continue)
    {
        return Flow::Retry; // back from editing a list
    }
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

void DeletionContext::setRulesOnly(bool value) noexcept
{
    rulesOnly_ = value;
}

bool DeletionContext::rulesOnly() const noexcept
{
    return rulesOnly_;
}

class GroupProcessor
{
    DeletionContext& ctx_;
    bool sensitiveToExternalEvents_ = false;
    PathsVec autoDelete_;
    PathsVec selective_;
    size_t numSkipped_ = 0;

public:
    GroupProcessor(DeletionContext& ctx)
        : ctx_(ctx)
    {
    }

    // The entry point for the loop
    bool process(const DupGroup& group, size_t groupIdx, size_t totalGroups)
    {
        auto flow = Flow::Retry;
        auto entries = group.entries;

        updateProgress(groupIdx, totalGroups);

        while (flow == Flow::Retry)
        {
            categorizeFiles(entries);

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
                // for review. A retry must not offer to keep the deleted ones.
                const PathsSet deleted(autoDelete_.begin(), autoDelete_.end());
                std::erase_if(entries, [&deleted](const auto& e) {
                    return deleted.contains(e.file);
                });
                deleteFiles(ctx_.strategy(), autoDelete_);
            }

            flow = handleReview(group, groupIdx, totalGroups);
        }

        if (flow == Flow::Skipped)
        {
            ++numSkipped_;
        }

        return flow != Flow::Quit;
    }

    size_t numSkipped() const noexcept
    {
        return numSkipped_;
    }

private:
    void updateProgress(size_t current, size_t total)
    {
        ctx_.progress().update([&](auto& os) {
            os << "Processing group " << current << " of " << total;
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

            if (findPath(ctx_.deleteFromPaths().paths(), e.file.parent_path()) &&
                !isInBothLists(e.file, ctx_))
            {
                autoDelete_.push_back(e.file);
            }
            else
            {
                selective_.push_back(e.file);
            }
        }
    }

    Flow handleReview(const DupGroup& group, size_t groupIdx, size_t totalGroups)
    {
        if (selective_.size() <= 1)
        {
            return Flow::Done;
        }

        const auto size = core::str::humanizeBytes(group.entries.front().size);

        std::ranges::sort(selective_);
        return deleteInteractively(selective_,
                                   ctx_,
                                   std::format("Group {} of {} · {} copies, {} each\n",
                                               groupIdx,
                                               totalGroups,
                                               selective_.size(),
                                               size));
    }
};

// The main function is now very clean
void deleteDuplicates(const IDuplicateGroups& duplicates, DeletionContext& ctx)
{
    GroupProcessor processor {ctx};
    size_t total = duplicates.numGroups();
    size_t i = 0;

    duplicates.enumGroups([&](const DupGroup& group) {
        return processor.process(group, ++i, total);
    });

    ctx.progress().finish([&](auto& os) {
        os << "Finished at group " << i << " of " << total;
    });

    if (ctx.rulesOnly())
    {
        spdlog::info("Groups skipped, not resolved by the rules: {}",
                     processor.numSkipped());
    }
}

void removeEmptyDirs(const IDuplicateGroups& duplicates,
                     const PathsVec& scanDirs,
                     DeletionContext& ctx)
{
    const auto isInUse = [&](const fs::path& dir) {
        return isAnyOf(dir, scanDirs) || isAnyOf(dir, ctx.keepFromPaths().paths()) ||
               isAnyOf(dir, ctx.deleteFromPaths().paths());
    };

    duplicates.enumGroups([&](const DupGroup& group) {
        for (const auto& e : group.entries)
        {
            try
            {
                auto dir = fs::absolute(e.file).parent_path();

                // The directory may be already removed because of another file
                if (fs::exists(e.file) || !fs::exists(dir))
                {
                    continue;
                }

                while (!isInUse(dir) && removeIfEmpty(dir))
                {
                    dir = dir.parent_path();
                }
            }
            catch (const std::exception& ex)
            {
                spdlog::error(
                    "Error '{}' while removing the empty directories of '{}'",
                    ex.what(),
                    e.file);
            }
        }
        return true;
    });
}

} // namespace tools::dups
