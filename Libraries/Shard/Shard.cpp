#include <Shard/Shard.h>

#include <Shard/Archive.h>
#include <Shard/Catalog.h>
#include <Shard/Network.h>

#include <algorithm>
#include <fstream>
#include <map>
#include <mutex>
#include <system_error>
#include <thread>
#include <vector>

namespace Shard {

namespace {

using Crypto::Buffer;
namespace fs = std::filesystem;

// How many blocks are asked for at once.
constexpr unsigned kAtOnce = 6;

fs::path AliasesOf(const fs::path& catalog) { return catalog.parent_path() / "name_aliases.strings"; }

// Written whole under another name first, so a file under its own name is always complete.
bool Put(const fs::path& file, const Buffer& bytes, std::string* error) {
    std::error_code failed;
    fs::create_directories(file.parent_path(), failed);
    fs::path part = file;
    part += ".part";
    {
        std::ofstream out(part, std::ios::binary);
        out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        out.close();
        if (!out) failed = std::make_error_code(std::errc::io_error);
    }
    if (!failed) fs::rename(part, file, failed);
    if (failed) {
        if (error != nullptr) *error = "cannot write " + file.string() + ": " + failed.message();
        fs::remove(part, failed);
        return false;
    }
    return true;
}

using Blocks = std::map<std::uint32_t, Buffer>;

// The blocks open in memory, a few connections at a time.
bool Bring(const Recipe& missing, const std::vector<std::uint32_t>& wanted, Blocks* blocks, Progress* progress, std::string* error) {
    const std::unique_ptr<Remote> remote = Remote::Open(missing.url, error);
    const std::unique_ptr<Archive> archive = remote ? Archive::Open(*remote, missing.archive, error) : nullptr;
    if (!archive) return false;
    std::atomic<std::size_t> next = 0;
    std::atomic<bool> failed = false;
    std::mutex mutex;
    const auto work = [&] {
        for (std::size_t i; !failed && !progress->stop && (i = next++) < wanted.size();) {
            const Block* const block = missing.Find(wanted[i]);
            std::string why = "the recipe has no block " + std::to_string(wanted[i]);
            std::optional<Buffer> bytes = block != nullptr ? remote->Part(block->at, block->packed, &why) : std::nullopt;
            if (bytes) {
                progress->arrived += bytes->size();
                bytes = archive->Unpack(*block, std::move(*bytes), &why);
            }
            const std::lock_guard lock(mutex);
            if (bytes) blocks->emplace(wanted[i], std::move(*bytes));
            else if (!failed.exchange(true) && error != nullptr) *error = why;
        }
    };
    {
        std::vector<std::jthread> threads;
        for (unsigned i = 0; i < std::min<std::size_t>(kAtOnce, wanted.size()); ++i) threads.emplace_back(work);
    }
    if (progress->stop && error != nullptr) error->clear();
    return !failed && !progress->stop;
}

// The bytes of a run of the image; nothing when it leaves the blocks at hand.
bool Gather(const Blocks& blocks, Span span, Buffer* to) {
    while (span.size != 0) {
        const auto block = blocks.find(static_cast<std::uint32_t>(span.at / kBlockSize));
        const std::uint64_t from = span.at % kBlockSize;
        if (block == blocks.end() || from >= block->second.size()) return false;
        const std::uint64_t size = std::min<std::uint64_t>(span.size, block->second.size() - from);
        const auto first = block->second.begin() + static_cast<std::ptrdiff_t>(from);
        to->insert(to->end(), first, first + static_cast<std::ptrdiff_t>(size));
        span.at += size, span.size -= size;
    }
    return true;
}

std::optional<Buffer> ChunkOf(const Blocks& blocks, const File& file, const Chunk& chunk, std::string* error) {
    Buffer bytes;
    for (const Span& span : chunk.spans)
        if (!Gather(blocks, span, &bytes)) {
            if (error != nullptr) *error = "the recipe does not say where " + file.path + " is";
            return std::nullopt;
        }
    const std::uint64_t size = std::min(kChunkSize, file.size - chunk.index * kChunkSize);
    if (file.packed) return UnpackChunk(bytes, size, error);
    if (bytes.size() == size) return bytes;
    if (error != nullptr) *error = "the recipe has " + file.path + " wrong";
    return std::nullopt;
}

bool MakeWhole(const Blocks& blocks, const File& file, const fs::path& at, std::string* error) {
    Buffer whole;
    whole.reserve(file.size);
    for (const Chunk& chunk : file.chunks) {
        const std::optional<Buffer> piece = ChunkOf(blocks, file, chunk, error);
        if (!piece) return false;
        whole.insert(whole.end(), piece->begin(), piece->end());
    }
    if (whole.size() != file.size || Crypto::MarkOf(whole) != file.mark) {
        if (error != nullptr) *error = file.path + " came out other than Apple's";
        return false;
    }
    return Put(at, whole, error);
}

// The drawings added to the small catalog that is there, of the same release; one of another gives way.
bool MakeCut(const Blocks& blocks, const Recipe& recipe, const File& file, const fs::path& at, std::string* error) {
    std::error_code ignored;
    std::optional<Kept> kept = ReadKept(at);
    if (!kept && fs::exists(at, ignored)) {
        if (error != nullptr) *error = at.string() + " is of another release of macOS";
        return false;
    }
    if (!kept || kept->build != recipe.build || kept->format != file.cut->format) kept = Kept{recipe.build, file.cut->format, {}, {}};
    std::map<std::uint32_t, Buffer> pieces;
    for (const Chunk& chunk : file.chunks) {
        std::optional<Buffer> piece = ChunkOf(blocks, file, chunk, error);
        if (!piece) return false;
        pieces.emplace(chunk.index, std::move(*piece));
    }
    for (const Drawing& drawing : file.cut->drawings) {
        Buffer bytes;
        for (std::uint64_t from = drawing.from; bytes.size() < drawing.size;) {
            const auto piece = pieces.find(static_cast<std::uint32_t>(from / kChunkSize));
            if (piece == pieces.end()) {
                if (error != nullptr) *error = "the recipe does not say where a drawing of " + file.path + " is";
                return false;
            }
            const std::uint64_t start = from % kChunkSize, size = std::min<std::uint64_t>(drawing.size - bytes.size(), piece->second.size() - start);
            const auto first = piece->second.begin() + static_cast<std::ptrdiff_t>(start);
            bytes.insert(bytes.end(), first, first + static_cast<std::ptrdiff_t>(size));
            from += size;
        }
        kept->drawings.insert_or_assign(drawing.key, std::move(bytes));
    }
    for (const auto& [name, value] : file.cut->names) kept->names.insert_or_assign(name, value);
    return (fs::exists(AliasesOf(at), ignored) || Put(AliasesOf(at), NoAliases(), error)) && Put(at, WriteKept(*kept), error);
}

} // namespace

Recipe Missing(const Recipe& recipe, const fs::path& root) {
    Recipe missing = recipe;
    std::error_code ignored;
    std::erase_if(missing.folders, [&](const std::string& folder) { return fs::is_directory(root / folder, ignored); });
    std::erase_if(missing.files, [&](const File& file) { return file.cut ? Holds(root / file.path, recipe.build, *file.cut) : fs::exists(root / file.path, ignored); });
    return missing;
}

std::uint64_t Weight(const Recipe& recipe) {
    std::uint64_t weight = 0;
    for (const std::uint32_t index : BlocksOf(recipe.files))
        if (const Block* const block = recipe.Find(index)) weight += block->packed;
    return weight;
}

bool Fetch(const Recipe& missing, const fs::path& root, Progress* progress, std::string* error) {
    Blocks blocks;
    const std::vector<std::uint32_t> wanted = BlocksOf(missing.files);
    if (!wanted.empty() && !Bring(missing, wanted, &blocks, progress, error)) return false;
    for (const std::string& folder : missing.folders) {
        std::error_code failed;
        fs::create_directories(root / folder, failed);
        if (failed) {
            if (error != nullptr) *error = "cannot make " + (root / folder).string() + ": " + failed.message();
            return false;
        }
    }
    return std::ranges::all_of(missing.files, [&](const File& file) {
        return file.cut ? MakeCut(blocks, missing, file, root / file.path, error) : MakeWhole(blocks, file, root / file.path, error);
    });
}

} // namespace Shard
