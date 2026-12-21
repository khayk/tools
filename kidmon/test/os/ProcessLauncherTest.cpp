#include <gtest/gtest.h>

#include <kidmon/os/Api.h>
#include <kidmon/os/ProcessLauncher.h>
#include <core/utils/File.h>

#include "support/Helpers.h"

#include <format>
#include <thread>

#ifdef __APPLE__
    #include <array>
    #include <pwd.h>
    #include <unistd.h>

using namespace km;
using namespace km::test;

TEST(ProcessLauncherTest, ChildDoesNotInheritDescriptors)
{
    // The launcher runs the child as the console user, so we must be that user
    if (activeUser() != getpwuid(getuid())->pw_name)
    {
        GTEST_SKIP() << "Not running as the console user";
    }

    core::file::TempDir dir("kdmn-tst");

    // An open descriptor without FD_CLOEXEC, like the server's listening socket
    std::array<int, 2> pipeFds {};
    ASSERT_EQ(0, ::pipe(pipeFds.data()));
    ::close(pipeFds[1]);
    const int fd = pipeFds[0];

    // The child creates "leaked" if it can see that descriptor, then "done"
    const auto script =
        std::format("cd '{}'; [ -e /dev/fd/{} ] && touch leaked; touch done",
                    dir.path().string(),
                    fd);
    const bool launched =
        ApiFactory::create()->createProcessLauncher()->launch("/bin/sh",
                                                              {"-c", script});
    ::close(fd);
    ASSERT_TRUE(launched);

    // The child runs detached; wait for it to finish
    for (int i = 0; i < 250 && !fs::exists(dir.path() / "done"); ++i)
    {
        std::this_thread::sleep_for(20ms);
    }

    ASSERT_TRUE(fs::exists(dir.path() / "done"));
    EXPECT_FALSE(fs::exists(dir.path() / "leaked"));
}

#endif
