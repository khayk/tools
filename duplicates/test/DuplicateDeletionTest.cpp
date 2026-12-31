#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <duplicates/DuplicateDeletion.h>
#include <duplicates/DeletionStrategy.h>
#include <duplicates/Progress.h>
#include <duplicates/Menu.h>
#include <duplicates/Preset.h>
#include <core/utils/File.h>
#include <core/utils/Log.h>
#include <core/utils/LogCapture.h>

#include <chrono>
#include <filesystem>

using testing::MockFunction;
using testing::Return;

namespace tools::dups {

using namespace core;
using utl::LogCaptureSt;
using utl::MuteLogger;

namespace {

class MockDelete : public IDeletionStrategy
{
public:
    MOCK_METHOD(void, remove, (const fs::path&), (const, override));
};


class MockDuplicateGroups : public IDuplicateGroups
{
public:
    MOCK_METHOD((size_t), numGroups, (), (const, noexcept, override));
    MOCK_METHOD((void), enumGroups, (const DupGroupCallback&), (const, override));
};

void emulateDupGroups(const std::vector<PathsVec>& groupVec,
                      const DupGroupCallback& cb)
{
    DupGroup group;
    std::vector<DupEntry> entries;

    for (const auto& grp : groupVec)
    {
        entries.clear();
        for (const auto& p : grp)
        {
            entries.emplace_back(p, 0, "n/a");
        }

        group.groupId = 0; // doesn't matter while emulating
        group.entries = entries;

        cb(group);
    }
}

} // namespace

class DuplicateDeletionTest : public ::testing::Test
{
protected:
    MockDelete strategy;
    std::ostringstream out;
    std::istringstream in;
    Progress progress {nullptr};
    StreamIO sio {out, in};
    DeletionState state;
    DeletionContext ctx {strategy, progress, sio, state};
};

TEST_F(DuplicateDeletionTest, DeleteFiles)
{
    PathsVec files {"file1.txt", "file2.txt", "file3.txt"};
    PathsVec deleted;

    EXPECT_CALL(strategy, remove(testing::_))
        .Times(static_cast<int>(files.size()))
        .WillRepeatedly([&deleted](const fs::path& p) {
            deleted.push_back(p);
        });

    EXPECT_NO_THROW(deleteFiles(strategy, files));
    EXPECT_TRUE(files.empty());
    EXPECT_EQ(deleted.size(), 3);
    EXPECT_EQ(deleted[0], "file1.txt");
    EXPECT_EQ(deleted[1], "file2.txt");
    EXPECT_EQ(deleted[2], "file3.txt");
}

TEST_F(DuplicateDeletionTest, DeleteFilesException)
{
    LogCaptureSt capture;
    PathsVec files {"file1.txt", "file2.txt", "file3.txt"};

    EXPECT_CALL(strategy, remove(testing::_))
        .Times(static_cast<int>(files.size()))
        .WillOnce(testing::Throw(std::runtime_error("Deletion error")))
        .WillRepeatedly(testing::Return());

    EXPECT_NO_THROW(deleteFiles(strategy, files));
    EXPECT_TRUE(capture.count() > 0);
    EXPECT_TRUE(
        capture.contains("Error 'Deletion error' while deleting file 'file1.txt'"));
}


TEST_F(DuplicateDeletionTest, DeleteFilesInteractively_KeepSecond)
{
    PathsVec files {"file1.txt", "file2.txt", "file3.txt"};
    PathsVec deleted;

    EXPECT_CALL(strategy, remove(testing::_))
        .Times(2)
        .WillRepeatedly([&deleted](const fs::path& p) {
            deleted.push_back(p);
        });

    in.str("2\n"); // Simulate user input to keep the second file

    EXPECT_EQ(deleteInteractively(files, ctx), Flow::Done);
    EXPECT_TRUE(ctx.ignoredPaths().empty());
    ASSERT_TRUE(files.empty());
    ASSERT_EQ(deleted.size(), 2);
    ASSERT_EQ(deleted[0], "file1.txt");
    ASSERT_EQ(deleted[1], "file3.txt");
}


TEST_F(DuplicateDeletionTest, DeleteFilesInteractively_KeepPaths_OneMatch)
{
    PathsVec files {"keep/file1.txt", "file2.txt", "file3.txt"};
    PathsVec deleted;

    ctx.keepFromPaths().add(fs::path {"keep"});

    EXPECT_CALL(strategy, remove(testing::_))
        .Times(2)
        .WillRepeatedly([&deleted](const fs::path& p) {
            deleted.push_back(p);
        });

    // No user input should be needed, as keep path will resolve

    EXPECT_EQ(deleteInteractively(files, ctx), Flow::Done);
    EXPECT_TRUE(ctx.ignoredPaths().empty());
    ASSERT_TRUE(files.empty());
    ASSERT_EQ(deleted.size(), 2);
    ASSERT_EQ(deleted[0], "file3.txt");
    ASSERT_EQ(deleted[1], "file2.txt");
}


TEST_F(DuplicateDeletionTest, DeleteFilesInteractively_KeepPaths_MultipleMatches)
{
    PathsVec files {"keep/file1.txt", "keep/file2.txt", "file3.txt"};
    PathsVec deleted;

    ctx.keepFromPaths().add(fs::path {"keep"});

    EXPECT_CALL(strategy, remove(testing::_))
        .Times(2)
        .WillRepeatedly([&deleted](const fs::path& p) {
            deleted.push_back(p);
        });

    in.str("3\n"); // User instruct to keep file3.txt

    EXPECT_EQ(deleteInteractively(files, ctx), Flow::Done);
    EXPECT_TRUE(ctx.ignoredPaths().empty());
    ASSERT_TRUE(files.empty());
    ASSERT_EQ(deleted.size(), 2);
    ASSERT_EQ(deleted[0], "keep/file1.txt");
    ASSERT_EQ(deleted[1], "keep/file2.txt");
}


TEST_F(DuplicateDeletionTest, NamedAsCopies_NumberedSuffix_KeepsOriginal)
{
    // file.txt is the original; (1) and (2) copies must be deleted automatically
    PathsVec files {"file.txt", "file (1).txt", "file (2).txt"};

    EXPECT_CALL(strategy, remove(fs::path("file (1).txt"))).Times(1);
    EXPECT_CALL(strategy, remove(fs::path("file (2).txt"))).Times(1);

    EXPECT_EQ(deleteInteractively(files, ctx), Flow::Done);
    EXPECT_TRUE(files.empty());
}

TEST_F(DuplicateDeletionTest, NamedAsCopies_OriginalNotFirst_KeepsOriginal)
{
    // Original (shortest stem) is in the middle; function must still identify it
    PathsVec files {"file (1).txt", "file.txt", "file (2).txt"};

    EXPECT_CALL(strategy, remove(fs::path("file (1).txt"))).Times(1);
    EXPECT_CALL(strategy, remove(fs::path("file (2).txt"))).Times(1);

    EXPECT_EQ(deleteInteractively(files, ctx), Flow::Done);
    EXPECT_TRUE(files.empty());
}

TEST_F(DuplicateDeletionTest, NamedAsCopies_UnderscoreCopySuffix_KeepsOriginal)
{
    // _copy suffix must be recognised and the copy deleted
    PathsVec files {"document.txt", "document_copy.txt"};

    EXPECT_CALL(strategy, remove(fs::path("document_copy.txt"))).Times(1);

    EXPECT_EQ(deleteInteractively(files, ctx), Flow::Done);
    EXPECT_TRUE(files.empty());
}

TEST_F(DuplicateDeletionTest, NamedAsCopies_CopySuffix_KeepsOriginal)
{
    // bare "copy" suffix (no underscore) must also be recognised
    PathsVec files {"file.txt", "filecopy.txt"};

    EXPECT_CALL(strategy, remove(fs::path("filecopy.txt"))).Times(1);

    EXPECT_EQ(deleteInteractively(files, ctx), Flow::Done);
    EXPECT_TRUE(files.empty());
}

TEST_F(DuplicateDeletionTest, NamedAsCopies_UnrelatedNames_FallsThrough)
{
    // Different base names — pattern not recognised, interactive menu shown instead
    MuteLogger mute;
    PathsVec files {"file1.txt", "file2.txt"};

    EXPECT_CALL(strategy, remove(testing::_)).Times(0);

    in.str("q\n");
    EXPECT_EQ(deleteInteractively(files, ctx), Flow::Quit);
    EXPECT_EQ(files.size(), 2);
}

TEST_F(DuplicateDeletionTest, NamedAsCopies_AsksIfInDoubt)
{
    MuteLogger mute;
    EXPECT_CALL(strategy, remove(testing::_)).Times(0);

    const std::vector<PathsVec> groups {
        // The same name in different directories
        {"2017/photo.jpg", "Album/photo.jpg", "Backup/photo.jpg"},
        // A copy in another directory
        {"Work/doc.txt", "Private/doc (1).txt"},
        // Different extensions
        {"scan.jpg", "scan.png"},
        // The name has more than a copy marker
        {"IMG.jpg", "IMG vacation (2).jpg"},
        // Only one of the others is a copy
        {"file.txt", "file (1).txt", "other.txt"},
        // The original is not among the files
        {"file (1).txt", "file (2).txt"}};

    for (auto files : groups)
    {
        SCOPED_TRACE(files.front().string());
        const auto count = files.size();

        in.clear();
        in.str("q\n");
        EXPECT_EQ(deleteInteractively(files, ctx), Flow::Quit);
        EXPECT_EQ(files.size(), count);
    }
}

TEST_F(DuplicateDeletionTest, DeleteFilesInteractively_ConsecutiveCalls)
{
    PathsVec files {"file1.txt", "file2.txt", "file3.txt"};
    PathsVec filesCopy = files;

    // 2 calls per deleteInteractively call
    EXPECT_CALL(strategy, remove(testing::_))
        .Times(4)
        .WillRepeatedly([](const fs::path& p) {
            EXPECT_TRUE(p.string() != "file1.txt");
        });

    in.str("1\n1\n"); // Keeps the first file during each call

    EXPECT_EQ(deleteInteractively(files, ctx), Flow::Done);
    EXPECT_EQ(deleteInteractively(filesCopy, ctx), Flow::Done);
    EXPECT_TRUE(ctx.ignoredPaths().empty());
    ASSERT_TRUE(files.empty());
    ASSERT_TRUE(filesCopy.empty());
}

TEST_F(DuplicateDeletionTest, DeleteFilesInteractively_IgnoreGroup)
{
    MuteLogger mute;
    PathsVec files {"file1.txt", "file2.txt", "file3.txt"};

    EXPECT_CALL(strategy, remove(testing::_)).Times(0);

    // A trailing "q" must remain unread: ignoring resolves the group, so the
    // menu must not be shown (and prompt) again.
    in.str("i\nq\n");

    EXPECT_EQ(deleteInteractively(files, ctx), Flow::Done);
    std::string rest;
    std::getline(in, rest);
    EXPECT_EQ(rest, "q");
    ASSERT_EQ(files.size(), 3);
    ASSERT_EQ(ctx.ignoredPaths().size(), 3);
    EXPECT_TRUE(ctx.ignoredPaths().contains(files[0]));
    EXPECT_TRUE(ctx.ignoredPaths().contains(files[1]));
    EXPECT_TRUE(ctx.ignoredPaths().contains(files[2]));
}

TEST_F(DuplicateDeletionTest, DeleteFilesInteractively_InterruptDeletion)
{
    MuteLogger mute;
    PathsVec files {"file1.txt", "file2.txt"};

    EXPECT_CALL(strategy, remove(testing::_)).Times(0);

    in.str("q"); // Simulate user input to keep the second file

    EXPECT_EQ(deleteInteractively(files, ctx), Flow::Quit);
    ASSERT_EQ(files.size(), 2);
    ASSERT_EQ(ctx.ignoredPaths().size(), 0);
}

TEST_F(DuplicateDeletionTest, DeleteFilesInteractively_InvalidChoice)
{
    PathsVec files {"file1.txt"};

    EXPECT_CALL(strategy, remove(testing::_)).Times(0);

    in.str("4\nW\n"); // Invalid choice

    EXPECT_EQ(deleteInteractively(files, ctx), Flow::Quit);
    ASSERT_EQ(files.size(), 1);
    ASSERT_TRUE(ctx.ignoredPaths().empty());
    EXPECT_TRUE(!in); // input should be fully consumed
}

TEST_F(DuplicateDeletionTest, DeleteFilesInteractively_BadStream)
{
    MuteLogger mute;
    PathsVec files {"file1.txt"};

    EXPECT_CALL(strategy, remove(testing::_)).Times(0);

    EXPECT_EQ(deleteInteractively(files, ctx), Flow::Quit);
    ASSERT_EQ(files.size(), 1);
    ASSERT_TRUE(ctx.ignoredPaths().empty());
}


TEST_F(DuplicateDeletionTest, DeleteDuplicates_ExpectedFilesInSafeDirs)
{
    MockDuplicateGroups groups;

    ctx.deleteFromPaths().add(fs::path {"safeDir"});

    // Two groups, each with two files in safeDir
    std::vector<PathsVec> groupVec {
        {fs::path("origDir/file1.txt"), fs::path("safeDir/file2.txt")},
        {fs::path("origDir/file3.txt"), fs::path("safeDir/file4.txt")}};

    EXPECT_CALL(groups, numGroups()).Times(1);
    EXPECT_CALL(groups, enumGroups(testing::_))
        .WillOnce([&groupVec](const DupGroupCallback& cb) {
            emulateDupGroups(groupVec, cb);
        });

    // Only the second file in each group should be deleted
    EXPECT_CALL(strategy, remove(fs::path("safeDir/file2.txt"))).Times(1);
    EXPECT_CALL(strategy, remove(fs::path("safeDir/file4.txt"))).Times(1);

    deleteDuplicates(groups, ctx);
}

TEST_F(DuplicateDeletionTest, DeleteDuplicates_ExpectedFilesAllInSafeDirs)
{
    // For just one test let progress be alive
    std::ostringstream oss;
    progress.setStream(&oss);
    progress.setFrequency(std::chrono::milliseconds(0));

    MockDuplicateGroups groups;

    ctx.deleteFromPaths().add(fs::path {"safeDir"});

    // Two groups, each with two files in safeDir
    std::vector<PathsVec> groupVec {
        {fs::path("safeDir/file1.txt"), fs::path("safeDir/file2.txt")},
        {fs::path("safeDir/file3.txt"), fs::path("safeDir/file4.txt")}};

    EXPECT_CALL(groups, numGroups()).Times(1);
    EXPECT_CALL(groups, enumGroups(testing::_))
        .WillOnce([&groupVec](const DupGroupCallback& cb) {
            emulateDupGroups(groupVec, cb);
        });

    // Only the second file in each group should be deleted
    EXPECT_CALL(strategy, remove(fs::path("safeDir/file2.txt"))).Times(1);
    EXPECT_CALL(strategy, remove(fs::path("safeDir/file4.txt"))).Times(1);

    // Need to perform selection, as both candidates are from the directory to
    // delete from
    in.str("1\n1\n");

    deleteDuplicates(groups, ctx);

    EXPECT_FALSE(oss.str().empty());
}

TEST_F(DuplicateDeletionTest, DeleteDuplicates_AsksIfListsContradict)
{
    MuteLogger mute;
    MockDuplicateGroups groups;

    ctx.keepFromPaths().add(fs::path {"photos"});
    ctx.deleteFromPaths().add(fs::path {"photos/old"});
    ctx.deleteFromPaths().add(fs::path {"trash"});

    // photos/old is in both lists
    const std::vector<PathsVec> groupVec {{"misc/a.txt", "photos/old/a.txt"},
                                          {"photos/b.txt", "photos/old/b.txt"},
                                          {"photos/old/c.txt", "trash/c.txt"}};

    EXPECT_CALL(groups, numGroups()).Times(1);
    EXPECT_CALL(groups, enumGroups(testing::_))
        .WillOnce([&groupVec](const DupGroupCallback& cb) {
            emulateDupGroups(groupVec, cb);
        });

    // The user keeps the first file of the first two groups, the third one is clear
    EXPECT_CALL(strategy, remove(fs::path("photos/old/a.txt"))).Times(1);
    EXPECT_CALL(strategy, remove(fs::path("photos/old/b.txt"))).Times(1);
    EXPECT_CALL(strategy, remove(fs::path("trash/c.txt"))).Times(1);
    in.str("1\n1\n");

    deleteDuplicates(groups, ctx);

    // Both groups were asked about
    EXPECT_TRUE(out.str().contains("misc/a.txt"));
    EXPECT_TRUE(out.str().contains("(1)  b.txt"));
}

TEST_F(DuplicateDeletionTest, DeleteDuplicates_ExpectedFilesSelectively)
{
    MockDuplicateGroups groups;

    // Two groups, each with two files in safeDir
    std::vector<PathsVec> groupVec {
        {fs::path("origDir/file1.txt"), fs::path("dupDir/file2.txt")},
        {fs::path("origDir/file3.txt"), fs::path("dupDir/file4.txt")}};

    EXPECT_CALL(groups, numGroups()).Times(1);
    EXPECT_CALL(groups, enumGroups(testing::_))
        .WillOnce([&groupVec](const DupGroupCallback& cb) {
            emulateDupGroups(groupVec, cb);
        });

    // Only the second file in each group should be deleted
    EXPECT_CALL(strategy, remove(fs::path("dupDir/file2.txt"))).Times(1);
    EXPECT_CALL(strategy, remove(fs::path("dupDir/file4.txt"))).Times(1);

    // keep the second file
    // paths are listed in a sorted order, thus dupDir* comes before origDir*
    // in other words we keep second file (i.e. orig file), that's why we specify 2,2
    in.str("2\n2\n");

    deleteDuplicates(groups, ctx);
}

TEST_F(DuplicateDeletionTest, ViewPaths_EmptyLists)
{
    PathsVec files {"file1.txt", "file2.txt"};
    EXPECT_CALL(strategy, remove(testing::_)).Times(0);

    in.str("v\nq\n");
    EXPECT_EQ(deleteInteractively(files, ctx), Flow::Quit);

    EXPECT_TRUE(out.str().contains("── View keep/delete lists ──"));
    EXPECT_TRUE(out.str().contains("Path list is empty"));
}

TEST_F(DuplicateDeletionTest, ViewPaths_WithEntries)
{
    PathsVec files {"file1.txt", "file2.txt"};
    EXPECT_CALL(strategy, remove(testing::_)).Times(0);
    ctx.keepFromPaths().add(fs::path("keep_dir"));

    in.str("v\nq\n");
    EXPECT_EQ(deleteInteractively(files, ctx), Flow::Quit);

    EXPECT_TRUE(out.str().contains("keep_dir"));
    EXPECT_TRUE(out.str().contains("Delete from paths:"));
}

TEST_F(DuplicateDeletionTest, DisplayPathOptions_CommonDirIsShownOnce)
{
    EXPECT_CALL(strategy, remove(testing::_)).Times(0);

    PathsVec files {"/data/new/f.iso", "/data/new/old/f.iso", "/data/newer/f.iso"};
    for (auto& file : files)
    {
        file.make_preferred();
    }

    in.str("q\n");
    deleteInteractively(files, ctx, "3 copies\n");

    const auto dir = fs::path("/data/").make_preferred().string();
    const auto second = fs::path("new/old/f.iso").make_preferred().string();
    EXPECT_TRUE(out.str().contains("3 copies\n" + dir + "\n\n  (1)  "));
    EXPECT_TRUE(out.str().contains("  (2)  " + second + '\n'));
}

TEST_F(DuplicateDeletionTest, DisplayPathOptions_NoCommonDir)
{
    EXPECT_CALL(strategy, remove(testing::_)).Times(0);
    PathsVec files {"/one/f.iso", "/two/f.iso"};

    in.str("q\n");
    deleteInteractively(files, ctx);

    EXPECT_TRUE(out.str().contains("  (1)  /one/f.iso\n  (2)  /two/f.iso\n"));
}

TEST_F(DuplicateDeletionTest, DisplayPathOptions_Elision)
{
    PathsVec files;
    for (int i = 1; i <= 11; ++i)
    {
        files.emplace_back("f" + std::to_string(i) + ".txt");
    }

    EXPECT_CALL(strategy, remove(testing::_)).Times(10);

    in.str("1\n");
    EXPECT_EQ(deleteInteractively(files, ctx), Flow::Done);

    EXPECT_TRUE(out.str().contains("   (9)  f9.txt\n  ...\n  (11)  f11.txt\n"));
}

TEST_F(DuplicateDeletionTest, EditKeepFromList_AddPath)
{
    PathsVec files {"a/file1.txt", "b/file2.txt"};
    EXPECT_CALL(strategy, remove(testing::_)).Times(0);

    // k=edit keep list, a=add, 1=pick first dir,
    // b=back from add-menu, b=back from edit-menu, q=quit
    in.str("k\na\n1\nb\nb\nq\n");
    deleteInteractively(files, ctx);

    EXPECT_FALSE(ctx.keepFromPaths().empty());
}

TEST_F(DuplicateDeletionTest, MenuUpdatesThePreset)
{
    MuteLogger mute;
    file::TempDir tmp("preset");
    const auto preset = tmp.path() / "photos.toml";
    Config cfg(tmp.path() / "data", tmp.path() / "cache");
    savePreset(preset, cfg);
    EXPECT_CALL(strategy, remove(testing::_)).Times(0);

    watchChanges(preset, state);
    const auto& dir = tmp.path();
    PathsVec first {dir / "a" / "file1.txt", dir / "b" / "file2.txt"};
    PathsVec second {dir / "c" / "file3.txt", dir / "d" / "file4.txt"};

    in.str("k\na\n1\nb\n"   // open the keep list, add "a", go back to the list
           "d\n1\nb\n"      // delete "a" from it, go back to the group
           "i\n"            // ignore the first group
           "k\na\n1\nq\n"); // second group: open the keep list, add "c", quit
    EXPECT_EQ(deleteInteractively(first, ctx), Flow::Retry); // the list was edited
    EXPECT_EQ(deleteInteractively(first, ctx), Flow::Done);
    EXPECT_EQ(deleteInteractively(second, ctx), Flow::Quit);

    loadPreset(preset, cfg);
    EXPECT_THAT(cfg.dirsToKeepFrom(), testing::ElementsAre(dir / "c"));
    EXPECT_EQ(cfg.ignoredFiles().size(), 2U);
    EXPECT_TRUE(cfg.dirsToDeleteFrom().empty());
}

TEST_F(DuplicateDeletionTest, EditKeepFromList_DeletePath)
{
    LogCaptureSt log;
    PathsVec files {"file1.txt", "file2.txt"};
    EXPECT_CALL(strategy, remove(testing::_)).Times(0);
    ctx.keepFromPaths().add(fs::path("keep_dir"));

    // k=edit keep list, d=delete from list, 1=remove first, b=back from edit-menu,
    // q=quit
    in.str("k\nd\n1\nb\nq\n");
    deleteInteractively(files, ctx);

    EXPECT_TRUE(ctx.keepFromPaths().empty());
    EXPECT_TRUE(log.contains("Removing item:"));
}

TEST_F(DuplicateDeletionTest, DeletePaths_EmptyList)
{
    LogCaptureSt log;
    PathsVec files {"file1.txt"};
    EXPECT_CALL(strategy, remove(testing::_)).Times(0);

    // k=edit keep list, d=delete from empty list (logs + returns),
    // b=back from edit-menu, q=quit
    in.str("k\nd\nb\nq\n");
    deleteInteractively(files, ctx);

    EXPECT_TRUE(log.contains("Path list is empty"));
}

TEST_F(DuplicateDeletionTest, DeleteDuplicates_EditedListResolvesTheGroup)
{
    MuteLogger mute;
    MockDuplicateGroups groups;

    const std::vector<PathsVec> groupVec {{"a/1.txt", "b/2.txt"},
                                          {"c/3.txt", "d/4.txt"}};

    EXPECT_CALL(groups, numGroups()).Times(1);
    EXPECT_CALL(groups, enumGroups(testing::_))
        .WillOnce([&groupVec](const DupGroupCallback& cb) {
            emulateDupGroups(groupVec, cb);
        });

    EXPECT_CALL(strategy, remove(fs::path("b/2.txt"))).Times(1);
    EXPECT_CALL(strategy, remove(fs::path("c/3.txt"))).Times(1);

    // The user never selects a file, only edits the lists
    in.str("k\na\n1\nb\nb\n"   // first group: add "a" to the keep list, go back
           "d\na\n1\nb\nb\n"); // second group: add "c" to the delete list, go back
    deleteDuplicates(groups, ctx);
}

TEST_F(DuplicateDeletionTest, DeleteDuplicates_DeletedFileIsNotOfferedAfterEdit)
{
    MuteLogger mute;
    MockDuplicateGroups groups;

    ctx.deleteFromPaths().add(fs::path {"x/old"});

    const std::vector<PathsVec> groupVec {{"x/old/1.txt", "x/2.txt", "y/3.txt"}};

    EXPECT_CALL(groups, numGroups()).Times(1);
    EXPECT_CALL(groups, enumGroups(testing::_))
        .WillOnce([&groupVec](const DupGroupCallback& cb) {
            emulateDupGroups(groupVec, cb);
        });

    // The first one is deleted before asking, the last one is after the selection
    EXPECT_CALL(strategy, remove(fs::path("x/old/1.txt"))).Times(1);
    EXPECT_CALL(strategy, remove(fs::path("y/3.txt"))).Times(1);

    // Remove "x/old" from the delete list, go back, keep the first of the two files
    in.str("d\nd\n1\nb\n1\n");
    deleteDuplicates(groups, ctx);

    EXPECT_TRUE(ctx.deleteFromPaths().empty());
    EXPECT_FALSE(out.str().contains("1.txt"));
}

TEST_F(DuplicateDeletionTest, OpenDirectories_CallsOpenerForUniqueParents)
{
    // Three files, two of which share parent "a" — expect opener called for "a" and
    // "b"
    PathsVec files {"a/f1.txt", "a/f2.txt", "b/f3.txt"};
    PathsVec opened;

    ctx.setDirOpener([&](const fs::path& dir) {
        opened.push_back(dir);
    });
    EXPECT_CALL(strategy, remove(testing::_)).Times(0);

    in.str("o\nq\n");
    EXPECT_EQ(deleteInteractively(files, ctx), Flow::Quit);

    EXPECT_THAT(opened, testing::UnorderedElementsAre(fs::path("a"), fs::path("b")));
}

TEST_F(DuplicateDeletionTest, DeleteFrom_DoesNotMatchSiblingPrefixDirectory)
{
    MuteLogger mute;
    MockDuplicateGroups groups;

    // Delete-from dir is "backup". "backup_keep" is a *sibling* directory that
    // merely shares the same textual prefix; it is NOT nested inside "backup"
    // and its contents must be protected from automatic deletion.
    ctx.deleteFromPaths().add(fs::path {"backup"});

    std::vector<PathsVec> groupVec {
        {fs::path("backup_keep/file1.txt"), fs::path("origDir/file2.txt")}};

    EXPECT_CALL(groups, numGroups()).Times(1);
    EXPECT_CALL(groups, enumGroups(testing::_))
        .WillOnce([&groupVec](const DupGroupCallback& cb) {
            emulateDupGroups(groupVec, cb);
        });

    // Neither file lives inside "backup", so nothing may be auto-deleted. Both
    // files are selective and the user is prompted; we quit without deleting.
    EXPECT_CALL(strategy, remove(testing::_)).Times(0);

    in.str("q\n");
    deleteDuplicates(groups, ctx);
}

TEST_F(DuplicateDeletionTest, DeleteDuplicates_SkipsIgnoredFiles)
{
    MuteLogger mute;
    MockDuplicateGroups groups;

    // Mark file2.txt as ignored
    ctx.ignoredPaths().add(fs::path("safeDir/file2.txt"));
    ctx.deleteFromPaths().add(fs::path {"safeDir"});

    std::vector<PathsVec> groupVec = {
        {fs::path("OrigDir/file1.txt"), fs::path("safeDir/file2.txt")}};

    EXPECT_CALL(groups, numGroups()).Times(1);
    EXPECT_CALL(groups, enumGroups(testing::_))
        .WillOnce([&groupVec](const DupGroupCallback& cb) {
            emulateDupGroups(groupVec, cb);
        });
    // Only file2.txt would be deleted, but it's ignored, so remove should not be
    // called
    EXPECT_CALL(strategy, remove(testing::_)).Times(0);

    deleteDuplicates(groups, ctx);
}

TEST_F(DuplicateDeletionTest, DeleteDuplicates_IgnoreMovesToNextGroup)
{
    MuteLogger mute;
    MockDuplicateGroups groups;

    std::vector<PathsVec> groupVec = {{fs::path("a/x.bin"), fs::path("b/y.bin")},
                                      {fs::path("a/p.bin"), fs::path("b/q.bin")}};

    EXPECT_CALL(groups, numGroups()).Times(1);
    EXPECT_CALL(groups, enumGroups(testing::_))
        .WillOnce([&groupVec](const DupGroupCallback& cb) {
            emulateDupGroups(groupVec, cb);
        });

    // "i" ignores the first group; "1" must reach the second group and keep
    // a/p.bin. Nothing from the ignored group may be removed.
    EXPECT_CALL(strategy, remove(fs::path("b/q.bin"))).Times(1);

    in.str("i\n1\n");
    deleteDuplicates(groups, ctx);

    ASSERT_EQ(ctx.ignoredPaths().size(), 2);
    EXPECT_TRUE(ctx.ignoredPaths().contains(fs::path("a/x.bin")));
    EXPECT_TRUE(ctx.ignoredPaths().contains(fs::path("b/y.bin")));
}

TEST_F(DuplicateDeletionTest, DeleteDuplicates_RulesOnlyNeverAsks)
{
    LogCaptureSt log;
    const MockDuplicateGroups groups;

    ctx.setRulesOnly(true);
    ctx.keepFromPaths().add(fs::path {"keep"});
    ctx.keepFromPaths().add(fs::path {"both"});
    ctx.deleteFromPaths().add(fs::path {"old"});
    ctx.deleteFromPaths().add(fs::path {"both"});

    const std::vector<PathsVec> groupVec {
        {"a/1", "b/1"},          // no rule for them
        {"both/2", "a/2"},       // the rules contradict each other
        {"old/3", "old/b/3"},    // deleting both would lose the content
        {"old/4", "a/4", "b/4"}, // the rules resolve only a part of it
        {"keep/5", "a/5"},
        {"a/6.txt", "a/6 (1).txt"}};

    EXPECT_CALL(groups, numGroups()).Times(1);
    EXPECT_CALL(groups, enumGroups(testing::_))
        .WillOnce([&groupVec](const DupGroupCallback& cb) {
            emulateDupGroups(groupVec, cb);
        });

    EXPECT_CALL(strategy, remove(fs::path("old/4"))).Times(1);
    EXPECT_CALL(strategy, remove(fs::path("a/5"))).Times(1);
    EXPECT_CALL(strategy, remove(fs::path("a/6 (1).txt"))).Times(1);

    deleteDuplicates(groups, ctx);

    EXPECT_TRUE(out.str().empty());
    EXPECT_TRUE(log.contains("Groups skipped, not resolved by the rules: 4"));
}

class RemoveEmptyDirsTest : public DuplicateDeletionTest
{
protected:
    MuteLogger mute;
    file::TempDir tmp {"empty-dirs"};
    fs::path root {tmp.path()};

    void makeFile(const fs::path& relPath) const
    {
        fs::create_directories((root / relPath).parent_path());
        file::write(root / relPath, "content");
    }

    // The files that don't exist are the deleted ones
    void run(const PathsVec& relPaths)
    {
        PathsVec files;
        for (const auto& relPath : relPaths)
        {
            files.push_back(root / relPath);
        }

        const MockDuplicateGroups groups;
        EXPECT_CALL(groups, enumGroups(testing::_))
            .WillOnce([&files](const DupGroupCallback& cb) {
                emulateDupGroups({files}, cb);
            });
        removeEmptyDirs(groups, {root}, ctx);
    }
};

TEST_F(RemoveEmptyDirsTest, RemovesEmptyParentsToo)
{
    fs::create_directories(root / "a/b");
    fs::create_directories(root / "a/c/d");
    run({"a/b/1", "a/b/2", "a/c/d/3", "4"});

    EXPECT_FALSE(fs::exists(root / "a"));
    EXPECT_TRUE(fs::exists(root)); // it is scanned
}

TEST_F(RemoveEmptyDirsTest, KeepsDirsWithOtherEntries)
{
    makeFile("file/kept");
    makeFile("file/.DS_Store");
    fs::create_directories(root / "dir/was empty before");
    run({"file/1", "file/kept", "dir/2"});

    EXPECT_TRUE(fs::exists(root / "file/kept"));
    EXPECT_TRUE(fs::exists(root / "file/.DS_Store"));
    EXPECT_TRUE(fs::exists(root / "dir/was empty before"));
}

TEST_F(RemoveEmptyDirsTest, KeepsDirsInUse)
{
    fs::create_directories(root / "keep");
    fs::create_directories(root / "delete");
    state.keepFrom.add(root / "keep");
    state.deleteFrom.add(root / "keep/../delete/"); // the same directory
    run({"keep/1", "delete/2"});

    EXPECT_TRUE(fs::exists(root / "keep"));
    EXPECT_TRUE(fs::exists(root / "delete"));
}

TEST_F(RemoveEmptyDirsTest, FinderFileDoesNotCount)
{
    makeFile("a/b/.DS_Store");
    run({"a/b/1"});

    EXPECT_FALSE(fs::exists(root / "a"));
}

} // namespace tools::dups
