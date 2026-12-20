#include <gtest/gtest.h>

#include <core/utils/Thread.h>

#include <array>
#include <string>
#include <thread>

#if !defined(_WIN32)
    #include <pthread.h>
#endif

using namespace core;

namespace {

#ifndef _WIN32
std::string currentThreadName()
{
    std::array<char, 64> buf {};
    pthread_getname_np(pthread_self(), buf.data(), buf.size());
    return buf.data();
}

TEST(UtilsThreadTests, NamesCurrentThread)
{
    std::string name;
    std::thread([&] {
        setCurrentThreadName("test-worker");
        name = currentThreadName();
    }).join();

    EXPECT_EQ(name, "test-worker");
}

TEST(UtilsThreadTests, TruncatesLongNames)
{
    std::string name;
    std::thread([&] {
        setCurrentThreadName(std::string(100, 'x'));
        name = currentThreadName();
    }).join();

    EXPECT_FALSE(name.empty());
    EXPECT_LT(name.size(), 100U);
}
#endif

} // namespace
