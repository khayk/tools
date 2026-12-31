#pragma once

#include <duplicates/DeletionStrategy.h>
#include <duplicates/DuplicateDetector.h>
#include <duplicates/Progress.h>
#include <duplicates/Config.h>
#include <duplicates/PathList.h>
#include <duplicates/Menu.h>
#include <cstdint>
#include <functional>
#include <filesystem>
#include <string>


namespace tools::dups {

enum class Purpose : uint8_t
{
    Ignored,
    KeepFrom,
    DeleteFrom
};

using IgnoredPaths = Paths<Purpose::Ignored>;
using KeepFromPaths = Paths<Purpose::KeepFrom>;
using DeleteFromPaths = Paths<Purpose::DeleteFrom>;

using DirOpener = std::function<void(const fs::path&)>;

/**
 * @brief Deletes files using the provided deletion strategy.
 *
 * @param strategy The deletion strategy to use.
 * @param files The vector of file paths to delete.
 */
void deleteFiles(const IDeletionStrategy& strategy, PathsVec& files);


/**
 * @brief Mutable path lists that evolve during the interactive deletion session.
 *        Kept separate so watchChanges can attach to a single, clearly-bounded
 *        object rather than to individual PathsSet references scattered inside
 *        DeletionContext.
 */
struct DeletionState
{
    IgnoredPaths ignored;
    KeepFromPaths keepFrom;
    DeleteFromPaths deleteFrom;
};

/**
 * @brief Context for duplication deletion process
 */
class DeletionContext
{
    const IDeletionStrategy& strategy_;
    Progress& progress_;
    StreamIO& io_;
    DeletionState& state_;
    DirOpener openDir_;
    bool rulesOnly_ {false};

public:
    /**
     * @brief Construct a new Deletion Context object
     *
     * @param strategy The deletion strategy to use
     * @param progress Progress reporter
     * @param io Menu input/output instance
     * @param state Mutable path lists for the session
     */
    DeletionContext(const IDeletionStrategy& strategy,
                    Progress& progress,
                    StreamIO& io,
                    DeletionState& state);

    const IDeletionStrategy& strategy() const noexcept;
    Progress& progress() noexcept;
    StreamIO& io() noexcept;
    IgnoredPaths& ignoredPaths() noexcept;
    KeepFromPaths& keepFromPaths() noexcept;
    DeleteFromPaths& deleteFromPaths() noexcept;

    void setDirOpener(DirOpener fn) noexcept;
    const DirOpener& dirOpener() const noexcept;

    /**
     * @brief Skip what the rules don't resolve instead of asking the user
     */
    void setRulesOnly(bool value) noexcept;
    bool rulesOnly() const noexcept;
};

enum class Flow : uint8_t
{
    Retry,
    Done,
    Skipped,
    Quit
};

/**
 * @brief Deletes files interactively, allowing the user to choose which files to
 * delete.
 *
 * @param files The vector of file paths to delete.
 * @param ctx Context for deletion process
 * @param details Lines describing the files, displayed when asking the user
 *
 * @return Done if the operation was successful,
           Retry if the user edited a list, so the group has to be processed again
           Skipped if the rules don't resolve the group and the user must not be asked
           Quit if the user selected quit
 */
Flow deleteInteractively(PathsVec& files,
                         DeletionContext& ctx,
                         const std::string& details = {});


/**
 * @brief Deletes duplicate files based on the provided config
 *
 * @param duplicates The groups of duplicates
 * @param ctx Context for deletion process
 */
void deleteDuplicates(const IDuplicateGroups& duplicates, DeletionContext& ctx);


/**
 * @brief Removes the directories of the deleted duplicates if they are left empty,
 * then their parents if they are empty too
 *
 * The directories to scan, keep from and delete from stay, because the next run with
 * the same settings needs them.
 *
 * @param duplicates The groups of duplicates, after the deletion
 * @param scanDirs The scanned directories
 * @param ctx Context for deletion process
 */
void removeEmptyDirs(const IDuplicateGroups& duplicates,
                     const PathsVec& scanDirs,
                     DeletionContext& ctx);

} // namespace tools::dups