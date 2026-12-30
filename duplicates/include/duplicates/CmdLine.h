#pragma once

#include <duplicates/Config.h>
#include <duplicates/Progress.h>
#include <cxxopts.hpp>

#include <optional>
#include <ostream>

namespace tools::dups {

/**
 * @brief Define valid set of program options
 *
 * @param opts The options to be altered
 */
void defineOptions(cxxopts::Options& opts);

/**
 * @brief Initialize configuration based on command line arguments
 *
 * @param opts Parsed and ready to use command line options
 * @param cfg The configuration to be populated
 */
void populateConfig(const cxxopts::ParseResult& opts, Config& cfg);

/**
 * @brief Run the hidden benchmark/metrics review if requested
 *
 * When the hidden --metrics-file option is supplied, loads the listed paths
 * into a detector and logs resource usage, then signals the caller to exit.
 * This is a debug-only feature kept out of the normal scan/delete pipeline.
 *
 * @param opts Parsed and ready to use command line options
 * @return true if the metrics review ran (caller should exit), false otherwise
 */
bool runMetricsReview(const cxxopts::ParseResult& opts);

/**
 * @brief Save the configuration as a preset if --save-preset is given
 *
 * An existing file is replaced.
 *
 * @param opts Parsed and ready to use command line options
 * @param cfg Populated configuration
 * @return true if the preset is saved (caller should exit), false otherwise
 */
bool runSavePreset(const cxxopts::ParseResult& opts, const Config& cfg);

/**
 * @brief Run the --list-runs and --restore commands if requested
 *
 * Both work on the runs kept in the cache directory and replace the normal
 * scan/delete pipeline. --restore honours the configured dry-run setting.
 *
 * @param opts Parsed and ready to use command line options
 * @param cfg Populated configuration
 * @param progress Displays the progress of the restore
 * @param out Stream for the listing and summary
 * @return The process exit code if a command ran (caller should exit):
 *         0 on success (and always for a dry run), 2 if a restore left
 *         conflicts or failures behind or could not tidy up the run.
 *         std::nullopt if no restore command was requested.
 */
std::optional<int> runRestoreCommands(const cxxopts::ParseResult& opts,
                                      const Config& cfg,
                                      Progress& progress,
                                      std::ostream& out);

} // namespace tools::dups
