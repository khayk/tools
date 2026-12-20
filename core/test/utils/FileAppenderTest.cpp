#include <gtest/gtest.h>
#include <core/utils/File.h>
#include <core/utils/FileAppender.h>

#include <string>

using namespace core::file;
using namespace std::chrono_literals;

namespace {

std::string contentOf(const fs::path& file)
{
    std::string data;
    std::error_code ec;
    read(file, data, ec);
    return data;
}

TEST(FileAppenderTest, FlushesEveryAppendByDefault)
{
    TempDir dir("appender-tst");
    const auto file = dir.path() / "a.txt";
    Appender appender;

    appender.append(file, "one\n");
    appender.append(file, "two\n");

    EXPECT_EQ("one\ntwo\n", contentOf(file));
}

TEST(FileAppenderTest, SwitchesBetweenFiles)
{
    TempDir dir("appender-tst");
    const auto a = dir.path() / "a.txt";
    const auto b = dir.path() / "b.txt";
    Appender appender;

    appender.append(a, "1");
    appender.append(b, "2");
    appender.append(a, "3");

    EXPECT_EQ("13", contentOf(a));
    EXPECT_EQ("2", contentOf(b));
}

TEST(FileAppenderTest, BuffersUntilFlushIntervalPasses)
{
    TempDir dir("appender-tst");
    const auto file = dir.path() / "a.txt";
    Appender appender(1h);

    appender.append(file, "one\n");
    appender.append(file, "two\n");
    EXPECT_EQ("", contentOf(file));

    appender.flush();
    EXPECT_EQ("one\ntwo\n", contentOf(file));
}

TEST(FileAppenderTest, AppendsToExistingContent)
{
    TempDir dir("appender-tst");
    const auto file = dir.path() / "a.txt";
    write(file, "old\n");

    Appender appender;
    appender.append(file, "new\n");

    EXPECT_EQ("old\nnew\n", contentOf(file));
}

TEST(FileAppenderTest, ThrowsWhenFileCannotBeOpened)
{
    TempDir dir("appender-tst");
    Appender appender;

    EXPECT_THROW(appender.append(dir.path() / "missing" / "a.txt", "x"),
                 std::runtime_error);
}

} // namespace
