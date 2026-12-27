#include <gtest/gtest.h>

#include <core/utils/Dirs.h>
#include <core/utils/File.h>
#include <core/utils/Trash.h>

#ifdef __linux__
    #include <unistd.h>
    #include <cstdlib>
#endif

namespace core::file {

/// On Linux has its own home directory, so also its own home trash
class TrashTest : public testing::Test
{
#ifdef __linux__
protected:
    TempDir home {"home"};
    fs::path file {home.path() / "50% \xC3\xA4.txt"};
    fs::path trash {home.path() / ".local/share/Trash"};
    std::string oldHome {dirs::home().native()};

    void SetUp() override
    {
        ::setenv("HOME", home.path().c_str(), 1);
        write(file, "content");
    }

    void TearDown() override
    {
        ::setenv("HOME", oldHome.c_str(), 1);
    }

    static std::string contentOf(const fs::path& path)
    {
        std::string content;
        std::error_code ec;
        EXPECT_TRUE(read(path, content, ec)) << path;
        return content;
    }
#endif
};

TEST_F(TrashTest, MovesFileAndTellsWhereItIs)
{
    const TempDir dir("trash");
    const auto file = dir.path() / "core-trash-test.txt";
    write(file, "content");

    if (!isTrashSupported())
    {
        EXPECT_THROW(moveToTrash(file), std::runtime_error);
        EXPECT_TRUE(fs::exists(file));
        return;
    }

    const auto trashed = moveToTrash(file);
    EXPECT_FALSE(fs::exists(file));
    EXPECT_TRUE(fs::exists(trashed));

    // Leave nothing in the real trash
    fs::rename(trashed, file);
    std::string content;
    std::error_code ec;
    EXPECT_TRUE(read(file, content, ec));
    EXPECT_EQ(content, "content");
}

TEST_F(TrashTest, LeavesConnectedFolderInPlace)
{
    if (!isTrashSupported())
    {
        GTEST_SKIP() << "no trash on this platform";
    }

    // Windows treats these two as one item
    const TempDir dir("trash");
    const auto page = dir.path() / "page.html";
    const auto folder = dir.path() / "page_files";
    write(page, "page");
    fs::create_directory(folder);

    fs::remove(moveToTrash(page));
    EXPECT_FALSE(fs::exists(page));
    EXPECT_TRUE(fs::exists(folder));
}

TEST_F(TrashTest, ThrowsIfFileCannotBeMoved)
{
    const TempDir dir("trash");
    EXPECT_THROW(moveToTrash(dir.path() / "missing.txt"), std::runtime_error);
    EXPECT_THROW(moveToTrash({}), std::runtime_error);
}

#ifdef __linux__

TEST_F(TrashTest, DescribesWhereFileWas)
{
    EXPECT_EQ(moveToTrash(file), trash / "files" / file.filename());

    const auto info = contentOf(trash / "info/50% \xC3\xA4.txt.trashinfo");
    const auto path = fs::canonical(home.path()).native() + "/50%25%20%C3%A4.txt";
    EXPECT_TRUE(info.starts_with("[Trash Info]\nPath=" + path + "\nDeletionDate=20"))
        << info;
}

TEST_F(TrashTest, KeepsFilesWithTheSameName)
{
    const auto first = moveToTrash(file);
    write(file, "second");
    const auto second = moveToTrash(file);

    EXPECT_EQ(second.filename(), "50% \xC3\xA4.2.txt");
    EXPECT_EQ(contentOf(first), "content");
    EXPECT_EQ(contentOf(second), "second");
}

TEST_F(TrashTest, LeavesNoInfoIfFileCannotBeMoved)
{
    fs::create_directories(trash / "files");
    fs::permissions(trash / "files", fs::perms::owner_read | fs::perms::owner_exec);
    if (::access((trash / "files").c_str(), W_OK) == 0)
    {
        GTEST_SKIP() << "root can write everywhere";
    }

    EXPECT_THROW(moveToTrash(file), std::runtime_error);
    EXPECT_TRUE(fs::exists(file));
    EXPECT_TRUE(fs::is_empty(trash / "info"));
}

TEST_F(TrashTest, UsesTrashOfTheDrive)
{
    const fs::path drive = "/dev/shm";
    if (::access(drive.c_str(), W_OK) != 0 ||
        fileId(drive)->device == fileId(home.path())->device)
    {
        GTEST_SKIP() << "no second drive";
    }

    const TempDir dir("trash", TempDir::CreateMode::Auto, drive);
    write(dir.path() / "a.txt", "content");

    const auto trashed = moveToTrash(dir.path() / "a.txt");
    const auto info = trashed.parent_path().parent_path() / "info" /
                      (trashed.filename().native() + ".trashinfo");
    EXPECT_FALSE(fs::exists(trash));
    EXPECT_TRUE(contentOf(info).contains("\nPath=" + dir.path().filename().native() +
                                         "/a.txt\n"));

    // This trash is real
    fs::remove(trashed);
    fs::remove(info);
}

#endif

} // namespace core::file
