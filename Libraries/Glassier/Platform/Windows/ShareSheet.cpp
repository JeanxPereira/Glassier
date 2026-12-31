#include <Glassier/Platform/ShareSheet.h>

#include <cstdio>
#include <string_view>
#include <utility>

#include <windows.h>
#include <shellapi.h>
#include <shobjidl_core.h>

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#include <winrt/Windows.ApplicationModel.DataTransfer.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Storage.h>
#pragma clang diagnostic pop

namespace Glassier::Platform {

namespace {

namespace Transfers = winrt::Windows::ApplicationModel::DataTransfer;

//@own: a text as WinRT has it
winrt::hstring Wide(std::string_view utf8) { return winrt::to_hstring(utf8); }

//@own: a WinRT failure in words
std::string Why(const winrt::hresult_error& error) {
    char code[32];
    std::snprintf(code, sizeof code, " (0x%08X)", static_cast<unsigned>(error.code().value));
    return winrt::to_string(error.message()) + code;
}

//@own: the files are opened while the sheet waits
winrt::fire_and_forget Fill(Transfers::DataRequest request, SharedItems items, std::function<void(std::string)> failed) {
    const auto deferral = request.GetDeferral();
    try {
        const Transfers::DataPackage data = request.Data();
        data.Properties().Title(Wide(items.title.empty() ? !items.address.empty() ? items.address : items.text.substr(0, 60) : items.title));
        if (!items.text.empty()) data.SetText(Wide(items.text));
        if (!items.address.empty()) data.SetWebLink(winrt::Windows::Foundation::Uri(Wide(items.address)));
        if (!items.files.empty()) {
            const auto files = winrt::single_threaded_vector<winrt::Windows::Storage::IStorageItem>();
            for (const std::string& file : items.files) files.Append(co_await winrt::Windows::Storage::StorageFile::GetFileFromPathAsync(Wide(file)));
            data.SetStorageItems(files);
        }
    } catch (const winrt::hresult_error& error) {
        request.FailWithDisplayText(error.message());
        if (failed) failed(Why(error));
    }
    deferral.Complete();
}

} // namespace

//@own: from Windows 10
bool HasShareSheet() { return true; }

//@own: DataTransferManager for a window, which asks for the data once the sheet is up
void OpenShareSheet(SharedItems items, std::function<void(std::string)> failed) {
    const HWND window = GetActiveWindow();
    if (window == nullptr) {
        if (failed) failed("no window of the program is active");
        return;
    }
    try {
        const auto sheets = winrt::get_activation_factory<Transfers::DataTransferManager, IDataTransferManagerInterop>();
        Transfers::DataTransferManager manager{nullptr};
        winrt::check_hresult(sheets->GetForWindow(window, winrt::guid_of<Transfers::DataTransferManager>(), winrt::put_abi(manager)));
        // One request to a sheet.
        const auto token = std::make_shared<winrt::event_token>();
        *token = manager.DataRequested([items = std::move(items), failed, token](const Transfers::DataTransferManager& from, const Transfers::DataRequestedEventArgs& asked) {
            Fill(asked.Request(), items, failed);
            from.DataRequested(*token);
        });
        if (const HRESULT shown = sheets->ShowShareUIForWindow(window); FAILED(shown)) {
            manager.DataRequested(*token);
            winrt::throw_hresult(shown);
        }
    } catch (const winrt::hresult_error& error) {
        if (failed) failed(Why(error));
    }
}

//@own: a mailto: address, by the shell
bool ComposeMail(const std::string& subject, const std::string& text, std::string* error) {
    const auto escaped = [](std::string_view part) {
        std::string out;
        for (const char c : part) {
            const auto byte = static_cast<unsigned char>(c);
            const bool plain = (byte >= '0' && byte <= '9') || (byte >= 'A' && byte <= 'Z') || (byte >= 'a' && byte <= 'z') || byte == '-' || byte == '_' || byte == '.' || byte == '~';
            char code[4];
            std::snprintf(code, sizeof code, "%%%02X", static_cast<unsigned>(byte));
            if (byte == '\n') out += "%0D%0A";
            else if (plain) out += c;
            else if (byte != '\r') out += code;
        }
        return out;
    };
    const winrt::hstring address = Wide("mailto:?subject=" + escaped(subject) + "&body=" + escaped(text));
    SHELLEXECUTEINFOW start{};
    start.cbSize = sizeof start, start.fMask = SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI, start.lpFile = address.c_str(), start.nShow = SW_SHOWNORMAL;
    if (ShellExecuteExW(&start)) return true;
    if (error != nullptr) *error = "the system did not open a mail program (error " + std::to_string(GetLastError()) + ")";
    return false;
}

} // namespace Glassier::Platform
