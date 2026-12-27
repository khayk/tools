#include <core/utils/Trash.h>

#include <Windows.h>
#include <ShObjIdl.h>
#include <wrl/client.h>
#include <wrl/implements.h>

#include <format>
#include <stdexcept>
#include <string>
#include <system_error>

namespace core::file {
namespace {

using namespace Microsoft::WRL;

std::string reasonOf(HRESULT hr)
{
    // The system has no text for the first two, and they are the most likely to happen
    switch (hr)
    {
        case COPYENGINE_E_SHARING_VIOLATION_SRC:
            return "The file is open in another program";
        case COPYENGINE_E_RECYCLE_BIN_NOT_FOUND:
            return "The drive has no Recycle Bin";
        default:
            return std::system_category().message(hr);
    }
}

void check(HRESULT hr)
{
    if (FAILED(hr))
    {
        throw std::runtime_error(
            std::format("{} (0x{:08x})", reasonOf(hr), static_cast<unsigned>(hr)));
    }
}

struct ComScope
{
    ComScope()
    {
        check(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED));
    }

    ~ComScope()
    {
        CoUninitialize();
    }
};

/**
 * @brief Tells whether the Recycle Bin of the drive is on and big enough for the file.
 *        If not, the shell would delete the file permanently, or ask the user.
 *
 * No API tells this, so read what is set in the properties of the Recycle Bin.
 */
bool fitsInRecycleBin(const fs::path& file)
{
    wchar_t root[MAX_PATH] {};
    wchar_t volume[MAX_PATH] {}; // \\?\Volume{GUID}\, the GUID is 38 long with braces

    if (!GetVolumePathNameW(file.c_str(), root, MAX_PATH) ||
        !GetVolumeNameForVolumeMountPointW(root, volume, MAX_PATH))
    {
        return true; // e.g. a network drive, PreDeleteItem refuses it
    }

    const auto key =
        LR"(Software\Microsoft\Windows\CurrentVersion\Explorer\BitBucket\Volume\)" +
        std::wstring(volume).substr(10, 38);

    const auto setting = [&key](const wchar_t* name, DWORD defaultValue) {
        DWORD value = 0;
        DWORD size = sizeof(value);
        const auto error = RegGetValueW(HKEY_CURRENT_USER,
                                        key.c_str(),
                                        name,
                                        RRF_RT_REG_DWORD,
                                        nullptr,
                                        &value,
                                        &size);
        return error == ERROR_SUCCESS ? value : defaultValue;
    };

    constexpr auto megabyte = 1024 * 1024;
    return setting(L"NukeOnDelete", 0) == 0 &&
           fs::file_size(file) / megabyte < setting(L"MaxCapacity", MAXDWORD);
}

/// The only way to learn where the file is in the Recycle Bin
struct RecycleSink
    : RuntimeClass<RuntimeClassFlags<ClassicCom>, IFileOperationProgressSink>
{
    ComPtr<IShellItem> recycled;

    // clang-format off
    IFACEMETHODIMP PreDeleteItem(DWORD flags, IShellItem*) override
    {
        // Without a Recycle Bin, e.g. on a USB stick, the file would be lost
        return (flags & TSF_DELETE_RECYCLE_IF_POSSIBLE) ? S_OK : COPYENGINE_E_RECYCLE_BIN_NOT_FOUND;
    }
    IFACEMETHODIMP PostDeleteItem(DWORD, IShellItem*, HRESULT, IShellItem* newItem) override
    {
        recycled = newItem;
        return S_OK;
    }

    // Not needed, but have to be there
    IFACEMETHODIMP StartOperations() override { return S_OK; }
    IFACEMETHODIMP FinishOperations(HRESULT) override { return S_OK; }
    IFACEMETHODIMP PreRenameItem(DWORD, IShellItem*, LPCWSTR) override { return S_OK; }
    IFACEMETHODIMP PostRenameItem(DWORD, IShellItem*, LPCWSTR, HRESULT, IShellItem*) override { return S_OK; }
    IFACEMETHODIMP PreMoveItem(DWORD, IShellItem*, IShellItem*, LPCWSTR) override { return S_OK; }
    IFACEMETHODIMP PostMoveItem(DWORD, IShellItem*, IShellItem*, LPCWSTR, HRESULT, IShellItem*) override { return S_OK; }
    IFACEMETHODIMP PreCopyItem(DWORD, IShellItem*, IShellItem*, LPCWSTR) override { return S_OK; }
    IFACEMETHODIMP PostCopyItem(DWORD, IShellItem*, IShellItem*, LPCWSTR, HRESULT, IShellItem*) override { return S_OK; }
    IFACEMETHODIMP PreNewItem(DWORD, IShellItem*, LPCWSTR) override { return S_OK; }
    IFACEMETHODIMP PostNewItem(DWORD, IShellItem*, LPCWSTR, LPCWSTR, DWORD, HRESULT, IShellItem*) override { return S_OK; }
    IFACEMETHODIMP UpdateProgress(UINT, UINT) override { return S_OK; }
    IFACEMETHODIMP ResetTimer() override { return S_OK; }
    IFACEMETHODIMP PauseTimer() override { return S_OK; }
    IFACEMETHODIMP ResumeTimer() override { return S_OK; }
    // clang-format on
};

} // namespace

bool isTrashSupported() noexcept
{
    return true;
}

fs::path moveToTrash(const fs::path& file)
{
    // The shell takes an empty path for the desktop
    if (!fs::is_regular_file(file))
    {
        throw std::runtime_error("Not a file");
    }

    const auto absFile = fs::absolute(file);
    if (!fitsInRecycleBin(absFile))
    {
        throw std::runtime_error(
            "The Recycle Bin of the drive is turned off or too small for the file");
    }

    const ComScope com;
    ComPtr<IShellItem> item;
    ComPtr<IFileOperation> operation;
    const auto sink = Make<RecycleSink>();

    check(SHCreateItemFromParsingName(absFile.c_str(), nullptr, IID_PPV_ARGS(&item)));
    check(CoCreateInstance(CLSID_FileOperation,
                           nullptr,
                           CLSCTX_ALL,
                           IID_PPV_ARGS(&operation)));

    // Nuke warning: if the file is about to be deleted permanently despite the checks,
    // let Windows ask the user instead of silently losing it.
    // Connected elements: page.html would take the page_files folder with it.
    check(operation->SetOperationFlags(FOFX_RECYCLEONDELETE | FOFX_EARLYFAILURE |
                                       FOF_NO_UI | FOF_WANTNUKEWARNING |
                                       FOF_NO_CONNECTED_ELEMENTS));
    check(operation->DeleteItem(item.Get(), sink.Get()));
    check(operation->PerformOperations());

    if (!sink->recycled)
    {
        throw std::runtime_error("The file wasn't moved to the Recycle Bin");
    }

    PWSTR path = nullptr;
    check(sink->recycled->GetDisplayName(SIGDN_FILESYSPATH, &path));
    const fs::path trashed(path);
    CoTaskMemFree(path);
    return trashed;
}

} // namespace core::file
