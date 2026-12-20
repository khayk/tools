#pragma once

#include <string_view>

namespace core {

/**
 * @brief Name the calling thread, so debuggers, profilers and crash reports show it.
 *
 * Only the calling thread can be named (a macOS restriction). Names are truncated
 * to the platform limit: 15 chars on Linux, 63 on macOS. Failures are ignored.
 */
void setCurrentThreadName(std::string_view name);

} // namespace core
