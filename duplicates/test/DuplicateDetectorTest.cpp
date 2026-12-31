#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <duplicates/Ansi.h>
#include <duplicates/DuplicateDetector.h>
#include <duplicates/Utils.h>
#include <core/utils/File.h>
#include <core/utils/StopWatch.h>
#include <core/utils/Str.h>
#include <core/utils/Sys.h>

#include <algorithm>
#include <cstddef>
#include <limits>
#include <map>
#include <queue>
#include <set>
#include <thread>
#include <unordered_map>
#include "duplicates/IDuplicates.h"
#include "duplicates/Progress.h"
#include <format>

using testing::MockFunction;
using testing::Return;
using namespace core;

namespace tools::dups {
namespace {

// AddressSanitizer wraps every allocation with redzones and defers frees into
// a quarantine, inflating RSS well past what a plain allocator would use for
// the same workload -- so the tight memory budget below isn't meaningful
// under ASan and would fail regardless of real efficiency.
#if defined(__SANITIZE_ADDRESS__)
constexpr bool kAsanEnabled = true;
#elif defined(__has_feature)
    #if __has_feature(address_sanitizer)
constexpr bool kAsanEnabled = true;
    #else
constexpr bool kAsanEnabled = false;
    #endif
#else
constexpr bool kAsanEnabled = false;
#endif

using GenFileCb = std::function<void(const fs::path&)>;
void generateFiles(size_t numFiles,
                   size_t filesPerLevel,
                   size_t dirsPerLevel,
                   const GenFileCb& cb)
{
    std::queue<fs::path> dirs;
    dirs.emplace("top");

    while (true)
    {
        if (dirs.empty())
        {
            break;
        }

        const fs::path& dir = dirs.front();

        for (size_t i = 0; i < dirsPerLevel; ++i)
        {
            fs::path subdir = dir / std::format("subdir-{}", i);
            dirs.emplace(subdir);
        }

        for (size_t i = 0; i < filesPerLevel; ++i)
        {
            fs::path file = dir / std::format("file-{}.txt", i);
            cb(file);

            if (--numFiles == 0)
            {
                return;
            }
        }

        dirs.pop();
    }
}

using FileDataMap = std::unordered_map<fs::path, std::string>;

FileDataMap getTestFiles(const fs::path& dir)
{
    /** File structure defined below:
     *
     * u/
     *    m/
     *       l/
     *          f1
     *          ф2
     *          ֆ3
     *    f1-dup1
     *    f1-dup2
     *    f2-dup1
     * f1-dup3
     * f2-dup2
     * f3-dup1
     * f4-uniq
     */

    return {{dir / "u/m/l/f1", "1"},
            {dir / u8"u/m/l/ф2", "22"},  // <- unicode filename
            {dir / u8"u/m/l/ֆ3", "333"}, // <- unicode filename
            {dir / "u/m/f1-dup1", "1"},
            {dir / "u/m/f1-dup2", "1"},
            {dir / "u/m/f2-dup1", "22"},
            {dir / "u/f1-dup3", "1"},
            {dir / "u/f2-dup2", "22"},
            {dir / "u/f3-dup1", "333"},
            {dir / "u/f4-uniq", "4444"}};
}

void createFiles(const FileDataMap& files)
{
    for (const auto& [file, content] : files)
    {
        fs::create_directories(file.parent_path());
        file::write(file, content);
    }
}

void addFiles(const FileDataMap& files, DuplicateDetector& dd)
{
    for (const auto& [file, _] : files)
    {
        dd.addFile(file);
    }
}

} // namespace

TEST(DuplicateDetectorTest, AddFiles)
{
    DuplicateDetector dd;

    // These paths doesn't have to be existing files
    std::unordered_map<fs::path, bool> files {{"/a/b/c.txt", false},
                                              {"/a/d", false},
                                              {"/e/.f", false}};

    EXPECT_EQ(0, dd.numFiles());

    for (const auto& [path, seen] : files)
    {
        const auto numFiles = dd.numFiles();
        dd.addFile(path);
        EXPECT_EQ(numFiles + 1, dd.numFiles());

        // An extra call with an existing path has no side effect
        dd.addFile(path);
        EXPECT_EQ(numFiles + 1, dd.numFiles());

        EXPECT_FALSE(seen);
    }

    EXPECT_EQ(files.size(), dd.numFiles());
    MockFunction<void(const fs::path&)> fileCb;

    // Expect that each file is enumerated exactly once
    EXPECT_CALL(fileCb, Call(testing::_))
        .Times(static_cast<int>(files.size()))
        .WillRepeatedly([&files](const fs::path& p) {
            auto it = files.find(p);
            ASSERT_TRUE(it != files.end());

            auto& [file, seen] = *files.find(p);
            EXPECT_EQ(file, p);
            EXPECT_FALSE(seen);
            seen = true;
        });

    dd.enumFiles([&fileCb](const fs::path& p) {
        fileCb.Call(p);
    });
}


TEST(DuplicateDetectorTest, DetectDuplicates)
{
    file::TempDir data("dups");
    DuplicateDetector dd;
    IDuplicateDetector& idd = dd;
    Options opts;

    const auto files = getTestFiles(data.path());
    createFiles(files);
    addFiles(files, dd);

    EXPECT_EQ(files.size(), dd.numFiles());
    MockFunction<void(const DupGroup&)> dupCb;

    // Expect no duplicates before detection
    EXPECT_CALL(dupCb, Call(testing::_)).Times(0);
    dd.enumGroups([&dupCb](const DupGroup& grp) {
        dupCb.Call(grp);
        return true;
    });

    // Expect 3 duplicate group after detection, each with at least 2 entries
    size_t lastGroupSize = std::numeric_limits<size_t>::max();
    EXPECT_CALL(dupCb, Call(testing::_))
        .Times(3)
        .WillRepeatedly([&lastGroupSize](const DupGroup& grp) {
            ASSERT_GE(grp.entries.size(), 2);
            const auto& first = grp.entries.front();

            // Large entries enumerated first
            EXPECT_LE(first.size, lastGroupSize);
            lastGroupSize = first.size;
        });

    idd.detect(opts);
    dd.enumGroups([&dupCb](const DupGroup& grp) {
        dupCb.Call(grp);
        return true;
    });
}


TEST(DuplicateDetectorTest, HardLinksAreNotReportedAsDuplicates)
{
    file::TempDir data("dups-hardlink");
    const auto original = data.path() / "original.bin";
    const auto link = data.path() / "hardlink.bin";

    file::write(original, "identical content");
    fs::create_hard_link(original, link);

    DuplicateDetector dd;
    dd.addFile(original);
    dd.addFile(link);
    dd.detect(Options {}, defaultProgressCallback);

    // Two paths, one physical file: nothing to offer for deletion.
    EXPECT_EQ(dd.numGroups(), 0U);

    size_t groups = 0;
    dd.enumGroups([&groups](const DupGroup&) {
        ++groups;
        return true;
    });
    EXPECT_EQ(groups, 0U);
}

TEST(DuplicateDetectorTest, HardLinkCollapsedButRealDuplicateKept)
{
    file::TempDir data("dups-hardlink-mix");
    const auto a = data.path() / "a.bin";
    const auto b = data.path() / "b.bin";         // genuine separate copy of a
    const auto link = data.path() / "a-link.bin"; // hard link to a

    file::write(a, "same bytes");
    file::write(b, "same bytes");
    fs::create_hard_link(a, link);

    DuplicateDetector dd;
    dd.addFile(a);
    dd.addFile(b);
    dd.addFile(link);
    dd.detect(Options {}, defaultProgressCallback);

    ASSERT_EQ(dd.numGroups(), 1U);

    std::vector<fs::path> reported;
    dd.enumGroups([&reported](const DupGroup& grp) {
        for (const auto& e : grp.entries)
        {
            reported.push_back(e.file);
        }
        return true;
    });

    // One representative of the {a, a-link} pair plus b => exactly two files.
    ASSERT_EQ(reported.size(), 2U);
    EXPECT_NE(std::ranges::find(reported, b), reported.end());

    const bool hasA = std::ranges::find(reported, a) != reported.end();
    const bool hasLink = std::ranges::find(reported, link) != reported.end();
    EXPECT_FALSE(hasA && hasLink); // the two hard links must not both appear
}

TEST(DuplicateDetectorTest, ProgressiveHashingSeparatesSameSizeFiles)
{
    file::TempDir data("dups-progressive");

    // Mirrors PREFIX_BYTES, the screening prefix length in DuplicateDetector.
    constexpr size_t prefix = size_t {16} * 1024;
    constexpr size_t tail = size_t {8} * 1024;
    const std::string common(prefix, 'A');

    // All six files share one size, so they land in the same size bucket and
    // travel the full screen-then-confirm path together.
    const auto write = [&](std::string_view name, const std::string& body) {
        const auto p = data.path() / name;
        file::write(p, body);
        return p;
    };

    // True duplicates: identical well beyond the screening prefix.
    const std::string dupBody = common + std::string(tail, 'B');
    const auto dupA = write("dupA.bin", dupBody);
    const auto dupB = write("dupB.bin", dupBody);

    // Same size and same prefix, differing only in the tail: the cheap prefix
    // pass cannot tell them apart - only the full hash must.
    const auto tailA = write("tailA.bin", common + std::string(tail, 'X'));
    const auto tailB = write("tailB.bin", common + std::string(tail, 'Y'));

    // Same size, differing within the screening prefix: excluded by stage A.
    const auto headA =
        write("headA.bin", std::string(prefix, 'P') + std::string(tail, 'B'));
    const auto headB =
        write("headB.bin", std::string(prefix, 'Q') + std::string(tail, 'B'));

    DuplicateDetector dd;
    for (const auto& p : {dupA, dupB, tailA, tailB, headA, headB})
    {
        dd.addFile(p);
    }
    dd.detect(Options {}, defaultProgressCallback);

    // Only the genuinely identical pair survives both stages.
    ASSERT_EQ(dd.numGroups(), 1U);

    std::vector<fs::path> reported;
    dd.enumGroups([&reported](const DupGroup& grp) {
        for (const auto& e : grp.entries)
        {
            reported.push_back(e.file);
        }
        return true;
    });

    ASSERT_EQ(reported.size(), 2U);
    EXPECT_NE(std::ranges::find(reported, dupA), reported.end());
    EXPECT_NE(std::ranges::find(reported, dupB), reported.end());
}

TEST(DuplicateDetectorTest, MetricsThresholds)
{
    const auto startMem = sys::currentProcessMemoryUsage();

    constexpr size_t numFiles = 50'000;
    constexpr size_t filesPerLevel = 10;
    constexpr size_t dirsPerLevel = 2;

    StopWatch sw;
    DuplicateDetector detector;
    generateFiles(numFiles,
                  filesPerLevel,
                  dirsPerLevel,
                  [&detector](const fs::path& file) {
                      detector.addFile(file);
                  });

    EXPECT_EQ(detector.numFiles(), numFiles);
#ifdef _WIN32
    // On windows, unordered_map size if bigger resulting to difference
    EXPECT_LE(sizeof(Node), 160);
#else
    EXPECT_LE(sizeof(Node), 120);
#endif

    const auto endMem = sys::currentProcessMemoryUsage();
    if (!kAsanEnabled)
    {
#ifdef _WIN32
        EXPECT_LE(endMem - startMem, 64 * 1024 * 1024);
#else
        EXPECT_LE(endMem - startMem, 34 * 1024 * 1024);
#endif
    }
}

TEST(DuplicateDetectorTest, Progress)
{
    std::ostringstream oss;
    Progress progress(&oss, std::chrono::milliseconds(0));
    size_t totalCalls = 0;

    for (int i = 1; i <= 3; ++i)
    {
        progress.update([i, &totalCalls](std::ostream& os) {
            os << "Test progress " << i;
            ++totalCalls;
        });
    }

    EXPECT_EQ(totalCalls, 3);
    // Each line is cut to the terminal width and erases the rest of the previous one
    const auto line = [](int i) {
        return std::format("{}Test progress {}{}{}\r",
                           ansi::WRAP_OFF,
                           i,
                           ansi::WRAP_ON,
                           ansi::ERASE_TO_LINE_END);
    };
    EXPECT_EQ(oss.str(), line(1) + line(2) + line(3));

    progress.setFrequency(std::chrono::milliseconds(100));
    oss.str("");

    progress.update([&totalCalls](std::ostream& os) {
        os << "This should not be called";
        ++totalCalls;
    });

    EXPECT_EQ(totalCalls, 3);
    EXPECT_EQ(oss.str(), "");

    // The final state is displayed regardless of the frequency
    progress.finish([](std::ostream& os) {
        os << "Done";
    });
    EXPECT_EQ(oss.str(), std::format("Done{}\n", ansi::ERASE_TO_LINE_END));
}

TEST(DuplicateDetectorTest, EachStageReportsAllTheWork)
{
    file::TempDir data("dups-stages");
    constexpr size_t mb = 1024UL * 1024;

    // Same size but different start: ruled out by screening, never read in full
    for (char c = 'a'; c < 'f'; ++c)
    {
        file::write(data.path() / std::string(1, c), std::string(2 * mb, c));
    }
    file::write(data.path() / "big1", std::string(3 * mb, 'x'));
    file::write(data.path() / "big2", std::string(3 * mb, 'x'));
    file::write(data.path() / "small1", "small");
    file::write(data.path() / "small2", "small");

    DuplicateDetector dd;
    for (const auto& e : fs::directory_iterator(data.path()))
    {
        dd.addFile(e.path());
    }

    std::map<Stage, std::vector<StageInfo>> updates;
    dd.detect(Options {}, [&](const StageInfo& info) {
        updates[info.stage].push_back(info);
    });

    EXPECT_EQ(dd.numGroups(), 2U);
    for (const auto stage : {Stage::Prepare, Stage::Screen, Stage::Calculate})
    {
        ASSERT_FALSE(updates[stage].empty());
        EXPECT_TRUE(std::ranges::is_sorted(updates[stage], {}, &StageInfo::files));
        EXPECT_TRUE(std::ranges::is_sorted(updates[stage], {}, &StageInfo::bytes));

        const auto& last = updates[stage].back();
        EXPECT_EQ(last.files, last.totalFiles);
        EXPECT_EQ(last.bytes, last.totalBytes);
    }

    EXPECT_EQ(updates[Stage::Prepare].back().totalFiles, 9U);
    EXPECT_EQ(updates[Stage::Screen].back().totalFiles, 9U);

    // Only the duplicates are read in full, reporting while being read
    EXPECT_EQ(updates[Stage::Calculate].back().totalFiles, 4U);
    EXPECT_EQ(updates[Stage::Calculate].back().totalBytes, 6 * mb + 10);
    EXPECT_GT(updates[Stage::Calculate].size(), 8U);
}

TEST(DuplicateDetectorTest, StageCompletesWhenFilesCannotBeRead)
{
    file::TempDir data("dups-missing");
    DuplicateDetector dd;
    dd.addFile(data.path() / "missing1");
    dd.addFile(data.path() / "missing2");

    StageInfo last;
    dd.detect(Options {}, [&](const StageInfo& info) {
        last = info;
    });

    EXPECT_EQ(dd.numGroups(), 0U);
    EXPECT_EQ(last.stage, Stage::Screen);
    EXPECT_EQ(last.files, 2U);
    EXPECT_EQ(last.totalFiles, 2U);
}

TEST(DuplicateDetectorTest, EmptyFilesAreDuplicates)
{
    // There are no bytes to hash, so the progress has a total of zero
    file::TempDir data("dups-empty");
    file::write(data.path() / "a", "");
    file::write(data.path() / "b", "");

    DuplicateDetector dd;
    dd.addFile(data.path() / "a");
    dd.addFile(data.path() / "b");
    dd.detect(Options {}, defaultProgressCallback);

    EXPECT_EQ(dd.numGroups(), 1U);
}

TEST(DuplicateDetectorTest, SingleThreadHashesOnTheCallingThread)
{
    file::TempDir data("dups-threads");
    DuplicateDetector dd;
    for (int i = 0; i < 50; ++i)
    {
        const auto path = data.path() / std::to_string(i);
        file::write(path, "same content");
        dd.addFile(path);
    }

    std::set<std::thread::id> threads;
    dd.detect(Options {.threads = 1}, [&](const StageInfo&) {
        threads.insert(std::this_thread::get_id());
    });

    EXPECT_EQ(dd.numGroups(), 1U);
    EXPECT_EQ(threads, std::set {std::this_thread::get_id()});
}

} // namespace tools::dups
