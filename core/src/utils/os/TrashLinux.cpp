#include <core/utils/Dirs.h>
#include <core/utils/File.h>
#include <core/utils/FmtExt.h>
#include <core/utils/Trash.h>

#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <climits>
#include <ctime>
#include <format>
#include <fstream>
#include <iomanip>
#include <stdexcept>
#include <string>
#include <string_view>

// Follows https://specifications.freedesktop.org/trash/latest/

namespace core::file {
namespace {

constexpr std::string_view INFO_EXT = ".trashinfo";

uint64_t deviceOf(const fs::path& dir)
{
    const auto id = fileId(dir);
    if (!id)
    {
        throw std::runtime_error(std::format("Unable to access: {}", dir));
    }
    return id->device;
}

fs::path findTopDir(fs::path dir)
{
    while (dir.has_relative_path() && deviceOf(dir.parent_path()) == deviceOf(dir))
    {
        dir = dir.parent_path();
    }
    return dir;
}

/// @return false if it can't be created or belongs to someone else
bool makePrivateDir(const fs::path& dir)
{
    struct stat st {};
    ::mkdir(dir.c_str(), S_IRWXU);
    return ::lstat(dir.c_str(), &st) == 0 && S_ISDIR(st.st_mode) &&
           st.st_uid == ::getuid();
}

fs::path driveTrash(const fs::path& topDir)
{
    // Shared by all users if the administrator has created it. Without the sticky bit
    // they could replace the directories of each other.
    const auto uid = std::to_string(::getuid());
    const auto shared = topDir / ".Trash";
    const auto status = fs::symlink_status(shared);
    const bool usable =
        fs::is_directory(status) &&
        (status.permissions() & fs::perms::sticky_bit) != fs::perms::none &&
        makePrivateDir(shared / uid);

    return usable ? shared / uid : topDir / (".Trash-" + uid);
}

/// The name is never used again, otherwise a restore could take a later file for this
/// one. The original name is in the info file, here it is only for convenience.
std::string makeTrashName(const fs::path& file)
{
    const auto now = std::chrono::system_clock::now().time_since_epoch();
    const auto stamp = std::to_string(now.count());
    auto name = stamp + "-" + file.filename().native();
    return name.size() + INFO_EXT.size() > NAME_MAX ? stamp : name;
}

/// Encoded like in URLs
std::string encode(const fs::path& path)
{
    std::string out;
    for (const char c : path.native())
    {
        const auto byte = static_cast<unsigned char>(c);
        const bool plain = std::isalnum(byte) || std::string_view("/-._~").contains(c);
        out += plain ? std::string(1, c) : std::format("%{:02X}", byte);
    }
    return out;
}

} // namespace

bool isTrashSupported() noexcept
{
    return true;
}

fs::path moveToTrash(const fs::path& file)
{
    if (!fs::is_regular_file(fs::symlink_status(file)))
    {
        throw std::runtime_error("Not a file");
    }

    // Without symlinks, so the parents are on the way to the top directory
    const auto dir = fs::canonical(fs::absolute(file).parent_path());
    const auto source = dir / file.filename();
    const auto dataDir = dirs::data();
    fs::create_directories(dataDir);

    // The user may have linked it to another place
    auto trash = fs::weakly_canonical(dataDir / "Trash");
    auto original = source;
    if (deviceOf(dir) != deviceOf(dataDir))
    {
        // Relative, because the drive can be mounted somewhere else
        const auto topDir = findTopDir(dir);
        trash = driveTrash(topDir);
        original = source.lexically_relative(topDir);
    }

    const auto files = trash / "files";
    const auto infos = trash / "info";
    if (!makePrivateDir(trash) || !makePrivateDir(files) || !makePrivateDir(infos))
    {
        throw std::runtime_error(std::format("Unable to use the trash: {}", trash));
    }
    if (std::ranges::mismatch(files, dir).in1 == files.end())
    {
        throw std::runtime_error("The file is already in the trash");
    }

    const auto name = makeTrashName(source);
    const auto trashed = files / name;
    const auto infoFile = infos / (name + std::string(INFO_EXT));

    std::ofstream info(infoFile, std::ios::noreplace);
    if (!info)
    {
        throw std::runtime_error(std::format("Unable to create: {}", infoFile));
    }

    try
    {
        const auto now = std::time(nullptr);
        info.exceptions(std::ios::badbit | std::ios::failbit);
        info << "[Trash Info]\nPath=" << encode(original)
             << "\nDeletionDate=" << std::put_time(std::localtime(&now), "%FT%T")
             << '\n';
        info.close();
        fs::rename(source, trashed);
    }
    catch (const std::exception&)
    {
        std::error_code ec;
        fs::remove(infoFile, ec);
        throw;
    }
    return trashed;
}

} // namespace core::file
