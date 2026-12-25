#pragma once

#include <filesystem>

namespace fs = std::filesystem;

namespace core::sys {

std::wstring activeUserName();

bool isUserInteractive() noexcept;

/**
 * @brief Tells whether the standard output goes to a file or a pipe instead of a
 *        terminal
 */
bool isOutputRedirected() noexcept;

/**
 * @brief Make the terminal interpret ANSI escape codes and UTF-8, needed only on
 *        Windows
 */
void prepareTerminal() noexcept;

std::string errorDescription(uint64_t code);

std::string constructErrorMsg(std::string_view message, uint64_t errorCode);

std::string constructLastErrorMsg(std::string_view message);

void logError(std::string_view message, uint64_t errorCode);

void logLastError(std::string_view message);

/**
 * @brief Returns current process id
 */
uint32_t currentProcessId() noexcept;

/**
 * @brief Full path of the current process
 *
 * @return Current process path with executable name.
 */
fs::path currentProcessPath();

/**
 * @brief Returns number of bytes occupied by the process with given pid
 *
 * @param pid  Process ID
 *
 * @return Allocated memory in bytes
 */
size_t processMemoryUsage(uint32_t pid);

/**
 * @brief Returns number of bytes occupied by the current process
 *
 * @return Allocated memory in bytes
 */
size_t currentProcessMemoryUsage();

/**
 * @brief Returns the peak (high-water mark) number of bytes ever occupied by the
 *        current process since it started
 *
 * @return Peak allocated memory in bytes
 */
size_t currentProcessPeakMemoryUsage();

} // namespace core::sys