#include <kidmon/server/KidmonServer.h>
#include <kidmon/server/handler/AuthorizationHandler.h>
#include <kidmon/server/handler/DataHandler.h>
#include <kidmon/repo/FileSystemRepository.h>
#include <kidmon/repo/SqliteRepository.h>
#include <kidmon/repo/MultiRepository.h>
#include <kidmon/repo/AsyncRepository.h>
#include <kidmon/repo/CountingRepository.h>
#include <kidmon/server/AgentManager.h>
#include <kidmon/os/Api.h>
#include <kidmon/common/Utils.h>
#include <kidmon/common/Defaults.h>
#include <kidmon/data/Constants.h>

#include <core/network/TcpServer.h>
#include <core/utils/Str.h>
#include <core/utils/Sys.h>
#include <core/utils/FmtExt.h>
#include <core/utils/StopWatch.h>
#include <core/utils/Thread.h>

#include <spdlog/spdlog.h>
#include <boost/asio.hpp>
#include <nlohmann/json.hpp>

#include <optional>
#include <stdexcept>

namespace net = boost::asio;

namespace km {

namespace {

// Constructs only the repository backend(s) cfg.repoBackend selects, so e.g.
// RepositoryBackend::FileSystem never touches dbFile at all -- a test that
// only cares about the filesystem layout isn't forced to pay for a sqlite db
// it never asked for.
std::vector<std::unique_ptr<IRepository>> buildRepos(const KidmonServer::Config& cfg)
{
    std::vector<std::unique_ptr<IRepository>> repos;

    if (cfg.repoBackend == RepositoryBackend::FileSystem ||
        cfg.repoBackend == RepositoryBackend::Both)
    {
        repos.push_back(std::make_unique<FileSystemRepository>(cfg.reportsDir));
    }

    if (cfg.repoBackend == RepositoryBackend::Sqlite ||
        cfg.repoBackend == RepositoryBackend::Both)
    {
        repos.push_back(std::make_unique<SqliteRepository>(cfg.dbFile));
    }

    return repos;
}

// repos must outlive the returned MultiRepository. repos[0] (FileSystem, when
// present) stays the query source. kidmon-reports opens either backend's files
// itself (--source), so it doesn't depend on this order.
std::vector<std::reference_wrapper<IRepository>> asRefs(
    const std::vector<std::unique_ptr<IRepository>>& repos)
{
    std::vector<std::reference_wrapper<IRepository>> refs;
    refs.reserve(repos.size());

    for (const auto& repo : repos)
    {
        refs.emplace_back(*repo);
    }

    return refs;
}

// Logs an info-level summary of server activity once per interval, so the log
// shows the server is alive even when nothing notable happens.
class StatusReporter
{
    using Clock = std::chrono::steady_clock;

    std::chrono::milliseconds interval_;
    CountingRepository& repo_;
    const StopWatch upTime_;
    Clock::time_point lastReport_ {Clock::now()};
    std::size_t spawns_ {0};

public:
    StatusReporter(std::chrono::milliseconds interval, CountingRepository& repo)
        : interval_(interval)
        , repo_(repo)
    {
    }

    void agentSpawned() noexcept
    {
        ++spawns_;
    }

    // Logs and resets the window counters once the interval has elapsed.
    void maybeReport(const AgentManager& agents)
    {
        using core::str::humanizeDuration;
        using std::chrono::duration_cast;
        using std::chrono::milliseconds;

        const auto now = Clock::now();
        if (now - lastReport_ < interval_)
        {
            return;
        }

        const auto counts = repo_.take();
        const auto agentAge = agents.authorizedFor();

        spdlog::info("Last {}: {} entries stored, {} failed | agent: {}, spawned {} "
                     "| uptime {}",
                     humanizeDuration(duration_cast<milliseconds>(now - lastReport_)),
                     counts.stored,
                     counts.failed,
                     agentAge ? "connected " + humanizeDuration(*agentAge)
                              : std::string("none"),
                     spawns_,
                     humanizeDuration(upTime_.elapsed()));

        lastReport_ = now;
        spawns_ = 0;
    }
};

} // namespace

class KidmonServer::Impl
{
    using work_guard = net::executor_work_guard<net::io_context::executor_type>;
    using time_point = net::steady_timer::time_point;

    AuthorizationHandler authHandler_;
    // Only the backend(s) cfg.repoBackend selects are constructed.
    std::vector<std::unique_ptr<IRepository>> repos_;
    // Fans writes out to every repository in repos_.
    MultiRepository multiRepo_;
    // Counts writes that reach the backends, for the periodic status line.
    CountingRepository countingRepo_;
    // Decorates countingRepo_ so blocking disk writes run on a worker thread
    // instead of the asio event-loop thread. Declared after its targets and
    // before dataHandler_ so it is constructed after its targets and destroyed
    // before them: the worker flushes pending writes while they're still alive.
    AsyncRepository asyncRepo_;
    DataHandler dataHandler_;

    std::unique_ptr<AgentManager> agentMngr_;
    net::io_context ioc_;
    core::tcp::Server svr_;
    net::steady_timer timer_;
    work_guard workGuard_;
    std::chrono::milliseconds timeout_;
    ApiPtr api_;
    ProcessLauncherPtr launcher_;
    bool spawnAgent_;
    std::string agentLogLevel_;

    // When set, an agent was spawned at this time but has not yet authorized.
    // Used to suppress re-spawning during a slow agent start (see healthCheck).
    // Only ever touched on the asio thread, so it needs no synchronization.
    std::optional<time_point> spawnedAt_;

    // How long to wait for a freshly spawned agent to connect and authorize
    // before assuming it failed and spawning a replacement. Comfortably exceeds
    // peerDropTimeout (activityCheckInterval + 2s) so a connected-but-unauthed
    // agent is dropped by the server before we ever consider re-spawning.
    std::chrono::milliseconds spawnGracePeriod_;

    StatusReporter status_;

    [[nodiscard]] bool agentRunning() const
    {
        return agentMngr_->hasAuthorizedAgent();
    }

    // True while a previously spawned agent is still within its startup grace
    // window, i.e. we should not spawn another one yet.
    [[nodiscard]] bool spawnPending() const
    {
        return spawnedAt_.has_value() &&
               (time_point::clock::now() - *spawnedAt_) < spawnGracePeriod_;
    }

public:
    explicit Impl(const Config& cfg)
        : repos_(buildRepos(cfg))
        , multiRepo_(asRefs(repos_))
        , countingRepo_(multiRepo_)
        , asyncRepo_(countingRepo_)
        , dataHandler_(asyncRepo_)
        , svr_(ioc_)
        , timer_(ioc_)
        , workGuard_(ioc_.get_executor())
        , timeout_(cfg.activityCheckInterval)
        , api_(ApiFactory::create())
        , launcher_(api_->createProcessLauncher())
        , spawnAgent_(cfg.spawnAgent)
        , agentLogLevel_(cfg.agentLogLevel)
        , spawnGracePeriod_(cfg.activityCheckInterval * 5)
        , status_(cfg.statusReportInterval, countingRepo_)
    {
        spdlog::trace("Report dir: {}", cfg.reportsDir);

        authHandler_.setToken(cfg.authToken);
        agentMngr_ = std::make_unique<AgentManager>(authHandler_,
                                                    dataHandler_,
                                                    svr_,
                                                    cfg.peerDropTimeout);

        core::tcp::Server::Options opts;
        opts.port = cfg.listenPort;

        svr_.onError([&](const ErrorCode& ec) {
            spdlog::error("Server error - ec: {}, msg: {}", ec.value(), ec.message());
            ioc_.stop();
        });

        svr_.listen(opts);
    }

    void run()
    {
        core::setCurrentThreadName("kidmon-server");

        // Set to never expire
        timer_.expires_at(time_point::max());
        healthCheck();
        ioc_.run();
    }

    void shutdown() noexcept
    {
        ioc_.stop();
    }

    void healthCheck()
    {
        timer_.expires_after(timeout_);
        timer_.async_wait([this](const boost::system::error_code& ec) {
            if (ec)
            {
                return; // Don't run healthCheck if timer failed/was cancelled
            }

            this->healthCheck();
        });

        try
        {
            // No per-tick logging: in steady state the check does nothing, so
            // tracing every tick is pure noise. Only the actions below (spawning
            // an agent) are worth a line.
            if (agentRunning())
            {
                // An agent is established; clear any pending-spawn marker so that
                // if it later dies we respawn promptly instead of waiting out a
                // stale grace window.
                spawnedAt_.reset();
            }
            else if (spawnAgent_ && !spawnPending())
            {
                // No authorized agent and none currently starting up. Spawn one
                // and remember when, so the next ticks don't spawn duplicates
                // (each with a fresh token that would invalidate the previous
                // agent's) while this one is still authorizing.
                const auto token = utl::generateToken(16);
                Args args = {"--agent"};
                if (!agentLogLevel_.empty())
                {
                    args.emplace_back("--log-level");
                    args.emplace_back(agentLogLevel_);
                }

                // Pass the token via the environment, not argv, so it is not
                // visible to other users in the process list.
                const Env env = {{std::string(constants::ENV_AUTH_TOKEN), token}};
                authHandler_.setToken(token);

                spdlog::info("No authorized agent; spawning one");
                launcher_->launch(core::sys::currentProcessPath(), args, env);
                spawnedAt_ = time_point::clock::now();
                status_.agentSpawned();
            }

            status_.maybeReport(*agentMngr_);
        }
        catch (const std::exception& e)
        {
            spdlog::error("Exception in healthCheck, desc: {}", e.what());
        }
    }
};

KidmonServer::Config::Config(const fs::path& appDataDir)
    : reportsDir {appDataDir / "reports"}
    , dbFile {appDataDir / "kidmon.db"}
    , activityCheckInterval {defaults::ACTIVITY_CHECK_INTERVAL}
    , peerDropTimeout {activityCheckInterval + defaults::PEER_DROP_GRACE}
    , statusReportInterval {defaults::STATUS_REPORT_INTERVAL}
    , listenPort {defaults::SERVER_PORT}
    , spawnAgent {true}
{
}

KidmonServer::KidmonServer(const Config& cfg)
{
    // A spawned agent gets a generated token. Without spawning, an empty token
    // would authorize any local client that sends an empty one.
    if (!cfg.spawnAgent && cfg.authToken.empty())
    {
        throw std::invalid_argument("Passive mode requires an authorization token");
    }

    impl_ = std::make_unique<Impl>(cfg);
}

KidmonServer::~KidmonServer()
{
    impl_.reset();
}

void KidmonServer::run()
{
    spdlog::info("Running KidmonServer");
    impl_->run();
}

void KidmonServer::shutdown() noexcept
{
    spdlog::info("Shutdown requested");
    impl_->shutdown();
}

} // namespace km
