#include "Disk.h"

#include <algorithm>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <string_view>

namespace Shard {

namespace {

using Crypto::Buffer;
using Crypto::Bytes;

constexpr std::uint64_t kNode = 4096, kNumber = (1ull << 60) - 1, kLength = (1ull << 56) - 1, kMost = std::numeric_limits<std::uint64_t>::max();
// The kinds of the volume's records.
constexpr std::uint64_t kInode = 3, kAttribute = 4, kExtent = 8, kName = 9;

template <typename T> T Little(Bytes from, std::size_t at) {
    if (at + sizeof(T) > from.size()) throw std::runtime_error("a record of the volume is cut short");
    T number{};
    std::memcpy(&number, from.data() + at, sizeof number);
    return number;
}

// The bytes [from, from + size) of what `runs` hold one after the other.
std::vector<Span> Part(const std::vector<Span>& runs, std::uint64_t from, std::uint64_t size) {
    std::vector<Span> part;
    std::uint64_t start = 0;
    for (const Span& run : runs) {
        const std::uint64_t low = std::max(from, start), high = std::min(from + size, start + run.size);
        if (low < high) {
            const Span piece{run.at + low - start, high - low};
            if (!part.empty() && part.back().at + part.back().size == piece.at) part.back().size += piece.size;
            else part.push_back(piece);
        }
        start += run.size;
    }
    return part;
}

} // namespace

Buffer Image::Read(std::uint64_t at, std::uint64_t size) {
    Buffer bytes;
    while (size != 0) {
        const std::uint64_t index = at / kBlockSize, from = at % kBlockSize;
        if (index >= blocks_.size()) throw std::runtime_error("the image is read past its end");
        auto open = open_.find(index);
        if (open == open_.end()) {
            std::string why;
            std::optional<Buffer> packed = remote_.Part(blocks_[index].at, blocks_[index].packed, &why);
            std::optional<Buffer> raw = packed ? archive_.Unpack(blocks_[index], std::move(*packed), &why) : std::nullopt;
            if (!raw) throw std::runtime_error(why);
            open = open_.emplace(index, std::move(*raw)).first;
        }
        const std::uint64_t part = std::min<std::uint64_t>(size, open->second.size() - from);
        const auto first = open->second.begin() + static_cast<std::ptrdiff_t>(from);
        bytes.insert(bytes.end(), first, first + static_cast<std::ptrdiff_t>(part));
        at += part, size -= part;
    }
    return bytes;
}

Volume::Volume(Image& image) : image_(image) {
    // The newest of the container's superblocks, among its checkpoints.
    Buffer super = image_.Read(0, kNode);
    if (std::memcmp(super.data() + 32, "NXSB", 4) != 0) throw std::runtime_error("the image is not an APFS container");
    const std::uint64_t count = Little<std::uint32_t>(super, 104) & 0x7fffffff, base = Little<std::uint64_t>(super, 112);
    for (std::uint64_t i = 0; i < count; ++i)
        if (Buffer other = image_.Read((base + i) * kNode, kNode); std::memcmp(other.data() + 32, "NXSB", 4) == 0 && Little<std::uint64_t>(other, 16) > Little<std::uint64_t>(super, 16)) super = std::move(other);
    // An object map has its tree's root at 48.
    const auto map = [&](std::uint64_t block) { return Tree{Little<std::uint64_t>(image_.Read(block * kNode, kNode), 48), false}; };
    const Buffer volume = image_.Read(Where(map(Little<std::uint64_t>(super, 160)), Little<std::uint64_t>(super, 184)) * kNode, kNode);
    if ((Little<std::uint64_t>(volume, 56) & 0x20) != 0) throw std::runtime_error("the volume is sealed, which is not read here");
    objects_ = map(Little<std::uint64_t>(volume, 128));
    files_ = {Little<std::uint64_t>(volume, 136), true};
}

std::uint64_t Volume::Where(const Tree& map, std::uint64_t object) {
    const std::vector<Entry> found = Scan(map, {object, 0, 0}, {object, kMost, 0});
    if (found.empty()) throw std::runtime_error("the volume does not say where one of its objects is");
    return Little<std::uint64_t>(found.back().value, 8);
}

std::vector<Volume::Entry> Volume::Scan(const Tree& tree, Rank low, Rank high) {
    std::vector<Entry> found;
    Scan(tree, tree.root, low, high, &found);
    return found;
}

void Volume::Scan(const Tree& tree, std::uint64_t number, const Rank& low, const Rank& high, std::vector<Entry>* found) {
    if (tree.files) {
        auto known = where_.find(number);
        if (known == where_.end()) known = where_.emplace(number, Where(objects_, number)).first;
        number = known->second;
    }
    // A node: flags (1 the root, 2 a leaf, 4 of fixed sizes), its entries' count, the table's place, then the keys from the front and the
    // values from the back.
    const std::uint64_t at = number * kNode;
    const Buffer node = image_.Read(at, kNode);
    const std::uint16_t flags = Little<std::uint16_t>(node, 32);
    const std::uint32_t count = Little<std::uint32_t>(node, 36);
    const std::size_t table = 56 + Little<std::uint16_t>(node, 40), keys = table + Little<std::uint16_t>(node, 42), values = kNode - ((flags & 1) != 0 ? 40 : 0);
    const bool leaf = (flags & 2) != 0, fixed = (flags & 4) != 0;
    std::vector<Entry> entries;
    std::vector<Rank> ranks;
    for (std::uint32_t i = 0; i < count; ++i) {
        std::size_t key, keySize = 16, value, valueSize = leaf ? 16 : 8;
        if (fixed) key = Little<std::uint16_t>(node, table + 4 * i), value = Little<std::uint16_t>(node, table + 4 * i + 2);
        else key = Little<std::uint16_t>(node, table + 8 * i), keySize = Little<std::uint16_t>(node, table + 8 * i + 2), value = Little<std::uint16_t>(node, table + 8 * i + 4), valueSize = Little<std::uint16_t>(node, table + 8 * i + 6);
        Entry& entry = entries.emplace_back();
        if (keys + key + keySize > node.size()) throw std::runtime_error("a node of the volume is not readable");
        entry.key.assign(node.begin() + static_cast<std::ptrdiff_t>(keys + key), node.begin() + static_cast<std::ptrdiff_t>(keys + key + keySize));
        if (value != 0xffff) {
            if (value > values || values - value + valueSize > node.size()) throw std::runtime_error("a node of the volume is not readable");
            entry.at = at + values - value;
            entry.value.assign(node.begin() + static_cast<std::ptrdiff_t>(values - value), node.begin() + static_cast<std::ptrdiff_t>(values - value + valueSize));
        }
        const std::uint64_t head = Little<std::uint64_t>(entry.key, 0);
        if (!tree.files) ranks.push_back({head, Little<std::uint64_t>(entry.key, 8), 0});
        else ranks.push_back({head & kNumber, head >> 60, head >> 60 == kExtent ? Little<std::uint64_t>(entry.key, 8) : 0});
    }
    for (std::size_t i = 0; i < entries.size(); ++i) {
        if (leaf) {
            if (ranks[i] >= low && ranks[i] <= high) found->push_back(std::move(entries[i]));
        } else if (ranks[i] <= high && (i + 1 == entries.size() || ranks[i + 1] >= low)) {
            Scan(tree, Little<std::uint64_t>(entries[i].value, 0), low, high, found);
        }
    }
}

std::vector<Span> Volume::Extents(std::uint64_t stream, std::uint64_t size) {
    std::vector<Span> runs;
    std::uint64_t next = 0;
    for (const Entry& entry : Scan(files_, {stream, kExtent, 0}, {stream, kExtent, kMost})) {
        if (Little<std::uint64_t>(entry.key, 8) != next || Little<std::uint64_t>(entry.value, 8) == 0) throw std::runtime_error("a file with a hole in it is not read here");
        runs.push_back({Little<std::uint64_t>(entry.value, 8) * kNode, Little<std::uint64_t>(entry.value, 0) & kLength});
        next += runs.back().size;
    }
    if (next < size) throw std::runtime_error("a file of the volume is cut short");
    return Part(runs, 0, size);
}

std::optional<std::uint64_t> Volume::Object(const std::string& path) {
    std::uint64_t inode = 2;   // the root's folder
    for (std::size_t from = 0; from < path.size();) {
        const std::size_t end = std::min(path.find('/', from), path.size());
        const std::string_view name = std::string_view(path).substr(from, end - from);
        const std::vector<Entry> names = Scan(files_, {inode, kName, 0}, {inode, kName, 0});
        const auto one = std::ranges::find_if(names, [&](const Entry& entry) {
            const std::size_t length = Little<std::uint32_t>(entry.key, 8) & 1023;
            return length == name.size() + 1 && entry.key.size() >= 12 + length && std::memcmp(entry.key.data() + 12, name.data(), name.size()) == 0;
        });
        if (one == names.end()) return std::nullopt;
        inode = Little<std::uint64_t>(one->value, 0);
        from = end + 1;
    }
    return inode;
}

std::optional<std::vector<Volume::Name>> Volume::Names(const std::string& path) {
    const std::optional<std::uint64_t> folder = Object(path);
    if (!folder) return std::nullopt;
    std::vector<Name> names;
    for (const Entry& entry : Scan(files_, {*folder, kName, 0}, {*folder, kName, 0})) {
        const std::size_t length = Little<std::uint32_t>(entry.key, 8) & 1023;
        if (length == 0 || entry.key.size() < 12 + length) throw std::runtime_error("a name of the volume is not readable");
        // The kind is the record's flags' low bits, 4 a folder.
        names.push_back({std::string(entry.key.begin() + 12, entry.key.begin() + static_cast<std::ptrdiff_t>(11 + length)), Little<std::uint64_t>(entry.value, 0), (Little<std::uint16_t>(entry.value, 16) & 15) == 4});
    }
    std::ranges::sort(names, {}, &Name::name);
    return names;
}

std::optional<File> Volume::Locate(const std::string& path) {
    const std::optional<std::uint64_t> found = Object(path);
    if (!found) return std::nullopt;
    const std::uint64_t inode = *found;

    File file;
    file.path = path;
    // Where an attribute's bytes are: beside its name, or in a stream of their own.
    const auto runs = [&](const Entry& attribute) -> std::vector<Span> {
        const std::uint16_t flags = Little<std::uint16_t>(attribute.value, 0), length = Little<std::uint16_t>(attribute.value, 2);
        if ((flags & 2) != 0) return {{attribute.at + 4, length}};
        return Extents(Little<std::uint64_t>(attribute.value, 4), Little<std::uint64_t>(attribute.value, 12));
    };
    const std::vector<Entry> attributes = Scan(files_, {inode, kAttribute, 0}, {inode, kAttribute, 0});
    const auto named = [&](std::string_view name) {
        const auto one = std::ranges::find_if(attributes, [&](const Entry& entry) { return entry.key.size() >= 10 + name.size() + 1 && std::memcmp(entry.key.data() + 10, name.data(), name.size() + 1) == 0; });
        return one == attributes.end() ? nullptr : &*one;
    };
    const auto chunked = [&](const std::vector<Span>& all) {
        for (std::uint64_t i = 0; i * kChunkSize < file.size; ++i) file.chunks.push_back({static_cast<std::uint32_t>(i), Part(all, i * kChunkSize, std::min(kChunkSize, file.size - i * kChunkSize))});
    };
    if (const Entry* const packing = named("com.apple.decmpfs")) {
        const std::vector<Span> head = runs(*packing);
        if (head.size() != 1) throw std::runtime_error(path + ": its packing is told in pieces");
        const Buffer told = image_.Read(head[0].at, std::min<std::uint64_t>(head[0].size, 16));
        const std::uint32_t kind = Little<std::uint32_t>(told, 4);
        file.size = Little<std::uint64_t>(told, 8);
        file.packed = true;
        if (kind == 7 || kind == 9) {
            // In the attribute itself, after its head; the second kind as it is.
            file.packed = kind == 7 || head[0].size - 16 != file.size;
            file.chunks.push_back({0, {{head[0].at + 16, head[0].size - 16}}});
        } else if (const Entry* const fork = named("com.apple.ResourceFork"); kind == 8 && fork != nullptr) {
            // Where each chunk begins, and where the last ends, at the fork's front.
            const std::vector<Span> all = runs(*fork);
            const std::uint32_t chunks = static_cast<std::uint32_t>((file.size + kChunkSize - 1) / kChunkSize);
            Buffer table;
            for (const Span& span : Part(all, 0, 4 * (std::uint64_t(chunks) + 1))) {
                const Buffer more = image_.Read(span.at, span.size);
                table.insert(table.end(), more.begin(), more.end());
            }
            if (Little<std::uint32_t>(table, 0) != 4 * (chunks + 1)) throw std::runtime_error(path + ": its table is not of its size");
            for (std::uint32_t i = 0; i < chunks; ++i) {
                const std::uint32_t from = Little<std::uint32_t>(table, 4 * i), to = Little<std::uint32_t>(table, 4 * i + 4);
                file.chunks.push_back({i, Part(all, from, to - from)});
            }
        } else {
            throw std::runtime_error(path + ": is packed in a way not read here, " + std::to_string(kind));
        }
        return file;
    }
    // The stream's number, and its size in the last of the inode's extended fields.
    const std::vector<Entry> inodes = Scan(files_, {inode, kInode, 0}, {inode, kInode, 0});
    if (inodes.empty()) return std::nullopt;
    const Bytes record(inodes[0].value);
    if (record.size() > 92) {
        const std::uint16_t fields = Little<std::uint16_t>(record, 92);
        std::size_t at = 96 + 4 * std::size_t(fields);
        for (std::uint16_t i = 0; i < fields; ++i) {
            if (Little<std::uint8_t>(record, 96 + 4 * std::size_t(i)) == 8) file.size = Little<std::uint64_t>(record, at);
            at += (Little<std::uint16_t>(record, 98 + 4 * std::size_t(i)) + 7) & ~std::size_t(7);
        }
    }
    chunked(Extents(Little<std::uint64_t>(record, 8), file.size));
    return file;
}

} // namespace Shard
