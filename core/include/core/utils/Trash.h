#pragma once

#include <filesystem>

namespace fs = std::filesystem;

namespace core::file {

/**
 * @brief Tells whether moveToTrash works on this platform.
 */
bool isTrashSupported() noexcept;

/**
 * @brief Move the file to the trash of the drive it is on, so nothing is copied.
 *
 * @return Where the file is now. The trash renames it if the name is already taken.
 * @throw std::runtime_error if the file can't be moved, e.g. the drive has no trash.
 *        The file stays where it was, unless the message says it is in the trash.
 */
fs::path moveToTrash(const fs::path& file);

} // namespace core::file
