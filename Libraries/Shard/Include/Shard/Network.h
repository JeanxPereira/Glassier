#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Shard {

// What a server has under an address, asked for in parts. Any thread may ask.
class Remote {
public:
    static std::unique_ptr<Remote> Open(const std::string& url, std::string* error);
    ~Remote();
    Remote(const Remote&) = delete;
    Remote& operator=(const Remote&) = delete;

    // `size` bytes from `at`; asked again a few times when the network fails.
    std::optional<std::vector<std::uint8_t>> Part(std::uint64_t at, std::uint64_t size, std::string* error) const;
    // The whole of it, up to `most` bytes.
    std::optional<std::vector<std::uint8_t>> Whole(std::size_t most, std::string* error) const;
    // How many bytes it has; 0 when the server does not say.
    std::uint64_t Size(std::string* error) const;

private:
    struct Connection;
    Remote();
    std::unique_ptr<Connection> connection_;
};

} // namespace Shard
