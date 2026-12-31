#pragma once

#include <functional>
#include <filesystem>
#include <vector>
#include <string>
#include <limits>

namespace fs = std::filesystem;

namespace tools::dups {

struct DupEntry
{
    fs::path file;
    size_t size {};
    std::string sha256;
};

struct DupGroup
{
    size_t groupId {};
    std::vector<DupEntry> entries;
};

struct Options
{
    size_t minSizeBytes {};
    size_t maxSizeBytes {std::numeric_limits<size_t>::max()};
    unsigned threads {}; // threads hashing the files, 0 uses all CPUs
};

enum class Stage : uint8_t
{
    Scan,      // looking for files
    Prepare,   // reading file sizes
    Screen,    // hashing the beginning of the files
    Calculate, // hashing the full files
};

/// What is done so far in a single stage of the detection
struct StageInfo
{
    Stage stage {};
    size_t files {};
    size_t totalFiles {}; // not known while scanning
    size_t bytes {};      // used only by the stage hashing the full files
    size_t totalBytes {};
};

using FileCallback = std::function<void(const fs::path&)>;
using DupGroupCallback = std::function<bool(const DupGroup&)>;
using ProgressCallback = std::function<void(const StageInfo&)>;

extern const ProgressCallback& defaultProgressCallback;

class IDuplicateDetector
{
public:
    virtual ~IDuplicateDetector() = default;

    virtual void detect(const Options& opts,
                        const ProgressCallback& cb = defaultProgressCallback) = 0;
};


class IDuplicateGroups
{
public:
    virtual ~IDuplicateGroups() = default;

    virtual size_t numGroups() const noexcept = 0;

    virtual void enumGroups(const DupGroupCallback& cb) const = 0;
};


class IDuplicateFiles
{
public:
    virtual ~IDuplicateFiles() = default;

    virtual void addFile(const fs::path& path) = 0;

    virtual size_t numFiles() const noexcept = 0;

    virtual void enumFiles(const FileCallback& cb) const = 0;
};


} // namespace tools::dups
