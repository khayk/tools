#include <gtest/gtest.h>

#include <core/utils/File.h>
#include <core/utils/Trash.h>

namespace core::file {

TEST(TrashTest, MovesFileAndTellsWhereItIs)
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

TEST(TrashTest, LeavesConnectedFolderInPlace)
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

TEST(TrashTest, ThrowsIfFileCannotBeMoved)
{
    const TempDir dir("trash");
    EXPECT_THROW(moveToTrash(dir.path() / "missing.txt"), std::runtime_error);
    EXPECT_THROW(moveToTrash({}), std::runtime_error);
}

} // namespace core::file
