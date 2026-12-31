#pragma once

#include <Shard/Crypto.h>
#include <Shard/Network.h>
#include <Shard/Recipe.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Shard {

// The system's image as Apple's server has it: an encrypted archive (AEA1, profile 1) inside the release's file, in blocks of 1 MiB that are opened
// one by one. The key comes with it: closed for a key that Apple gives to whoever asks.
class Archive {
public:
    // Asks for the archive's beginning and for the key.
    static std::unique_ptr<Archive> Open(const Remote& remote, std::uint64_t at, std::string* error);

    // A block as it comes from the server, opened: decrypted, unpacked and checked against its digest.
    std::optional<Crypto::Buffer> Unpack(const Block& block, Crypto::Buffer packed, std::string* error) const;

    // Every block there is, read from the clusters' headers one after the other: for a tool that makes a release's map.
    std::optional<std::vector<Block>> Index(const Remote& remote, std::string* error) const;

private:
    Crypto::Buffer main_;   // the archive's own key, of which every other is made
    Digest first_{};   // what the first cluster's header is checked against
    std::uint64_t at_ = 0, clusters_ = 0, size_ = 0;
    std::uint32_t perCluster_ = 0;
};

// A chunk as the volume packs it (LZVN, or left as it is), unpacked to `size` bytes.
std::optional<Crypto::Buffer> UnpackChunk(Crypto::Bytes packed, std::size_t size, std::string* error);

} // namespace Shard
