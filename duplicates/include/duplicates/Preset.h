#pragma once

#include <duplicates/Config.h>

namespace tools::dups {

struct DeletionState;

/**
 * @brief Load the settings of the preset into the configuration
 *
 * Throws if the file is missing or is not a valid preset.
 */
void loadPreset(const fs::path& file, Config& cfg);

/**
 * @brief Save the configuration as a preset
 *
 * Dry run, rules only and the output files are not part of a preset.
 */
void savePreset(const fs::path& file, const Config& cfg);

/**
 * @brief Save every later change of the rules in the preset
 *
 * Nothing else is saved, so the command line flags stay out of it.
 */
void watchChanges(const fs::path& file, DeletionState& rules);

} // namespace tools::dups
