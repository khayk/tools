
#include <duplicates/DuplicateOperation.h>
#include <duplicates/DuplicateDetector.h>
#include <duplicates/StagePrinter.h>
#include <duplicates/Utils.h>
#include <core/utils/FmtExt.h>
#include <spdlog/spdlog.h>
#include <fstream>
#include <algorithm>
#include <format>
#include <regex>
#include <vector>

namespace tools::dups {

// @todo: make scandirs in the config as vector of paths
void scanDirectories(const Config& cfg,
                     DuplicateDetector& detector,
                     Progress& progress)
{
    StopWatch sw;
    StageInfo info {.stage = Stage::Scan};
    const auto& patterns = cfg.exclusionPatterns();
    const std::vector<std::regex> exclusions(patterns.begin(), patterns.end());

    for (const auto& scanDir : cfg.scanDirs())
    {
        const auto srcDir = fs::path(scanDir).lexically_normal();
        spdlog::trace("Scanning directory: '{}'", srcDir);

        core::file::enumPathsRecursive(
            srcDir,
            exclusions,
            [&info, &sw, &detector, &progress](const auto& p,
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
                    ++info.files;
                    progress.update([&](std::ostream& os) {
                        printStage(info, sw.elapsed(), os);
                    });
                }
            });
    }

    progress.finish([&](std::ostream& os) {
        printStageDone(info, sw.elapsed(), os);
    });
    spdlog::trace("Discovered files: {}", detector.numFiles());
    spdlog::trace("Scanning took: {} ms", sw.elapsedMs());
    spdlog::trace("Nodes: {}", detector.root()->nodesCount());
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
        if (info.files < info.totalFiles)
        {
            progress.update([&](std::ostream& os) {
                printStage(info, stageSw.elapsed(), os);
            });
            return;
        }

        // The stage is over, the next one starts from here
        progress.finish([&](std::ostream& os) {
            printStageDone(info, stageSw.elapsed(), os);
        });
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
    spdlog::trace("Dumped {} files", detector.numFiles());
}

void reportDuplicates(const fs::path& reportPath, const IDuplicateGroups& detector)
{
    std::ofstream out(reportPath, std::ios::out | std::ios::binary);
    size_t totalFiles = 0;
    const auto separator = '|';
    std::ostringstream oss;
    std::vector<std::string> sortedLines;

    detector.enumGroups(
        [&out, &oss, &sortedLines, &totalFiles](const DupGroup& group) {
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

    spdlog::info("Found {} duplicate files in {} groups",
                 totalFiles - detector.numGroups(),
                 detector.numGroups());
}

} // namespace tools::dups
