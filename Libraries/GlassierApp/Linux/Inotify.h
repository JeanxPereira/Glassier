#pragma once

#include <array>
#include <functional>
#include <string>

#include <poll.h>
#include <sys/eventfd.h>
#include <sys/inotify.h>
#include <unistd.h>

// Changes in a folder, and an event another thread sets, waited for together.
namespace Glassier::App {

class Event {
public:
    Event() : file_(eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK)) {}
    ~Event() { close(file_); }
    Event(const Event&) = delete;
    Event& operator=(const Event&) = delete;
    int File() const { return file_; }
    void Set() const { eventfd_write(file_, 1); }
    void Clear() const {
        eventfd_t ignored = 0;
        eventfd_read(file_, &ignored);
    }

private:
    int file_;
};

class FolderEvents {
public:
    // Files that came, went, or were written to their end; `writing` tells of each piece too.
    FolderEvents(const std::string& folder, bool writing) : file_(inotify_init1(IN_CLOEXEC | IN_NONBLOCK)) {
        watch_ = inotify_add_watch(file_, folder.c_str(), IN_CREATE | IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO | IN_CLOSE_WRITE | IN_ONLYDIR | (writing ? static_cast<unsigned>(IN_MODIFY) : 0u));
    }
    ~FolderEvents() { close(file_); }
    FolderEvents(const FolderEvents&) = delete;
    FolderEvents& operator=(const FolderEvents&) = delete;
    bool Watching() const { return watch_ >= 0; }
    int File() const { return file_; }
    // What has come so far, taken.
    void Clear() const {
        alignas(inotify_event) std::array<char, 4096> bytes;
        while (read(file_, bytes.data(), bytes.size()) > 0) {}
    }

private:
    int file_, watch_ = -1;
};

} // namespace Glassier::App
