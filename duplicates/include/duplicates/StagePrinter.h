#pragma once

#include <duplicates/IDuplicates.h>

#include <chrono>
#include <ostream>

namespace tools::dups {

/**
 * @brief Print a single line telling what is done and what is left in the stage
 *
 * @param info    The state of the stage
 * @param elapsed Time since the beginning of the stage
 * @param os      The stream to print to, a terminal supporting ANSI escape codes
 */
void printStage(const StageInfo& info,
                std::chrono::milliseconds elapsed,
                std::ostream& os);

/**
 * @brief Print a summary of the finished stage, see printStage for the arguments
 */
void printStageDone(const StageInfo& info,
                    std::chrono::milliseconds elapsed,
                    std::ostream& os);

} // namespace tools::dups
