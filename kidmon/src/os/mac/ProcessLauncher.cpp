#include "ProcessLauncher.h"

// note: whole file is claude generated
#include <core/utils/Sys.h>
#include <core/utils/ScopedLog.h>

#include <SystemConfiguration/SystemConfiguration.h>
#include <crt_externs.h> // _NSGetEnviron
#include <pwd.h>
#include <sys/resource.h>
#include <sys/syslimits.h> // OPEN_MAX
#include <sys/wait.h>
#include <unistd.h>

#include <spdlog/spdlog.h>
#include <algorithm>

namespace {

uid_t activeConsoleUserUid()
{
    uid_t uid {};
    CFStringRef cfName = SCDynamicStoreCopyConsoleUser(nullptr, &uid, nullptr);
    if (cfName != nullptr)
    {
        CFRelease(cfName);
        return uid;
    }
    return static_cast<uid_t>(-1);
}

struct Argv
{
    std::vector<std::string> strings;
    std::vector<char*> ptrs;
};

Argv buildArgv(const fs::path& exec, const km::Args& args)
{
    Argv result;
    result.strings.reserve(args.size() + 1);
    result.strings.push_back(exec.string());
    for (const auto& arg : args)
    {
        result.strings.push_back(arg);
    }

    result.ptrs.reserve(result.strings.size() + 1);
    for (auto& s : result.strings)
    {
        result.ptrs.push_back(s.data());
    }
    result.ptrs.push_back(nullptr);

    return result;
}

// Build the child's environment: inherit the current process environment, then
// append the extra variables (dropping any inherited entry they override). Built
// in the parent so execve in the (grand)child only touches async-signal-safe
// calls.
Argv buildEnvp(const km::Env& env)
{
    Argv result;

    const auto overridden = [&env](std::string_view key) {
        return std::ranges::any_of(env, [&key](const auto& pair) {
            return pair.first == key;
        });
    };

    for (char** ep = *_NSGetEnviron(); ep != nullptr && *ep != nullptr; ++ep)
    {
        std::string entry(*ep);
        const auto eq = entry.find('=');
        const std::string_view key =
            eq == std::string::npos ? std::string_view(entry)
                                    : std::string_view(entry).substr(0, eq);
        if (!overridden(key))
        {
            result.strings.push_back(std::move(entry));
        }
    }

    for (const auto& [k, v] : env)
    {
        result.strings.push_back(k);
        result.strings.back().append("=");
        result.strings.back().append(v);
    }

    result.ptrs.reserve(result.strings.size() + 1);
    for (auto& s : result.strings)
    {
        result.ptrs.push_back(s.data());
    }
    result.ptrs.push_back(nullptr);

    return result;
}

// Upper bound for closeInheritedFds. Computed in the parent, as getrlimit is
// not async-signal-safe. Capped at OPEN_MAX so an unlimited soft limit doesn't
// turn the close loop into millions of syscalls.
int fdLimit()
{
    rlimit rl {};
    if (getrlimit(RLIMIT_NOFILE, &rl) != 0 ||
        rl.rlim_cur > static_cast<rlim_t>(OPEN_MAX))
    {
        return OPEN_MAX;
    }

    return static_cast<int>(rl.rlim_cur);
}

// Runs in the child right before execve. Without it the child inherits every
// fd lacking FD_CLOEXEC (macOS has no SOCK_CLOEXEC): the server's listening
// socket, agent connections, log files. An orphaned child would then keep the
// listening port bound after the server dies.
void closeInheritedFds(const int limit)
{
    for (int fd = STDERR_FILENO + 1; fd < limit; ++fd)
    {
        close(fd);
    }
}

// Double-fork so the grandchild is adopted by launchd (no zombie).
bool forkAndExec(const fs::path& exec,
                 const km::Args& args,
                 const km::Env& env)
{
    auto argv = buildArgv(exec, args);
    auto envp = buildEnvp(env);
    const int limit = fdLimit();

    const pid_t child = fork();
    if (child < 0)
    {
        core::sys::logLastError("fork failed");
        return false;
    }

    if (child == 0)
    {
        const pid_t grandchild = fork();
        if (grandchild != 0)
        {
            _exit(grandchild > 0 ? 0 : 1);
        }

        closeInheritedFds(limit);
        execve(exec.c_str(), argv.ptrs.data(), envp.ptrs.data());
        _exit(1);
    }

    waitpid(child, nullptr, 0);
    return true;
}

bool directLaunch(const fs::path& exec,
                  const km::Args& args,
                  const km::Env& env)
{
    spdlog::trace("Executing command: {}", exec.string());
    return forkAndExec(exec, args, env);
}

bool interactiveLaunch(const fs::path& exec,
                       const km::Args& args,
                       const km::Env& env,
                       uid_t uid)
{
    ScopedLog tracer {__FUNCTION__};

    struct passwd* pw = getpwuid(uid);
    if (pw == nullptr)
    {
        spdlog::error("getpwuid failed for uid {}", uid);
        return false;
    }

    const gid_t gid = pw->pw_gid;
    auto argv = buildArgv(exec, args);
    auto envp = buildEnvp(env);
    const int limit = fdLimit();

    spdlog::trace("Executing command: {} as uid={}", exec.string(), uid);

    const pid_t child = fork();
    if (child < 0)
    {
        core::sys::logLastError("fork failed");
        return false;
    }

    if (child == 0)
    {
        const pid_t grandchild = fork();
        if (grandchild != 0)
        {
            _exit(grandchild > 0 ? 0 : 1);
        }

        if (setgid(gid) != 0 || setuid(uid) != 0)
        {
            _exit(1);
        }

        closeInheritedFds(limit);
        execve(exec.c_str(), argv.ptrs.data(), envp.ptrs.data());
        _exit(1);
    }

    waitpid(child, nullptr, 0);
    return true;
}

} // namespace


bool ProcessLauncherImpl::launch(const fs::path& exec,
                                 const km::Args& args,
                                 const km::Env& env)
{
    const uid_t uid = activeConsoleUserUid();

    if (uid != static_cast<uid_t>(-1))
    {
        return interactiveLaunch(exec, args, env, uid);
    }

    return directLaunch(exec, args, env);
}
