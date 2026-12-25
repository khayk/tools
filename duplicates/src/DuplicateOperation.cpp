
#include <duplicates/DuplicateOperation.h>
#include <duplicates/DuplicateDetector.h>
#include <duplicates/Utils.h>
#include <core/utils/FmtExt.h>
#include <core/utils/Str.h>
#include <spdlog/spdlog.h>
#include <fstream>
#include <algorithm>
#include <format>

using namespace std::literals;
using core::str::humanizeBytes;
using core::str::humanizeDuration;

namespace tools::dups {

// @todo: make scandirs in the config as vector of paths
void scanDirectories(const Config& cfg,
                     DuplicateDetector& detector,
                     Progress& progress)
{
    StopWatch sw;
    size_t numFiles = 0;
    const auto print = [&numFiles](std::ostream& os) {
        os << "Scanning: " << numFiles << " files";
    };

    for (const auto& scanDir : cfg.scanDirs())
    {
        const auto srcDir = fs::path(scanDir).lexically_normal();
        spdlog::info("Scanning directory: '{}'", srcDir);

        core::file::enumPathsRecursive(
            srcDir,
            cfg.exclusionPatterns(),
            [&numFiles, &detector, &progress, &print](const auto& p,
                                                      const std::error_code& ec) {
                if (ec)
                {
                    spdlog::error("Error: '{}' while processing path: '{}'",
                                  ec.message(),
                                  p);
                    return;
                }

                if (fs::is_regular_file(p))
                {
                    detector.addFile(p);
                    ++numFiles;
                    progress.update(print);
                }
            });
    }

    progress.finish(print);
    spdlog::info("Discovered files: {}", detector.numFiles());
    spdlog::trace("Scanning took: {} ms", sw.elapsedMs());
    spdlog::trace("Nodes: {}", detector.root()->nodesCount());
}


void printStage(const StageInfo& info,
                std::chrono::milliseconds elapsed,
                std::ostream& os)
{
    // A file may grow after its size was read, hence done can exceed total
    const auto percent = [](size_t done, size_t total) {
        return done >= total ? size_t {100} : done * 100 / total;
    };

    os << stage2str(info.stage) << ": ";

    if (info.totalBytes == 0)
    {
        os << std::format("{} / {} files ({}%)",
                          info.files,
                          info.totalFiles,
                          percent(info.files, info.totalFiles));
        return;
    }

    os << std::format("{} / {} ({}%), {} / {} files",
                      humanizeBytes(info.bytes),
                      humanizeBytes(info.totalBytes),
                      percent(info.bytes, info.totalBytes),
                      info.files,
                      info.totalFiles);

    // Too early to tell the speed
    if (elapsed < 1s)
    {
        return;
    }

    const size_t speed = info.bytes * 1000 / static_cast<size_t>(elapsed.count());
    os << std::format(", {}/s", humanizeBytes(speed));

    if (speed == 0 || info.bytes >= info.totalBytes)
    {
        return;
    }

    const std::chrono::seconds left((info.totalBytes - info.bytes) / speed);
    if (left > 0s)
    {
        os << std::format(", {} left", humanizeDuration(left));
    }
}

void detectDuplicates(const Config& cfg,
                      IDuplicateDetector& detector,
                      Progress& progress)
{
    if (cfg.skipDetection())
    {
        spdlog::warn("Skip duplicate detection");
        return;
    }

    StopWatch sw;
    const Options opts {.minSizeBytes = cfg.minFileSizeBytes(),
                        .maxSizeBytes = cfg.maxFileSizeBytes(),
                        .threads = cfg.threads()};

    spdlog::trace("Detecting duplicates...");
    StopWatch stageSw;
    detector.detect(opts, [&](const StageInfo& info) {
        const auto print = [&](std::ostream& os) {
            printStage(info, stageSw.elapsed(), os);
        };

        if (info.files < info.totalFiles)
        {
            progress.update(print);
            return;
        }

        // The stage is over, the next one starts from here
        progress.finish(print);
        stageSw.restart();
    });

    spdlog::trace("Detection took: {} ms", sw.elapsedMs());
}

void outputFiles(const fs::path& allFiles, const DuplicateDetector& detector)
{
    if (allFiles.empty())
    {
        // File to dump paths of all scanned files
        spdlog::warn("Skip dumping paths of all scanned files");
        return;
    }

    spdlog::trace("Dumping paths of all scanned files to: '{}'", allFiles);
    std::ofstream outf(allFiles, std::ios::out | std::ios::binary);

    if (!outf)
    {
        const auto s = std::format("Unable to open file: '{}'", allFiles);
        throw std::system_error(
            std::make_error_code(std::errc::no_such_file_or_directory),
            s);
    }

    util::outputTree(detector.root(), outf);
    spdlog::info("Dumped {} files", detector.numFiles());
}

void reportDuplicates(const fs::path& reportPath, const IDuplicateGroups& detector)
{
    std::ofstream out(reportPath, std::ios::out | std::ios::binary);
    size_t totalFiles = 0;
    const auto separator = '|';
    std::ostringstream oss;
    std::vector<std::string> sortedLines;

    detector.enumGroups([&out, &oss, &sortedLines, &totalFiles](const DupGroup& group) {
        totalFiles += group.entries.size();
        sortedLines.clear();

        for (const auto& e : group.entries)
        {
            oss.str("");
            oss << group.groupId << separator
                << std::string_view(e.sha256).substr(0, 16) << separator << e.size
                << separator << core::file::path2s(e.file);
            sortedLines.emplace_back(oss.str());
        }

        std::ranges::sort(sortedLines);
        for (const auto& line : sortedLines)
        {
            out << line << '\n';
        }

        out << '\n';
        return true;
    });

    spdlog::info("Detected {} duplicates groups", detector.numGroups());
    spdlog::info("All groups combined have: {} files", totalFiles);
    spdlog::info("In other words: {} duplicate files",
                 totalFiles - detector.numGroups());
}

} // namespace tools::dups
