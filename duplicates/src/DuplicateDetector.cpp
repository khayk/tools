#include <duplicates/DuplicateDetector.h>
#include <duplicates/Utils.h>
#include <core/utils/File.h>
#include <core/utils/Parallel.h>
#include <spdlog/spdlog.h>
#include <algorithm>
#include <map>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace tools::dups {
namespace {

// Same underlying type as DuplicateDetector::Nodes; usable from free helpers.
using NodeVec = std::vector<const Node*>;

// Bytes hashed by the screening pass. Distinct files almost always differ
// within their first few kilobytes, so a prefix hash rules them out before any
// full read.
constexpr std::size_t PREFIX_BYTES = std::size_t {16} * 1024;

// Combines the work done by several threads in a single stage.
class StageProgress
{
public:
    StageProgress(const StageInfo& info, const ProgressCallback& cb)
        : info_(info)
        , cb_(cb)
    {
    }

    void add(size_t files, size_t bytes)
    {
        const std::scoped_lock lock(mutex_);
        info_.files += files;
        info_.bytes += bytes;
        cb_(info_);
    }

private:
    StageInfo info_;
    const ProgressCallback& cb_;
    std::mutex mutex_;
};

// Hashes the files in parallel and returns, in the same order, only those having
// another file with the same size and hash. Files that can't be read are dropped.
//
// hashFn(node) returns the hash and must be thread-safe.
template <typename HashFn>
NodeVec keepSameHash(const NodeVec& files,
                     unsigned threads,
                     StageProgress& progress,
                     HashFn hashFn)
{
    std::vector<std::string> hashes(files.size());

    const auto hashFile = [&](size_t i) {
        try
        {
            hashes[i] = hashFn(files[i]);
        }
        catch (const std::exception& e)
        {
            spdlog::error("Skipping a file: {}", e.what());
        }
        progress.add(1, 0);
    };
    core::parallelFor(files.size(), hashFile, threads);

    std::map<std::pair<size_t, std::string_view>, size_t> counts;
    for (size_t i = 0; i < files.size(); ++i)
    {
        ++counts[{files[i]->size(), hashes[i]}];
    }

    NodeVec same;
    for (size_t i = 0; i < files.size(); ++i)
    {
        if (!hashes[i].empty() && counts[{files[i]->size(), hashes[i]}] > 1)
        {
            same.push_back(files[i]);
        }
    }

    return same;
}

} // namespace

const ProgressCallback& defaultProgressCallback = [](const StageInfo&) {};

DuplicateDetector::DuplicateDetector()
{
    reset();
}

void DuplicateDetector::addFile(const fs::path& path)
{
    Node* node = root_.get();

    for (const auto& p : path)
    {
        auto [it, _] = names_.insert(p);
        node = node->addChild(*it);
    }
}

size_t DuplicateDetector::numFiles() const noexcept
{
    return !root_->leaf() ? root_->leafsCount() : 0;
}

size_t DuplicateDetector::numGroups() const noexcept
{
    return grps_.size();
}

void DuplicateDetector::detect(const Options& opts, const ProgressCallback& cb)
{
    grps_.clear();

    const size_t totalFiles = numFiles();

    if (totalFiles == 0)
    {
        return;
    }

    StageProgress reading({.stage = Stage::Prepare, .totalFiles = totalFiles}, cb);
    root_->update([&reading](const Node*) {
        reading.add(1, 0);
    });

    // bySize is a transient size index: files of differing size can never be
    // duplicates, so size grouping cheaply narrows down the hashing candidates.
    // It is intentionally local - grps_ is the single source of truth for groups.
    MapBySize bySize = groupBySize(opts);

    pruneUniqueSizes(bySize);

    buildHashGroups(bySize, opts.threads, cb);

    collapseHardLinks();
}

DuplicateDetector::MapBySize DuplicateDetector::groupBySize(const Options& opts) const
{
    MapBySize bySize;

    root_->enumLeafs([&opts, &bySize](Node* node) {
        if (node->size() < opts.minSizeBytes || node->size() > opts.maxSizeBytes)
        {
            return;
        }

        bySize[node->size()].push_back(node);
    });

    return bySize;
}

void DuplicateDetector::pruneUniqueSizes(MapBySize& bySize)
{
    // Files with a unique size can be quickly excluded
    std::erase_if(bySize, [](const auto& vt) {
        return vt.second.size() < 2;
    });
}

void DuplicateDetector::buildHashGroups(const MapBySize& bySize,
                                        unsigned threads,
                                        const ProgressCallback& cb)
{
    Nodes files;
    for (const auto& [size, nodes] : bySize)
    {
        files.insert(files.end(), nodes.begin(), nodes.end());
    }

    // Stage A: cheap prefix screening. Files that differ within their first
    // PREFIX_BYTES are ruled out here without ever being read in full - the
    // decisive win for large media that merely share a size. The reads are equally
    // small, so progress counts files.
    StageProgress screening({.stage = Stage::Screen, .totalFiles = files.size()}, cb);
    files = keepSameHash(files, threads, screening, [](const Node* node) {
        return node->prefixSha256(PREFIX_BYTES);
    });

    // Stage B: authoritative full-file SHA-256 on the survivors, progress counts
    // the bytes read as well.
    size_t totalBytes = 0;
    for (const Node* node : files)
    {
        totalBytes += node->size();
    }

    StageProgress hashing({.stage = Stage::Calculate,
                           .totalFiles = files.size(),
                           .totalBytes = totalBytes},
                          cb);
    files = keepSameHash(files, threads, hashing, [&](const Node* node) {
        return node->sha256([&](size_t bytes) {
            hashing.add(0, bytes);
        });
    });

    // The survivors are confirmed duplicates. Their hashes are cached by now, the
    // keys refer to the stable sha256_ of the first node in each group.
    for (const Node* node : files)
    {
        grps_[node->sha256()].push_back(node);
    }
}

void DuplicateDetector::collapseHardLinks()
{
    // Hard links to the same physical file (same device + inode) share storage,
    // so "deleting" one reclaims nothing and only confuses the user. Within each
    // group keep a single representative per physical file, then drop any group
    // left with fewer than two distinct files - it is no longer a duplicate.
    std::erase_if(grps_, [](auto& kv) {
        Nodes& nodes = kv.second;
        std::unordered_set<core::file::FileId> seen;

        auto last = std::remove_if(nodes.begin(), nodes.end(), [&](const Node* node) {
            const auto id = core::file::fileId(node->fullPath());
            if (!id)
            {
                return false; // identity unknown: keep, treat as distinct
            }
            return !seen.insert(*id).second;
        });
        nodes.erase(last, nodes.end());

        return nodes.size() < 2;
    });
}

void DuplicateDetector::reset()
{
    grps_.clear();
    names_.clear();
    names_.emplace();
    root_ = std::make_unique<Node>(&(*names_.begin()));
}

void DuplicateDetector::enumFiles(const FileCallback& cb) const
{
    fs::path p;

    root_->enumLeafs([&p, cb](const Node* const node) {
        node->fullPath(p);
        cb(p);
    });
}

void DuplicateDetector::enumGroups(const DupGroupCallback& cb) const
{
    // grps_ is hash-keyed and therefore unordered; present the groups with the
    // largest files first, the order callers rely on.
    std::vector<const Nodes*> ordered;
    ordered.reserve(grps_.size());

    for (const auto& [sha, nodes] : grps_)
    {
        ordered.push_back(&nodes);
    }

    std::ranges::sort(ordered, [](const Nodes* a, const Nodes* b) {
        return a->front()->size() > b->front()->size();
    });

    DupGroup group;
    size_t duplicates = 0;

    for (const Nodes* nodes : ordered)
    {
        group.groupId = ++duplicates;
        group.entries.clear();

        for (const auto* i : *nodes)
        {
            group.entries.emplace_back();
            DupEntry& e = group.entries.back();

            i->fullPath(e.file);
            e.size = i->size();
            e.sha256 = i->sha256();
        }

        // Stop enumeration if the callback returns false
        if (!cb(group))
        {
            return;
        }
    }
}

const Node* DuplicateDetector::root() const
{
    return root_.get();
}

} // namespace tools::dups
