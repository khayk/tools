#include <duplicates/DuplicateDetector.h>
#include <duplicates/DuplicateDeletion.h>
#include <duplicates/DuplicateOperation.h>
#include <duplicates/DeletionStrategy.h>
#include <duplicates/Config.h>
#include <duplicates/Node.h>
#include <duplicates/CmdLine.h>
#include <duplicates/Menu.h>

#include <BuildInfo.h>

#include <core/utils/Log.h>
#include <core/utils/File.h>
#include <core/utils/FmtExt.h>
#include <core/utils/ScopedLog.h>
#include <core/utils/Sys.h>
#include <core/utils/Str.h>
#include <core/utils/Dirs.h>
#include <core/utils/Trash.h>

#include <format>
#include <cxxopts.hpp>

#include <csignal>
#include <cstdlib>
#include <memory>
#include <system_error>
#include <iostream>

using core::utl::configureLogger;

namespace tools::dups {
namespace {

std::unique_ptr<IDeletionStrategy> createDeletionStrategy(const Config& cfg)
{
    if (cfg.dryRun())
    {
        return std::make_unique<DryRunDelete>();
    }

    if (core::file::isTrashSupported())
    {
        return std::make_unique<TrashDelete>(cfg.runsDir());
    }

    return std::make_unique<BackupAndDelete>(cfg.runsDir());
}

void showCursor()
{
    std::cout << "\x1b[?25h" << std::flush;
}

// The cursor is hidden while a stage is displayed, don't leave the terminal without it
void showCursorOnExit()
{
    std::atexit(showCursor);
    std::signal(SIGINT, [](int) {
        showCursor();
        std::_Exit(130); // The usual exit code after Ctrl+C
    });
}

} // namespace
} // namespace tools::dups

int main(int argc, const char* argv[])
{
    using namespace tools::dups;
    std::optional<ScopedLog> appLog;

    try
    {
        cxxopts::Options opts("duplicates", "Duplicate file detection tool");
        defineOptions(opts);
        auto result = opts.parse(argc, argv);

        if (result.contains("help"))
        {
            // Show only the default group, keeping hidden debug options out.
            std::cout << opts.help({""}) << '\n';
            return 0;
        }

        if (result.contains("version"))
        {
            std::cout << std::format("duplicates {} (commit {}, built {})\n",
                                     BuildInfo::Version,
                                     BuildInfo::CommitSHA,
                                     BuildInfo::Timestamp);
            return 0;
        }

        Config cfg(core::dirs::config(), core::dirs::cache());
        const auto console = core::utl::makeStdoutSink();
        console->set_level(result.contains("verbose") ? spdlog::level::trace
                                                      : spdlog::level::info);
        configureLogger(
            {console, core::utl::makeFileSink(cfg.logDir() / cfg.logFilename())});
        appLog.emplace("",
                       spdlog::level::trace,
                       std::format("{:-^80s}", "> START <"),
                       std::format("{:-^80s}\n", "> END <"));
        core::utl::logBuildInfo(BuildInfo::Version,
                                BuildInfo::CommitSHA,
                                BuildInfo::Timestamp,
                                spdlog::level::trace);

        if (runMetricsReview(result))
        {
            return 0;
        }

        populateConfig(result, cfg);
        logConfig(cfg);

        // Progress rewrites a single line, which only makes sense on a terminal
        core::sys::prepareTerminal();
        const bool redirected = core::sys::isOutputRedirected();
        if (!redirected)
        {
            showCursorOnExit();
        }
        Progress progress(redirected ? nullptr : &std::cout, cfg.updateFrequency());

        if (const auto exitCode = runRestoreCommands(result, cfg, progress, std::cout))
        {
            return *exitCode;
        }

        // Also catches a flag swallowed as a value, e.g. '--scan-dir --dry-run',
        // which would otherwise start a real run.
        validateDirs(cfg);

        DuplicateDetector detector;

        scanDirectories(cfg, detector, progress);
        outputFiles(cfg.allFilesPath(), detector);

        detectDuplicates(cfg, detector, progress);
        reportDuplicates(cfg.dupFilesPath(), detector);

        // start deletion of the duplicates
        auto strategy = createDeletionStrategy(cfg);

        // A dry run must leave no trace: lists are loaded so the session behaves
        // like a real one, but changes made during it are not written back.
        const bool persist = !cfg.dryRun();

        DeletionState state;
        PathsPersister persisIgn(state.ignored.paths(), cfg.ignFilesPath(), persist);
        PathsPersister persisKeep(state.keepFrom.paths(),
                                  cfg.keepFilesPath(),
                                  persist);
        PathsPersister persisDel(state.deleteFrom.paths(),
                                 cfg.delFilesPath(),
                                 persist);

        state.keepFrom.add(cfg.dirsToKeepFrom());
        state.deleteFrom.add(cfg.dirsToDeleteFrom());

        StreamIO io(std::cout, std::cin, !redirected);
        DeletionContext ctx {*strategy, progress, io, state};

        deleteDuplicates(detector, ctx);

        if (const auto notice = strategy->notice(); !notice.empty())
        {
            std::cout << '\n' << notice << '\n';
        }
    }
    catch (const std::system_error& se)
    {
        spdlog::error("std::system_error: {}", se.what());
        return 1;
    }
    catch (const std::exception& e)
    {
        spdlog::error("std::exception: {}", e.what());
        return 1;
    }

    return 0;
}
