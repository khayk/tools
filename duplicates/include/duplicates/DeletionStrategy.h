#pragma once

#include <duplicates/Journal.h>
#include <core/utils/Trash.h>

#include <filesystem>
#include <functional>
#include <string>

namespace fs = std::filesystem;

namespace tools::dups {

class IDeletionStrategy
{
public:
    virtual ~IDeletionStrategy() = default;

    virtual void remove(const fs::path& file) const = 0;

    /**
     * @brief What the user should know at the end, empty if there is nothing to tell.
     */
    virtual std::string notice() const
    {
        return {};
    }
};


class PermanentDelete : public IDeletionStrategy
{
public:
    void remove(const fs::path& file) const override;
};


/**
 * @brief Directory of a single run, named after the time it started. It is removed at
 *        the end if the run deleted nothing.
 */
class RunDir
{
    fs::path path_;

public:
    explicit RunDir(const fs::path& runsDir);
    ~RunDir();

    RunDir(const RunDir&) = delete;
    RunDir& operator=(const RunDir&) = delete;

    const fs::path& path() const noexcept;
};


/**
 * @brief Moves the files to the trash of their drive. The run directory holds only the
 *        journal.
 */
class TrashDelete : public IDeletionStrategy
{
public:
    using MoveToTrash = std::function<fs::path(const fs::path&)>;

    explicit TrashDelete(const fs::path& runsDir,
                         MoveToTrash moveToTrash = core::file::moveToTrash);

    void remove(const fs::path& file) const override;
    std::string notice() const override;

    const fs::path& runDir() const noexcept;

private:
    MoveToTrash moveToTrash_;
    RunDir runDir_;
    mutable JournalWriter journal_;
};


class BackupAndDelete : public IDeletionStrategy
{
    RunDir runDir_;
    mutable JournalWriter journal_;

public:
    explicit BackupAndDelete(const fs::path& backupDir);

    void remove(const fs::path& file) const override;

    const fs::path& journalFile() const;

    /**
     * @brief Directory holding this run's backups and journal. Unique per run so
     *        backups never overwrite those of earlier runs.
     */
    const fs::path& runDir() const noexcept;
};


class DryRunDelete : public IDeletionStrategy
{
public:
    void remove(const fs::path& file) const override;
};


} // namespace tools::dups