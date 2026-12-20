#include <core/utils/Thread.h>

#include <string>

#if defined(_WIN32)
    #ifndef WIN32_LEAN_AND_MEAN
        #define WIN32_LEAN_AND_MEAN
    #endif
    #include <windows.h>
#else
    #include <pthread.h>
#endif

namespace core {

void setCurrentThreadName(std::string_view name)
{
#if defined(_WIN32)
    const std::wstring wname(name.begin(), name.end()); // ASCII names only
    SetThreadDescription(GetCurrentThread(), wname.c_str());
#elif defined(__APPLE__)
    const std::string n(name.substr(0, 63));
    pthread_setname_np(n.c_str());
#else
    const std::string n(name.substr(0, 15)); // Linux limit: 15 + NUL
    pthread_setname_np(pthread_self(), n.c_str());
#endif
}

} // namespace core
