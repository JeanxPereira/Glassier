#include <Glassier/Platform/FileChooser.h>

#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include <shobjidl.h>
#include <windows.h>
#include <wrl/client.h>

// IID_PPV_ARGS expands to __uuidof, a Microsoft extension token that -Wpedantic flags.
#pragma clang diagnostic ignored "-Wlanguage-extension-token"

namespace Glassier::Platform {

namespace {

//@own: a failed call as *error, and no file
std::optional<std::filesystem::path> Failed(const char* call, HRESULT hr, std::string* error) {
    if (error != nullptr) {
        char text[96];
        std::snprintf(text, sizeof(text), "%s failed: 0x%08lX", call, static_cast<unsigned long>(hr));
        *error = text;
    }
    return std::nullopt;
}

struct Apartment {
    HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    ~Apartment() {
        if (SUCCEEDED(com)) CoUninitialize();
    }
};

//@own: the dialog shown; false when it was cancelled, or failed with *error
bool Show(IFileDialog& dialog, DWORD more, std::string* error) {
    DWORD options = 0;
    if (SUCCEEDED(dialog.GetOptions(&options))) dialog.SetOptions(options | FOS_FORCEFILESYSTEM | more);
    const HRESULT hr = dialog.Show(nullptr);
    if (FAILED(hr) && hr != HRESULT_FROM_WIN32(ERROR_CANCELLED)) Failed("IFileDialog::Show", hr, error);
    return SUCCEEDED(hr);
}

//@own: an item's path in the file system
std::optional<std::filesystem::path> PathOf(IShellItem& item, std::string* error) {
    PWSTR path = nullptr;
    if (const HRESULT hr = item.GetDisplayName(SIGDN_FILESYSPATH, &path); FAILED(hr)) return Failed("GetDisplayName", hr, error);
    std::filesystem::path chosen(path);
    CoTaskMemFree(path);
    return chosen;
}

//@own: the dialog shown, and the path of the one item it answers
std::optional<std::filesystem::path> Ask(IFileDialog& dialog, DWORD more, std::string* error) {
    if (!Show(dialog, more, error)) return std::nullopt;
    Microsoft::WRL::ComPtr<IShellItem> item;
    if (const HRESULT hr = dialog.GetResult(&item); FAILED(hr)) return Failed("GetResult", hr, error);
    return PathOf(*item.Get(), error);
}

//@own: a UTF-8 text as Windows takes it
std::wstring Wide(const std::string& text) { return std::filesystem::path(std::u8string(text.begin(), text.end())).wstring(); }

//@own: the kinds of file the dialog lets one choose among
void SetKinds(IFileDialog& dialog, const std::vector<FileKind>& kinds) {
    std::vector<std::pair<std::wstring, std::wstring>> texts;
    for (const FileKind& kind : kinds) {
        std::wstring patterns;
        for (const std::string& extension : kind.extensions) patterns += (patterns.empty() ? L"*." : L";*.") + Wide(extension);
        texts.emplace_back(Wide(kind.name), patterns.empty() ? L"*.*" : std::move(patterns));
    }
    std::vector<COMDLG_FILTERSPEC> types;
    for (const auto& [name, patterns] : texts) types.push_back({name.c_str(), patterns.c_str()});
    if (!types.empty()) dialog.SetFileTypes(static_cast<UINT>(types.size()), types.data());
}

//@own: IFileOpenDialog filtered to the extensions; null with *error
Microsoft::WRL::ComPtr<IFileOpenDialog> OpenDialog(const std::string& name, const std::vector<std::string>& extensions, std::string* error) {
    Microsoft::WRL::ComPtr<IFileOpenDialog> dialog;
    const HRESULT hr = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog));
    if (FAILED(hr)) return Failed("CoCreateInstance(FileOpenDialog)", hr, error), nullptr;
    if (!extensions.empty()) SetKinds(*dialog.Get(), {{name, extensions}});
    return dialog;
}

} // namespace

//@own: one file, on an apartment of its own
std::optional<std::filesystem::path> ChooseFile(const std::string& name, const std::vector<std::string>& extensions, std::string* error) {
    const Apartment apartment;
    if (FAILED(apartment.com) && apartment.com != RPC_E_CHANGED_MODE) return Failed("CoInitializeEx", apartment.com, error);
    const Microsoft::WRL::ComPtr<IFileOpenDialog> dialog = OpenDialog(name, extensions, error);
    return dialog ? Ask(*dialog.Get(), FOS_FILEMUSTEXIST, error) : std::nullopt;
}

//@own: the same dialog with several files chosen at once; their paths in the dialog's order
std::vector<std::filesystem::path> ChooseFiles(const std::string& name, const std::vector<std::string>& extensions, std::string* error) {
    const Apartment apartment;
    if (FAILED(apartment.com) && apartment.com != RPC_E_CHANGED_MODE) return Failed("CoInitializeEx", apartment.com, error), std::vector<std::filesystem::path>{};
    const Microsoft::WRL::ComPtr<IFileOpenDialog> dialog = OpenDialog(name, extensions, error);
    if (!dialog || !Show(*dialog.Get(), FOS_FILEMUSTEXIST | FOS_ALLOWMULTISELECT, error)) return {};
    Microsoft::WRL::ComPtr<IShellItemArray> items;
    DWORD count = 0;
    HRESULT hr = dialog->GetResults(&items);
    if (SUCCEEDED(hr)) hr = items->GetCount(&count);
    if (FAILED(hr)) return Failed("GetResults", hr, error), std::vector<std::filesystem::path>{};
    std::vector<std::filesystem::path> chosen;
    for (DWORD i = 0; i < count; ++i) {
        Microsoft::WRL::ComPtr<IShellItem> item;
        if (FAILED(hr = items->GetItemAt(i, &item))) return Failed("GetItemAt", hr, error), std::vector<std::filesystem::path>{};
        std::optional<std::filesystem::path> path = PathOf(*item.Get(), error);
        if (!path) return {};
        chosen.push_back(std::move(*path));
    }
    return chosen;
}

//@own: the image types WIC decodes
std::optional<std::filesystem::path> ChooseImageFile(std::string* error) {
    return ChooseFile("Images", {"jpg", "jpeg", "png", "heic", "heif", "tif", "tiff", "bmp", "gif", "webp"}, error);
}

//@own: IFileOpenDialog on its own apartment, for folders
std::optional<std::filesystem::path> ChooseFolder(std::string* error) {
    const Apartment apartment;
    if (FAILED(apartment.com) && apartment.com != RPC_E_CHANGED_MODE) return Failed("CoInitializeEx", apartment.com, error);
    Microsoft::WRL::ComPtr<IFileOpenDialog> dialog;
    const HRESULT hr = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog));
    if (FAILED(hr)) return Failed("CoCreateInstance(FileOpenDialog)", hr, error);
    return Ask(*dialog.Get(), FOS_PICKFOLDERS | FOS_PATHMUSTEXIST, error);
}

//@own: IFileSaveDialog on its own apartment; the extension it adds follows the kind chosen in it
std::optional<std::filesystem::path> ChooseFileToSave(const std::string& name, const std::vector<FileKind>& kinds, std::string* error) {
    const Apartment apartment;
    if (FAILED(apartment.com) && apartment.com != RPC_E_CHANGED_MODE) return Failed("CoInitializeEx", apartment.com, error);
    Microsoft::WRL::ComPtr<IFileSaveDialog> dialog;
    const HRESULT hr = CoCreateInstance(CLSID_FileSaveDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog));
    if (FAILED(hr)) return Failed("CoCreateInstance(FileSaveDialog)", hr, error);
    SetKinds(*dialog.Get(), kinds);
    if (!kinds.empty() && !kinds.front().extensions.empty()) dialog->SetDefaultExtension(Wide(kinds.front().extensions.front()).c_str());
    dialog->SetFileName(Wide(name).c_str());
    return Ask(*dialog.Get(), FOS_OVERWRITEPROMPT, error);
}

} // namespace Glassier::Platform
