#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// What a program must have of macOS, told in numbers: which blocks of the system's image, as Apple's server gives it, hold which pieces of which
// files. There is nothing of Apple's in it. The map of a whole release (Tools/Shard/Maps) and what one program takes of it (<program>.shard,
// written when the program is linked) are the same thing, one larger than the other.
namespace Shard {

using Digest = std::array<std::uint8_t, 32>;
// The first half of a SHA-256, by which what was brought is known to be what was asked for: 128 bits are as many as nobody can match.
using Mark = std::array<std::uint8_t, 16>;

// A run of bytes of the system's image.
struct Span {
    std::uint64_t at = 0, size = 0;
};

// What the image is packed in, and what the server is asked for: `at` in Apple's file, `raw` bytes once unpacked, whose mark is of Apple's own digest.
struct Block {
    std::uint32_t index = 0;
    std::uint64_t at = 0;
    std::uint32_t packed = 0, raw = 0;
    Mark mark{};
};
constexpr std::uint64_t kBlockSize = 1 << 20;

// 64 KiB of a file, and where the image has them.
struct Chunk {
    std::uint32_t index = 0;
    std::vector<Span> spans;
};
constexpr std::uint64_t kChunkSize = 1 << 16;

// A drawing of a catalog: its key and where it is in the file.
struct Drawing {
    std::vector<std::uint8_t> key;
    std::uint64_t from = 0;
    std::uint32_t size = 0;
};

// What is taken of a catalog when it is not taken whole: some names, and the drawings of them.
struct Cut {
    std::vector<std::uint8_t> format;
    std::vector<std::pair<std::string, std::vector<std::uint8_t>>> names;
    std::vector<Drawing> drawings;
};

struct File {
    std::string path;   // from the system's root
    std::uint64_t size = 0;
    bool packed = false;   // whether its chunks are, one by one
    Mark mark{};
    std::vector<Chunk> chunks;   // of a cut file, those its drawings are in
    std::optional<Cut> cut;
};

struct Recipe {
    std::string build, url;
    std::uint64_t archive = 0;   // where the image begins in Apple's file
    std::vector<Block> blocks;   // by index
    std::vector<std::string> folders;   // there with nothing in them: a bundle's languages
    std::vector<File> files;

    const Block* Find(std::uint32_t index) const;
};

// The file is binary (`.shard`, version 2; Recipe.cpp says how it is laid out), and refused when a byte of it is not as it was written.
std::optional<Recipe> Read(const std::filesystem::path& file, std::string* error);
bool Write(const Recipe& recipe, const std::filesystem::path& file, std::string* error);

// The blocks `files` lie in, by index.
std::vector<std::uint32_t> BlocksOf(const std::vector<File>& files);

} // namespace Shard
