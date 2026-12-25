#include <kidmon/agent/KidmonAgent.h>
#include <kidmon/server/KidmonServer.h>
#include <kidmon/config/Config.h>
#include <kidmon/data/Constants.h>
#include <core/app/Console.h>
#include <core/app/Service.h>
#include <kidmon/common/Defaults.h>
#include <BuildInfo.h>

#include <core/utils/Str.h>
#include <core/utils/FmtExt.h>
#include <core/utils/Sys.h>
#include <core/utils/Log.h>
#include <core/utils/SingleInstanceChecker.h>
#include <core/utils/ScopedLog.h>
#include <spdlog/spdlog.h>

#include <cxxopts.hpp>

#include <cstdlib>
#include <iostream>
#include <optional>
#include <vector>

using namespace km;
using core::Console;
using core::Runnable;
using core::Service;

namespace {

std::wstring makeUniqueName(const bool agent)
{
    return agent ? L"kmuid-agent-" + core::sys::activeUserName() : L"kmuid-server";
}

// Read an environment variable and immediately remove it from the process
// environment so the secret does not linger in this process (e.g. readable via
// /proc/self/environ). Returns an empty string if the variable is unset.
std::string readAndClearEnv(const char* name)
{
    std::string value;

#ifdef _WIN32
    // std::getenv triggers C4996 on MSVC; _dupenv_s is the recommended,
    // bounds-checked replacement (allocates a copy the caller must free).
    char* v = nullptr;
    size_t len = 0;
    if (_dupenv_s(&v, &len, name) == 0 && v != nullptr)
    {
        value = v;
    }
    free(v);

    _putenv_s(name, "");
#else
    if (const char* v = std::getenv(name))
    {
        value = v;
    }

    ::unsetenv(name);
#endif

    return value;
}

} // namespace

int main(int argc, char* argv[])
{
    std::optional<ScopedLog> appLog;
    std::optional<ScopedLog> traceMain;

    try
    {
        cxxopts::Options opts("kidmon", "Monitor kid activity on a PC");

        // clang-format off
        opts.add_options()
            ("t,token", "Authorization token for agent", cxxopts::value<std::string>()->default_value(""))
            ("a,agent", "Run as an agent", cxxopts::value<bool>()->default_value("false"))
            ("p,passive", "Run server in a passive mode", cxxopts::value<bool>()->default_value("false"))
            ("l,log-level", "Log level: trace, debug, info, warn, error, critical, off", cxxopts::value<std::string>()->default_value("trace"))
            ("h,help", "Print usage");

        // clang-format on

        auto result = opts.parse(argc, argv);
        const bool agentMode = result["agent"].as<bool>();
        const std::string token = result["token"].as<std::string>();
        const std::string logLevel = result["log-level"].as<std::string>();

        if (result.contains("help"))
        {
            std::cout << opts.help() << '\n';
            return 0;
        }

        // from_str maps unknown names to off, so reject them explicitly
        const auto level = spdlog::level::from_str(logLevel);
        if (level == spdlog::level::off && logLevel != "off")
        {
            std::cerr << "Invalid log level: " << logLevel << '\n';
            return 1;
        }

        core::SingleInstanceChecker sic(makeUniqueName(agentMode));

        if (sic.processAlreadyRunning())
        {
            sic.report();
            return 1;
        }

        AppConfig appConf;
        const std::string logName = agentMode ? "agent" : "server";
        appConf.logsDir /= logName;
        appConf.logFilename = core::utl::makeLogFilename(logName);
        appConf.logLevel = level;

        const bool isInteractive = core::sys::isUserInteractive();

        // Configure logger as soon as possible
        std::vector sinks {
            core::utl::makeFileSink(appConf.logsDir / appConf.logFilename)};
        // Nobody watches the console of a background run, and launchd would save it to
        // a file that only grows
        if (isInteractive)
        {
            sinks.push_back(core::utl::makeStdoutSink());
        }
        core::utl::configureLogger(sinks, appConf.logLevel);
        core::utl::removeOldLogs(appConf.logsDir, logName, defaults::MAX_LOG_FILES);

        appLog.emplace("",
                       spdlog::level::info,
                       std::format("{:-^80s}", "> START <"),
                       std::format("{:-^80s}\n", "> END <"));
        traceMain.emplace(__FUNCTION__);
        core::utl::logBuildInfo(BuildInfo::Version,
                                BuildInfo::CommitSHA,
                                BuildInfo::Timestamp);
        spdlog::trace("Logs file: {}", appConf.logsDir / appConf.logFilename);
        spdlog::debug("Active username: {}",
                      core::str::ws2s(core::sys::activeUserName()));

        std::shared_ptr<Runnable> app;

        // The server delivers the token to the agent via the environment so it is not
        // exposed on the command line. An explicit --token takes precedence.
        const std::string envToken =
            readAndClearEnv(std::string(constants::ENV_AUTH_TOKEN).c_str());
        const std::string& authToken = token.empty() ? envToken : token;

        if (agentMode)
        {
            KidmonAgent::Config conf;
            conf.authToken = authToken;

            app = std::make_shared<KidmonAgent>(conf);
        }
        else
        {
            KidmonServer::Config conf(appConf.appDataDir);
            conf.authToken = authToken;
            conf.spawnAgent = !result["passive"].as<bool>();
            conf.agentLogLevel = logLevel;

            app = std::make_shared<KidmonServer>(conf);
        }

        if (isInteractive)
        {
            Console console(app);
            console.run();
        }
        else
        {
            Service service(app, "KIDMON");
            service.run();
        }

        return 0;
    }
    catch (const std::exception& e)
    {
        spdlog::error("std::exception: {}", e.what());
    }

    return 2;
}
