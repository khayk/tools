#include <core/utils/File.h>
#include "FileDetail.h"
#include <core/utils/Dirs.h>
#include <core/utils/Str.h>
#include <core/utils/Sys.h>
#include <core/utils/FmtExt.h>
#include <core/utils/Number.h>

#include <algorithm>
#include <format>
#include <filesystem>
#include <fstream>
#include <atomic>
#include <regex>
#include <stdexcept>
#include <utility>

#ifdef _WIN32
    #ifndef WIN32_LEAN_AND_MEAN
        #define WIN32_LEAN_AND_MEAN
    #endif
    #ifndef NOMINMAX
        #define NOMINMAX
    #endif
    #include <windows.h>
#else
    #include <sys/stat.h>
#endif

namespace core::file {

bool open(const fs::path& file,
          const std::ios_base::openmode mode,
          std::ifstream& ifs,
          std::error_code& ec)
{
    ec.clear();
    if (!fs::exists(file, ec))
    {
        ec = std::make_error_code(std::errc::no_such_file_or_directory);
        return false;
    }

    ifs.open(file, mode);

    if (!ifs)
    {
        ec = std::make_error_code(std::errc::permission_denied);
    }

    return !ec;
}

void open(const fs::path& file, const std::ios_base::openmode mode, std::ofstream& ofs)
{
    ofs.open(file, mode);

    if (!ofs)
    {
        const auto s = std::format("Unable to open file: {}", file);
        throw std::system_error(
            std::make_error_code(std::errc::no_such_file_or_directory),
            s);
    }
}


void write(const fs::path& file, const char* const data, size_t size)
{
    std::ofstream ofs;
    open(file, std::ios::out | std::ios::binary, ofs);
    ofs.write(data, static_cast<std::streamsize>(size));
}

void write(const fs::path& file, const std::string_view data)
{
    write(file, data.data(), data.size());
}


void append(const fs::path& file, const char* const data, size_t size)
{
    std::ofstream ofs;
    open(file, std::ios::app | std::ios::binary, ofs);
    ofs.write(data, static_cast<std::streamsize>(size));
}

void append(const fs::path& file, std::string_view data)
{
    append(file, data.data(), data.size());
}


bool read(const fs::path& file, std::string& data, std::error_code& ec)
{
    std::ifstream ifs;
    if (!open(file, std::ios::in | std::ios::binary, ifs, ec))
    {
        return false;
    }

    // Determine the size of the file
    ifs.seekg(0, std::ios::end);
    if (ifs.tellg() < 0)
    {
        ec.assign(static_cast<int>(std::errc::invalid_seek), std::iostream_category());
        return false;
    }

    data.resize(static_cast<size_t>(ifs.tellg()));
    ifs.seekg(0, std::ios::beg);

    // Read the content of the file
    ifs.read(data.data(), static_cast<std::streamsize>(data.size()));

    // Make sure we red all available data
    if (std::cmp_not_equal(static_cast<std::streamoff>(ifs.tellg()), data.size()))
    {
        ec.assign(static_cast<int>(std::errc::invalid_seek), std::iostream_category());
        return false;
    }

    return true;
}

void readLines(const fs::path& file, const LineCb& cb)
{
    // A plain read, not a memory map: on Windows boost's mapped_file denies other
    // writers, so a file that is being appended to could not be read.
    std::string data;
    std::error_code ec;
    if (!read(file, data, ec))
    {
        throw std::system_error(ec, std::format("Unable to read: {}", file));
    }

    std::string line;
    const auto* f = data.data();
    const auto* e = f + data.size();

    while (f && f != e)
    {
        const auto* p =
            static_cast<const char*>(memchr(f, '\n', static_cast<size_t>(e - f)));
        if (p)
        {
            line.assign(f, p);
            f = p + 1;
        }
        else
        {
            line.assign(f, e);
            f = p;
        }

        if (!cb(line))
        {
            return;
        }
    }
}


std::string path2s(const fs::path& path)
{
    return std::string(str::u8tos(path.u8string()));
}


fs::path constructTempPath(std::string_view namePrefix, const fs::path& tempDir)
{
    static std::atomic_uint64_t count = 0;
    fs::path path = tempDir.empty() ? dirs::temp() : tempDir;

    std::string name;

    if (!namePrefix.empty())
    {
        name = namePrefix;
        name.push_back('-');
    }
    else
    {
        name += "tmp-";
    }

    name += num::num2s(sys::currentProcessId());
    name += "-";

    uint64_t n = count.fetch_add(1, std::memory_order_relaxed);

    for (int i = 0; i < 6; ++i)
    {
        name.push_back(static_cast<char>('a' + (n % 26)));
        n /= 26;
    }

    path /= name;
    return path.lexically_normal();
}


Path::Path() noexcept
    : owner_ {false}
{
}


Path::Path(fs::path p) noexcept
    : path_ {std::move(p)}
{
}


const fs::path& Path::path() const noexcept
{
    return path_;
}


bool Path::isOwner() const noexcept
{
    return owner_;
}


void Path::dropOwnership() noexcept
{
    owner_ = false;
}


void Path::takeOwnership(const fs::path& newPath)
{
    path_ = newPath;
    owner_ = true;
}


ScopedDir::ScopedDir(fs::path dirPath)
    : Path {std::move(dirPath)}
{
}

ScopedDir::~ScopedDir()
{
    if (isOwner() && !path().empty())
    {
        std::error_code ec;
        fs::remove_all(path(), ec);
    }
}


TempDir::TempDir(const std::string_view namePrefix,
                 const CreateMode createMode,
                 const fs::path& tempDir)
    : ScopedDir {constructTempPath(namePrefix, tempDir)}
{
    if (createMode == CreateMode::Auto)
    {
        fs::create_directories(path());
    }
}


bool shouldExclude(const fs::path& path, const std::vector<std::regex>& rules)
{
    const std::string pathStr = path.string();

    return std::ranges::any_of(rules, [&pathStr](const auto& rule) {
        return std::regex_search(pathStr, rule);
    });
}


// Runs for every path, so it has to be cheap
bool isTrashDir(const fs::path& path)
{
    const auto name = path2s(path.filename());

    return name == ".Trash" || name == ".Trashes" ||           // macOS
           name == "$RECYCLE.BIN" || name == "$Recycle.Bin" || // Windows
           name.starts_with(".Trash-") ||                      // Linux, other drives
           (name == "Trash" && path.parent_path().filename() == "share");
}


void enumPathsRecursive(const fs::path& dir,
                        const std::vector<std::regex>& exclusionPatterns,
                        const PathCallback& cb)
{
    std::error_code ec {};
    fs::recursive_directory_iterator it(dir,
                                        fs::directory_options::skip_permission_denied,
                                        ec);
    if (ec)
    {
        cb(dir, ec);
        return;
    }

    const fs::recursive_directory_iterator end;

    while (it != end)
    {
        const auto& currentPath = it->path();
        std::error_code statusEc {};

        if (isTrashDir(currentPath) || shouldExclude(currentPath, exclusionPatterns) ||
            it->is_symlink(statusEc))
        {
            // Skip the entry and, if it is a directory, do not descend into it.
            it.disable_recursion_pending();
        }
        else
        {
            cb(currentPath, statusEc);
        }

        it.increment(ec);
        if (ec)
        {
            cb(currentPath, ec);
            return;
        }
    }
}

namespace detail {

std::string buildOpenDirCommand(const fs::path& path)
{
    std::string spath;
    if (fs::is_regular_file(path))
    {
        spath = path2s(path.parent_path());
    }
    else if (fs::is_directory(path))
    {
        spath = path2s(path);
    }
    else
    {
        throw std::runtime_error(
            std::format("Unable to navigate directory: {}", path2s(path)));
    }

#ifdef _WIN32
    return "explorer \"" + spath + "\"";
#elif __APPLE__
    return "open \"" + spath + "\"";
#else
    return "xdg-open \"" + spath + "\"";
#endif
}

std::string buildNavigateFileCommand(const fs::path& file)
{
    const std::string path = path2s(file);

#ifdef _WIN32
    return "explorer /select,\"" + path + "\"";
#elif __APPLE__
    return "open -R \"" + path + "\"";
#else
    constexpr auto pattern = "dbus-send --session --dest=org.freedesktop.FileManager1"
                             " --type=method_call --print-reply"
                             " /org/freedesktop/FileManager1"
                             " org.freedesktop.FileManager1.ShowItems"
                             " array:string:\"file://{}\" string:\"\"";
    return std::format(pattern, path);
#endif
}

} // namespace detail

std::optional<FileId> fileId(const fs::path& path)
{
#ifdef _WIN32
    HANDLE handle =
        ::CreateFileW(path.c_str(),
                      0,
                      FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                      nullptr,
                      OPEN_EXISTING,
                      FILE_FLAG_BACKUP_SEMANTICS,
                      nullptr);
    if (handle == INVALID_HANDLE_VALUE)
    {
        return std::nullopt;
    }

    BY_HANDLE_FILE_INFORMATION info {};
    const bool ok = ::GetFileInformationByHandle(handle, &info);
    ::CloseHandle(handle);

    if (!ok)
    {
        return std::nullopt;
    }

    return FileId {
        static_cast<uint64_t>(info.dwVolumeSerialNumber),
        (static_cast<uint64_t>(info.nFileIndexHigh) << 32) | info.nFileIndexLow};
#else
    struct stat st {};
    if (::stat(path.c_str(), &st) != 0)
    {
        return std::nullopt;
    }

    return FileId {static_cast<uint64_t>(st.st_dev), static_cast<uint64_t>(st.st_ino)};
#endif
}

void openDirectory(const fs::path& path)
{
    std::ignore = std::system(detail::buildOpenDirCommand(path).c_str());
}

void navigateFile(const fs::path& file)
{
    std::ignore = std::system(detail::buildNavigateFileCommand(file).c_str());
}

} // namespace core::file