#pragma once

#include <Shard/Archive.h>
#include <Shard/Network.h>
#include <Shard/Recipe.h>

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Shard {

// The system's image read through the network, a block at a time, those read kept.
class Image {
public:
    Image(const Remote& remote, const Archive& archive, std::vector<Block> blocks) : remote_(remote), archive_(archive), blocks_(std::move(blocks)) {}

    // Throws std::runtime_error when a block does not come: the tool has nothing else to do then.
    Crypto::Buffer Read(std::uint64_t at, std::uint64_t size);
    const std::vector<Block>& Blocks() const { return blocks_; }

private:
    const Remote& remote_;
    const Archive& archive_;
    std::vector<Block> blocks_;
    std::map<std::uint64_t, Crypto::Buffer> open_;
};

// The system's volume, the first of the APFS container that fills the image: where each file's bytes are.
class Volume {
public:
    explicit Volume(Image& image);

    // The file at `path`, cut in chunks; its digest is left for who has the file. Nothing when there is no such file.
    std::optional<File> Locate(const std::string& path);

    struct Name {
        std::string name;
        std::uint64_t object = 0;
        bool folder = false;
    };
    // What a folder holds, by name; nothing when there is no such folder. The root's is "".
    std::optional<std::vector<Name>> Names(const std::string& path);

private:
    using Rank = std::array<std::uint64_t, 3>;   // what a tree is ordered by: an object, a kind and an offset
    struct Entry {
        Crypto::Buffer key, value;
        std::uint64_t at = 0;   // where the value is in the image
    };
    struct Tree {
        std::uint64_t root = 0;
        bool files = false;   // the volume's own tree, whose nodes are found by the object map
    };

    std::optional<std::uint64_t> Object(const std::string& path);
    std::vector<Entry> Scan(const Tree& tree, Rank low, Rank high);
    void Scan(const Tree& tree, std::uint64_t node, const Rank& low, const Rank& high, std::vector<Entry>* found);
    std::uint64_t Where(const Tree& map, std::uint64_t object);
    std::vector<Span> Extents(std::uint64_t stream, std::uint64_t size);

    Image& image_;
    Tree objects_, files_;
    std::map<std::uint64_t, std::uint64_t> where_;
};

} // namespace Shard
