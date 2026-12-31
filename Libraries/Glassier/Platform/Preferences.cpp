#include "PreferencesFiles.h"

#include <Glassier/Platform/Preferences.h>

#include <cstdint>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

namespace Glassier::Platform::Preferences {

namespace {

// How a domain's file was found.
enum class Found { Read, Absent, Closed, Damaged };

//@own: a domain's dictionary read from its file, and how the file was; an empty dictionary when it is absent, cannot be opened or is not one
Asset::Value ReadDomain(const std::filesystem::path& file, Found* found = nullptr) {
    Found ignoredFound = Found::Read;
    Found& how = found != nullptr ? *found : ignoredFound;
    Asset::Value domain;
    domain.kind = Asset::Value::Kind::Dictionary;
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        std::error_code unknown;
        const bool there = std::filesystem::exists(file, unknown);
        how = there || unknown ? Found::Closed : Found::Absent;
        return domain;
    }
    const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    Asset::Value read;
    std::string ignored;
    how = in.bad() ? Found::Closed : Found::Damaged;
    if (Asset::ReadPropertyList(bytes, &read, &ignored) && read.kind == Asset::Value::Kind::Dictionary) domain = std::move(read), how = Found::Read;
    return domain;
}

// What this process knows of the domains: each file read at a stamp, and the watchers with the thread that tells them.
struct Store {
    struct Read {
        std::uint64_t stamp = ~0ull;
        Asset::Value domain;
    };
    std::mutex mutex;
    std::map<std::filesystem::path, Read> reads;
    std::vector<std::pair<std::size_t, std::function<void()>>> watchers;
    std::size_t next = 0;
    std::unique_ptr<FolderWatch> folder;
    std::thread thread;

    //@own: the watching thread stopped as the process ends
    ~Store() {
        if (!folder) return;
        folder->Stop();
        if (thread.joinable()) thread.join();
    }

    //@own: a domain as its file holds it, read again when its stamp moved; the caller holds the mutex
    const Asset::Value& Current(const std::filesystem::path& file) {
        Read& read = reads[file];
        const std::uint64_t now = Stamp(file);
        if (now != read.stamp) read.domain = ReadDomain(file), read.stamp = now;
        return read.domain;
    }

    //@own: every watcher called, outside the lock
    void Notify() {
        std::vector<std::function<void()>> called;
        {
            std::lock_guard<std::mutex> lock(mutex);
            for (const auto& [id, watcher] : watchers) called.push_back(watcher);
        }
        for (const auto& watcher : called) watcher();
    }

    //@own: each change of the folder told to the watchers
    void Run() {
        while (folder->Wait()) Notify();
    }
};

//@own: the process's one store
Store& TheStore() {
    static Store store;
    return store;
}

} // namespace

//@own: the preferences' folder, with the domain's macOS file name
std::filesystem::path DomainFile(std::string_view domain) {
    std::filesystem::path name(std::u8string(domain.begin(), domain.end()));
    name += ".plist";
    return Folder() / name;
}

//@own: the key's value in the domain as its file holds it now
std::optional<Asset::Value> CopyValue(std::string_view domain, std::string_view key) {
    Store& store = TheStore();
    std::lock_guard<std::mutex> lock(store.mutex);
    const Asset::Value* found = store.Current(DomainFile(domain)).Find(key);
    if (found == nullptr) return std::nullopt;
    return *found;
}

//@own: read, changed and written whole under the user's lock
bool SetValues(std::string_view domain, const std::vector<std::pair<std::string, std::optional<Asset::Value>>>& values, std::string* error) {
    const std::filesystem::path file = DomainFile(domain);
    const auto fail = [&](const std::string& what) {
        if (error != nullptr) *error = what + ": " + file.string();
        return false;
    };
    std::error_code made;
    std::filesystem::create_directories(file.parent_path(), made);
    if (made) return fail("cannot make the preferences folder");
    DomainLock lock;
    Found found = Found::Read;
    Asset::Value read = ReadDomain(file, &found);
    if (found == Found::Closed) return fail("the preferences file cannot be read, and is left as it is");
    // What could not be understood is the user's all the same: kept beside the new file.
    if (found == Found::Damaged) {
        std::filesystem::path aside = file;
        aside += ".damaged";
        std::error_code moved;
        std::filesystem::rename(file, aside, moved);
        if (moved) return fail("the preferences file is damaged and cannot be set aside");
    }
    for (const auto& [key, value] : values) {
        if (value) read.entries.insert_or_assign(key, *value);
        else read.entries.erase(key);
    }
    std::string why;
    return ReplaceFile(file, Asset::WriteXmlPropertyList(read), &why) || fail(why);
}

//@own: a watcher kept, the folder's thread started with the first
std::size_t Watch(std::function<void()> changed) {
    Store& store = TheStore();
    std::lock_guard<std::mutex> lock(store.mutex);
    store.watchers.emplace_back(++store.next, std::move(changed));
    if (!store.folder) {
        const std::filesystem::path folder = Folder();
        std::error_code ignored;
        std::filesystem::create_directories(folder, ignored);
        store.folder = std::make_unique<FolderWatch>(folder);
        store.thread = std::thread([&store] { store.Run(); });
    }
    return store.next;
}

//@own: a watcher dropped
void Unwatch(std::size_t id) {
    Store& store = TheStore();
    std::lock_guard<std::mutex> lock(store.mutex);
    std::erase_if(store.watchers, [id](const auto& each) { return each.first == id; });
}

} // namespace Glassier::Platform::Preferences
