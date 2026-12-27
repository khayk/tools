#include <core/utils/Trash.h>

#include <stdexcept>

// @todo:hayk - implement for Windows and Linux, see item 10 in
// duplicates/improvements.txt

namespace core::file {

bool isTrashSupported() noexcept
{
    return false;
}

fs::path moveToTrash(const fs::path& /*file*/)
{
    throw std::runtime_error("Moving to the trash is not supported on this platform");
}

} // namespace core::file
