#include <Shard/Network.h>

#include <windows.h>

#include <winhttp.h>

namespace Shard {

namespace {

struct Closed {
    void operator()(HINTERNET handle) const { WinHttpCloseHandle(handle); }
};
using Handle = std::unique_ptr<void, Closed>;

std::wstring Wide(const std::string& text) { return {text.begin(), text.end()}; }   // addresses are plain ASCII

} // namespace

struct Remote::Connection {
    Handle session, server;
    std::wstring path;
    std::string host;

    // One asking: the answer's bytes, and `total` the size of the whole when it says so. An empty range asks for everything.
    std::optional<std::vector<std::uint8_t>> Ask(const std::wstring& range, std::size_t most, std::uint64_t* total, std::string* error) const {
        const auto refuse = [&](const std::string& why) {
            if (error != nullptr) *error = host + ": " + why;
            return std::nullopt;
        };
        const Handle request(WinHttpOpenRequest(server.get(), L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE));
        if (!request) return refuse("no request, error " + std::to_string(GetLastError()));
        const std::wstring header = range.empty() ? std::wstring() : L"Range: bytes=" + range;
        if (!WinHttpSendRequest(request.get(), header.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : header.c_str(), header.empty() ? 0 : static_cast<DWORD>(-1), WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
            !WinHttpReceiveResponse(request.get(), nullptr))
            return refuse("cannot be reached, error " + std::to_string(GetLastError()));
        DWORD status = 0, size = sizeof status;
        WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX);
        if (status != (range.empty() ? 200u : 206u)) return refuse("answered " + std::to_string(status));
        if (total != nullptr) {
            wchar_t text[128]{};
            size = sizeof text - sizeof(wchar_t);
            if (WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_CONTENT_RANGE, WINHTTP_HEADER_NAME_BY_INDEX, text, &size, WINHTTP_NO_HEADER_INDEX))
                if (const std::wstring_view said(text); said.find(L'/') != said.npos) *total = _wcstoui64(text + said.find(L'/') + 1, nullptr, 10);
        }
        std::vector<std::uint8_t> bytes;
        for (;;) {
            DWORD ready = 0, read = 0;
            if (!WinHttpQueryDataAvailable(request.get(), &ready)) return refuse("stopped answering, error " + std::to_string(GetLastError()));
            if (ready == 0) return bytes;
            if (bytes.size() + ready > most) return refuse("gave more than was asked for");
            bytes.resize(bytes.size() + ready);
            if (!WinHttpReadData(request.get(), bytes.data() + bytes.size() - ready, ready, &read)) return refuse("stopped answering, error " + std::to_string(GetLastError()));
            bytes.resize(bytes.size() - ready + read);
        }
    }
};

Remote::Remote() = default;
Remote::~Remote() = default;

std::unique_ptr<Remote> Remote::Open(const std::string& url, std::string* error) {
    const std::wstring wide = Wide(url);
    URL_COMPONENTS parts{};
    parts.dwStructSize = sizeof parts;
    parts.dwHostNameLength = parts.dwUrlPathLength = parts.dwExtraInfoLength = static_cast<DWORD>(-1);
    if (!WinHttpCrackUrl(wide.c_str(), 0, 0, &parts) || parts.nScheme != INTERNET_SCHEME_HTTPS) {
        if (error != nullptr) *error = "not a secure address: " + url;
        return nullptr;
    }
    std::unique_ptr<Remote> remote(new Remote());
    remote->connection_ = std::make_unique<Connection>();
    Connection& to = *remote->connection_;
    const std::wstring host(parts.lpszHostName, parts.dwHostNameLength);
    to.host.assign(url, url.find("//") + 2, host.size());
    to.path.assign(parts.lpszUrlPath, parts.dwUrlPathLength + parts.dwExtraInfoLength);
    to.session.reset(WinHttpOpen(L"Shard", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (to.session) {
        WinHttpSetTimeouts(to.session.get(), 15000, 15000, 30000, 30000);
        to.server.reset(WinHttpConnect(to.session.get(), host.c_str(), parts.nPort, 0));
    }
    if (!to.server) {
        if (error != nullptr) *error = to.host + ": no connection, error " + std::to_string(GetLastError());
        return nullptr;
    }
    return remote;
}

std::optional<std::vector<std::uint8_t>> Remote::Part(std::uint64_t at, std::uint64_t size, std::string* error) const {
    if (size == 0) return std::vector<std::uint8_t>();
    for (int turn = 0;; ++turn) {
        std::optional<std::vector<std::uint8_t>> bytes = connection_->Ask(std::to_wstring(at) + L"-" + std::to_wstring(at + size - 1), size, nullptr, error);
        if (bytes && bytes->size() == size) return bytes;
        if (bytes && error != nullptr) *error = connection_->host + ": gave less than was asked for";
        if (turn == 3) return std::nullopt;
        Sleep(300u << turn);
    }
}

std::optional<std::vector<std::uint8_t>> Remote::Whole(std::size_t most, std::string* error) const { return connection_->Ask({}, most, nullptr, error); }

std::uint64_t Remote::Size(std::string* error) const {
    std::uint64_t total = 0;
    return connection_->Ask(L"0-0", 1, &total, error) ? total : 0;
}

} // namespace Shard
