#include <Shard/Network.h>

#include <charconv>
#include <chrono>
#include <mutex>
#include <string_view>
#include <thread>
#include <utility>

#include <curl/curl.h>
#include <strings.h>

namespace Shard {

namespace {

struct Closed {
    void operator()(CURL* handle) const { curl_easy_cleanup(handle); }
    void operator()(curl_slist* list) const { curl_slist_free_all(list); }
};
using Handle = std::unique_ptr<CURL, Closed>;

// What one asking brings.
struct Answer {
    std::vector<std::uint8_t> bytes;
    std::size_t most = 0;
    std::uint64_t total = 0;
    bool tooMuch = false;
};

std::size_t Take(char* data, std::size_t, std::size_t size, void* into) {
    Answer& answer = *static_cast<Answer*>(into);
    if (answer.bytes.size() + size > answer.most) return answer.tooMuch = true, std::size_t(0);
    answer.bytes.insert(answer.bytes.end(), data, data + size);
    return size;
}

// "Content-Range: bytes 0-0/1234": the size of the whole is after the slash.
std::size_t Hear(char* data, std::size_t, std::size_t size, void* into) {
    static constexpr std::string_view kRange = "content-range:";
    const std::string_view line(data, size);
    const std::size_t slash = line.find('/');
    if (line.size() > kRange.size() && strncasecmp(line.data(), kRange.data(), kRange.size()) == 0 && slash != line.npos)
        std::from_chars(line.data() + slash + 1, line.data() + line.size(), static_cast<Answer*>(into)->total);
    return size;
}

} // namespace

struct Remote::Connection {
    std::string url, host;
    // Those not in use, each with the connection it made.
    std::mutex mutex;
    std::vector<Handle> free;

    Handle Lend() {
        const std::lock_guard<std::mutex> lock(mutex);
        if (free.empty()) return Handle(curl_easy_init());
        Handle handle = std::move(free.back());
        free.pop_back();
        return handle;
    }

    // One asking: the answer's bytes, and `total` the size of the whole when it says so. An empty range asks for everything.
    std::optional<std::vector<std::uint8_t>> Ask(const std::string& range, std::size_t most, std::uint64_t* total, std::string* error) {
        const auto refuse = [&](const std::string& why) {
            if (error != nullptr) *error = host + ": " + why;
            return std::nullopt;
        };
        Handle handle = Lend();
        if (!handle) return refuse("no request");
        CURL* const request = handle.get();
        curl_easy_reset(request);
        Answer answer;
        answer.most = most;
        curl_easy_setopt(request, CURLOPT_URL, url.c_str());
        curl_easy_setopt(request, CURLOPT_PROTOCOLS_STR, "https");
        curl_easy_setopt(request, CURLOPT_FOLLOWLOCATION, 1L);
        curl_easy_setopt(request, CURLOPT_USERAGENT, "Shard");
        curl_easy_setopt(request, CURLOPT_NOSIGNAL, 1L);
        curl_easy_setopt(request, CURLOPT_CONNECTTIMEOUT, 15L);
        curl_easy_setopt(request, CURLOPT_LOW_SPEED_LIMIT, 1L);
        curl_easy_setopt(request, CURLOPT_LOW_SPEED_TIME, 30L);
        curl_easy_setopt(request, CURLOPT_WRITEFUNCTION, &Take);
        curl_easy_setopt(request, CURLOPT_WRITEDATA, &answer);
        curl_easy_setopt(request, CURLOPT_HEADERFUNCTION, &Hear);
        curl_easy_setopt(request, CURLOPT_HEADERDATA, &answer);
        if (!range.empty()) curl_easy_setopt(request, CURLOPT_RANGE, range.c_str());
        const CURLcode done = curl_easy_perform(request);
        long status = 0;
        curl_easy_getinfo(request, CURLINFO_RESPONSE_CODE, &status);
        if (status != 0 && status != (range.empty() ? 200 : 206)) return refuse("answered " + std::to_string(status));
        if (answer.tooMuch) return refuse("gave more than was asked for");
        if (done != CURLE_OK) return refuse(std::string("cannot be reached, ") + curl_easy_strerror(done));
        if (total != nullptr) *total = answer.total;
        const std::lock_guard<std::mutex> lock(mutex);
        free.push_back(std::move(handle));
        return std::move(answer.bytes);
    }
};

Remote::Remote() = default;
Remote::~Remote() = default;

std::unique_ptr<Remote> Remote::Open(const std::string& url, std::string* error) {
    static const CURLcode ready = curl_global_init(CURL_GLOBAL_DEFAULT);
    static constexpr std::string_view kSecure = "https://";
    if (!url.starts_with(kSecure) || ready != CURLE_OK) {
        if (error != nullptr) *error = ready != CURLE_OK ? std::string("no network: ") + curl_easy_strerror(ready) : "not a secure address: " + url;
        return nullptr;
    }
    std::unique_ptr<Remote> remote(new Remote());
    remote->connection_ = std::make_unique<Connection>();
    remote->connection_->url = url;
    remote->connection_->host = url.substr(kSecure.size(), url.find_first_of("/?#", kSecure.size()) - kSecure.size());
    return remote;
}

std::optional<std::vector<std::uint8_t>> Remote::Part(std::uint64_t at, std::uint64_t size, std::string* error) const {
    if (size == 0) return std::vector<std::uint8_t>();
    for (int turn = 0;; ++turn) {
        std::optional<std::vector<std::uint8_t>> bytes = connection_->Ask(std::to_string(at) + "-" + std::to_string(at + size - 1), size, nullptr, error);
        if (bytes && bytes->size() == size) return bytes;
        if (bytes && error != nullptr) *error = connection_->host + ": gave less than was asked for";
        if (turn == 3) return std::nullopt;
        std::this_thread::sleep_for(std::chrono::milliseconds(300 << turn));
    }
}

std::optional<std::vector<std::uint8_t>> Remote::Whole(std::size_t most, std::string* error) const { return connection_->Ask({}, most, nullptr, error); }

std::uint64_t Remote::Size(std::string* error) const {
    std::uint64_t total = 0;
    return connection_->Ask("0-0", 1, &total, error) ? total : 0;
}

} // namespace Shard
