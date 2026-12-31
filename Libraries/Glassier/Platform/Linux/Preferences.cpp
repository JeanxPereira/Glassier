#include "../PreferencesFiles.h"
#include "UserFolders.h"

#include <cerrno>
#include <cstring>

#include <fcntl.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/file.h>
#include <sys/inotify.h>
#include <sys/stat.h>
#include <unistd.h>

namespace Glassier::Platform::Preferences {

namespace {

//@own: a step's name and errno
bool Failed(std::string* error, const char* what) {
    const int last = errno;
    if (error != nullptr) *error = std::string(what) + " (" + std::strerror(last) + ")";
    return false;
}

} // namespace

//@own: GLASSIER_PREFERENCES, else $XDG_CONFIG_HOME/Glassier/Preferences
std::filesystem::path Folder() {
    if (const char* own = std::getenv("GLASSIER_PREFERENCES"); own != nullptr && *own != '\0') return std::filesystem::path(own);
    const std::filesystem::path config = UserFolder("XDG_CONFIG_HOME", ".config");
    return (config.empty() ? std::filesystem::temp_directory_path() : config) / "Glassier" / "Preferences";
}

//@own: the file's inode, last write time and size
std::uint64_t Stamp(const std::filesystem::path& file) {
    struct stat about{};
    if (stat(file.c_str(), &about) != 0) return 0;
    std::uint64_t stamp = 1469598103934665603ull;
    for (const std::uint64_t part : {static_cast<std::uint64_t>(about.st_ino), static_cast<std::uint64_t>(about.st_mtim.tv_sec),
                                     static_cast<std::uint64_t>(about.st_mtim.tv_nsec), static_cast<std::uint64_t>(about.st_size)})
        stamp = (stamp ^ part) * 1099511628211ull;
    return stamp | 1;
}

//@own: a sibling file written and flushed, then renamed over the file
bool ReplaceFile(const std::filesystem::path& file, const std::string& text, std::string* error) {
    const std::filesystem::path temporary = file.string() + "." + std::to_string(getpid()) + ".tmp";
    const int out = open(temporary.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (out < 0) return Failed(error, "cannot write the preferences");
    bool done = true;
    for (std::size_t at = 0; done && at < text.size();) {
        const ssize_t written = write(out, text.data() + at, text.size() - at);
        if (written > 0) at += static_cast<std::size_t>(written);
        else if (errno != EINTR) done = Failed(error, "cannot write the preferences");
    }
    if (done && fsync(out) != 0) done = Failed(error, "cannot write the preferences");
    close(out);
    if (done && rename(temporary.c_str(), file.c_str()) != 0) done = Failed(error, "cannot replace the preferences");
    if (!done) unlink(temporary.c_str());
    return done;
}

struct DomainLock::Held {
    int file = -1;
};

//@own: a lock file in the runtime folder locked; its holder's death gives it back
DomainLock::DomainLock() : held_(std::make_unique<Held>()) {
    std::filesystem::path folder = UserFolder("XDG_RUNTIME_DIR", ".cache");
    if (folder.empty()) folder = std::filesystem::temp_directory_path();
    held_->file = open((folder / "GlassierPreferences.lock").c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (held_->file < 0) return;
    while (flock(held_->file, LOCK_EX) != 0 && errno == EINTR) {}
}

//@own: the lock given back with its descriptor
DomainLock::~DomainLock() {
    if (held_->file >= 0) close(held_->file);
}

struct FolderWatch::State {
    int stop = -1, change = -1;
};

//@own: inotify on the folder, and an event that ends the wait
FolderWatch::FolderWatch(const std::filesystem::path& folder) : state_(std::make_unique<State>()) {
    state_->stop = eventfd(0, EFD_CLOEXEC);
    state_->change = inotify_init1(IN_CLOEXEC | IN_NONBLOCK);
    if (state_->change >= 0 && inotify_add_watch(state_->change, folder.c_str(), IN_CLOSE_WRITE | IN_MOVED_TO | IN_MOVED_FROM | IN_DELETE) < 0)
        close(state_->change), state_->change = -1;
}

//@own: both descriptors closed
FolderWatch::~FolderWatch() {
    if (state_->change >= 0) close(state_->change);
    if (state_->stop >= 0) close(state_->stop);
}

//@own: the next change, or the end; what came together is told once
bool FolderWatch::Wait() {
    if (state_->change < 0) return false;
    pollfd wait[2] = {{state_->stop, POLLIN, 0}, {state_->change, POLLIN, 0}};
    while (poll(wait, 2, -1) < 0)
        if (errno != EINTR) return false;
    if (wait[0].revents != 0) return false;
    alignas(inotify_event) char events[4096];
    while (read(state_->change, events, sizeof events) > 0) {}
    return true;
}

//@own: the end
void FolderWatch::Stop() { eventfd_write(state_->stop, 1); }

} // namespace Glassier::Platform::Preferences
