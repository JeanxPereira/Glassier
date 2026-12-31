#include "../PreferencesFiles.h"

#include <windows.h>

#include <cstdlib>

// windows.h names its own.
#undef ReplaceFile

namespace Glassier::Platform::Preferences {

namespace {

constexpr const wchar_t* kLockName = L"Local\\GlassierPreferences";

//@own: a step's name and its Win32 error
bool Failed(std::string* error, const char* what) {
    const DWORD last = GetLastError();
    if (error != nullptr) *error = std::string(what) + " (error " + std::to_string(last) + ")";
    return false;
}

} // namespace

//@own: GLASSIER_PREFERENCES, else %APPDATA%\Glassier\Preferences
std::filesystem::path Folder() {
    if (const wchar_t* own = _wgetenv(L"GLASSIER_PREFERENCES"); own != nullptr && *own != L'\0') return std::filesystem::path(own);
    if (const wchar_t* roaming = _wgetenv(L"APPDATA"); roaming != nullptr && *roaming != L'\0')
        return std::filesystem::path(roaming) / L"Glassier" / L"Preferences";
    return std::filesystem::temp_directory_path() / L"Glassier" / L"Preferences";
}

//@own: the file's index, last write time and size, or zero when it is absent: what tells a reader the file changed (a replace is a new file)
std::uint64_t Stamp(const std::filesystem::path& file) {
    HANDLE handle = CreateFileW(file.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                                FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return 0;
    BY_HANDLE_FILE_INFORMATION info{};
    const bool read = GetFileInformationByHandle(handle, &info);
    CloseHandle(handle);
    if (!read) return 0;
    std::uint64_t stamp = 1469598103934665603ull;
    for (const DWORD part : {info.nFileIndexHigh, info.nFileIndexLow, info.ftLastWriteTime.dwHighDateTime, info.ftLastWriteTime.dwLowDateTime,
                             info.nFileSizeHigh, info.nFileSizeLow})
        stamp = (stamp ^ part) * 1099511628211ull;
    return stamp | 1;
}

//@own: a sibling file written and flushed, then moved over the file
bool ReplaceFile(const std::filesystem::path& file, const std::string& text, std::string* error) {
    const std::filesystem::path temporary = file.parent_path() / (file.filename().wstring() + L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp");
    HANDLE out = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (out == INVALID_HANDLE_VALUE) return Failed(error, "cannot write the preferences");
    DWORD written = 0;
    bool done = WriteFile(out, text.data(), static_cast<DWORD>(text.size()), &written, nullptr) && written == text.size() && FlushFileBuffers(out);
    if (!done) Failed(error, "cannot write the preferences");
    CloseHandle(out);
    if (done && !MoveFileExW(temporary.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) done = Failed(error, "cannot replace the preferences");
    if (!done) DeleteFileW(temporary.c_str());
    return done;
}

struct DomainLock::Held {
    HANDLE mutex = nullptr;
};

//@own: the named mutex taken; an abandoned one (its holder died) is taken as well
DomainLock::DomainLock() : held_(std::make_unique<Held>(CreateMutexW(nullptr, FALSE, kLockName))) {
    if (held_->mutex != nullptr) WaitForSingleObject(held_->mutex, INFINITE);
}

//@own: the named mutex given back
DomainLock::~DomainLock() {
    if (held_->mutex != nullptr) ReleaseMutex(held_->mutex), CloseHandle(held_->mutex);
}

struct FolderWatch::State {
    HANDLE stop = nullptr, change = INVALID_HANDLE_VALUE;
    bool told = false;   // a change was answered: the next is asked for first
};

//@own: FindFirstChangeNotification on the folder, and an event that ends the wait
FolderWatch::FolderWatch(const std::filesystem::path& folder) : state_(std::make_unique<State>()) {
    state_->stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    state_->change = FindFirstChangeNotificationW(folder.c_str(), FALSE, FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_SIZE);
}

//@own: both handles closed
FolderWatch::~FolderWatch() {
    if (state_->change != INVALID_HANDLE_VALUE) FindCloseChangeNotification(state_->change);
    if (state_->stop != nullptr) CloseHandle(state_->stop);
}

//@own: the next change, or the end
bool FolderWatch::Wait() {
    if (state_->change == INVALID_HANDLE_VALUE) return false;
    if (state_->told && !FindNextChangeNotification(state_->change)) return false;
    const HANDLE handles[2] = {state_->stop, state_->change};
    state_->told = WaitForMultipleObjects(2, handles, FALSE, INFINITE) == WAIT_OBJECT_0 + 1;
    return state_->told;
}

//@own: the end
void FolderWatch::Stop() { SetEvent(state_->stop); }

} // namespace Glassier::Platform::Preferences
