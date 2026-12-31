#pragma once

// What the preferences ask of the system's files (Windows/Preferences.cpp, Linux/Preferences.cpp).
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>

namespace Glassier::Platform::Preferences {

// $GLASSIER_PREFERENCES, else the user's folder for them.
std::filesystem::path Folder();
// The file's identity, last write time and size as one number, zero when it is absent: what tells a reader the file changed (a replace is a
// new file).
std::uint64_t Stamp(const std::filesystem::path& file);
// The file replaced whole: a sibling written and flushed, then moved over it. False and *error, the failed step, otherwise.
bool ReplaceFile(const std::filesystem::path& file, const std::string& text, std::string* error);

// The lock every process of the user takes around a read-modify-write, held for a scope.
class DomainLock {
public:
    DomainLock();
    ~DomainLock();
    DomainLock(const DomainLock&) = delete;
    DomainLock& operator=(const DomainLock&) = delete;

private:
    struct Held;
    std::unique_ptr<Held> held_;
};

// A folder's writes and renames.
class FolderWatch {
public:
    explicit FolderWatch(const std::filesystem::path& folder);
    ~FolderWatch();
    FolderWatch(const FolderWatch&) = delete;
    FolderWatch& operator=(const FolderWatch&) = delete;
    // Blocks until something in the folder changes; false once stopped, or when the folder cannot be watched.
    bool Wait();
    // From another thread.
    void Stop();

private:
    struct State;
    std::unique_ptr<State> state_;
};

} // namespace Glassier::Platform::Preferences
