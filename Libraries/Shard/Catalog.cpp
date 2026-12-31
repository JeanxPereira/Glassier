#include <Shard/Catalog.h>

#include <Glassier/Asset/Bom.h>
#include <Glassier/Asset/Catalog.h>
#include <Glassier/Asset/PropertyList.h>
#include <Glassier/Platform/MappedFile.h>

#include <algorithm>
#include <cstring>
#include <memory>
#include <system_error>

namespace Shard {

namespace {

using Glassier::Asset::BomStore;
using Glassier::Asset::BomTree;
using Glassier::Asset::Bytes;
using Glassier::Platform::MappedFile;
using Crypto::Buffer;

constexpr std::size_t kHeaderSize = 436;   // what CoreUI asks of CARHEADER
constexpr std::string_view kMaker = "Shard ";   // where a catalog's header names who made it
constexpr std::size_t kMakerAt = 20;

std::uint16_t Little16(Bytes from, std::size_t at) { return static_cast<std::uint16_t>(from[at] | from[at + 1] << 8); }

Bytes Text(std::string_view text) { return {reinterpret_cast<const std::uint8_t*>(text.data()), text.size()}; }

// A catalog open with its two trees.
struct OpenCatalog {
    std::unique_ptr<MappedFile> file;
    std::optional<BomStore> store;
    std::optional<BomTree> names, drawings;

    explicit OpenCatalog(const std::filesystem::path& catalog, std::string* error = nullptr) {
        file = MappedFile::Open(catalog, error);
        if (file) store = BomStore::Open(file->Bytes(), error);
        if (store) names = BomTree::Open(*store, store->Variable("FACETKEYS"), error);
        if (names) drawings = BomTree::Open(*store, store->Variable("RENDITIONS"), error);
    }
    bool Good() const { return drawings.has_value(); }
    // The release a catalog of Shard's was taken from; nothing for one of Apple's.
    std::optional<std::string> Build() const {
        const Bytes header = store->Block(store->Variable("CARHEADER"));
        if (header.size() != kHeaderSize || std::memcmp(header.data() + kMakerAt, kMaker.data(), kMaker.size()) != 0) return std::nullopt;
        const Bytes build = header.subspan(kMakerAt + kMaker.size(), 32);
        return std::string(build.begin(), std::ranges::find(build, 0));
    }
};

void Big(Buffer* to, std::uint32_t number) {
    for (const int shift : {24, 16, 8, 0}) to->push_back(static_cast<std::uint8_t>(number >> shift));
}

void Add(Buffer* to, Bytes bytes) { to->insert(to->end(), bytes.begin(), bytes.end()); }

} // namespace

std::optional<Cut> TakeSymbols(const std::filesystem::path& catalog, const std::filesystem::path& aliases, const std::set<std::string>& wanted, std::set<std::string>* taken, std::string* error) {
    const OpenCatalog read(catalog, error);
    const std::unique_ptr<MappedFile> older = read.Good() ? MappedFile::Open(aliases, error) : nullptr;
    if (!older) return std::nullopt;
    const Glassier::Asset::PropertyList list(older->Bytes());
    std::map<std::string, std::string> now;
    if (!list.Valid() || !Glassier::Asset::StringDictionary(list, list.Top(), &now, error)) return std::nullopt;

    Cut cut;
    const Bytes format = read.store->Block(read.store->Variable("KEYFORMAT"));
    cut.format.assign(format.begin(), format.end());
    // The attributes of a drawing's key, in the format's order.
    std::vector<std::uint16_t> order;
    for (std::size_t at = 12; at + 4 <= format.size(); at += 4) order.push_back(Little16(format, at));
    using namespace Glassier::Asset;

    std::set<std::uint16_t> identifiers;
    for (const std::string& name : wanted) {
        std::optional<Bytes> value = read.names->Find(Text(name));
        if (!value)
            if (const auto alias = now.find(name); alias != now.end()) value = read.names->Find(Text(alias->second));
        if (!value || value->size() < 6) continue;
        for (std::size_t at = 6; at + 4 <= value->size(); at += 4)
            if (Little16(*value, at) == kIdentifier) identifiers.insert(Little16(*value, at + 2));
        cut.names.emplace_back(name, Buffer(value->begin(), value->end()));
        taken->insert(name);
    }
    // Of each symbol, what SymbolCatalog::Load asks for: the vector glyph at scale 1 and size 1, in the three weights the others are drawn between.
    const auto drawn = [&](Bytes key) {
        if (key.size() < 2 * order.size()) return false;
        for (std::size_t i = 0; i < order.size(); ++i) {
            const std::uint16_t value = Little16(key, 2 * i);
            const bool fits = [&] {
                switch (order[i]) {
                    case kIdentifier: return identifiers.contains(value);
                    case kElement: return value == 85;
                    case kPart: return value == 59;
                    case kScale:
                    case kGlyphSize: return value == 1;
                    case kGlyphWeight: return value == 1 || value == 4 || value == 9;
                    default: return true;
                }
            }();
            if (!fits) return false;
        }
        return true;
    };
    const std::uint8_t* const start = read.file->Bytes().data();
    read.drawings->Each([&](Bytes key, Bytes value) {
        if (drawn(key)) cut.drawings.push_back({Buffer(key.begin(), key.end()), static_cast<std::uint64_t>(value.data() - start), static_cast<std::uint32_t>(value.size())});
    });
    return cut;
}

bool Holds(const std::filesystem::path& catalog, const std::string& build, const Cut& cut) {
    const OpenCatalog read(catalog);
    if (!read.Good()) return false;
    // Apple's own has its older names in a list beside it, not among its names: the drawings tell.
    const std::optional<std::string> made = read.Build();
    const bool named = !made || (*made == build && std::ranges::all_of(cut.names, [&](const auto& name) { return read.names->Find(Text(name.first)).has_value(); }));
    return named && std::ranges::all_of(cut.drawings, [&](const Drawing& drawing) { return read.drawings->Find(drawing.key).has_value(); });
}

std::optional<Kept> ReadKept(const std::filesystem::path& catalog) {
    const OpenCatalog read(catalog);
    if (!read.Good()) return std::nullopt;
    const std::optional<std::string> build = read.Build();
    if (!build) return std::nullopt;
    Kept kept;
    kept.build = *build;
    const Bytes format = read.store->Block(read.store->Variable("KEYFORMAT"));
    kept.format.assign(format.begin(), format.end());
    read.names->Each([&](Bytes key, Bytes value) { kept.names.emplace(std::string(key.begin(), key.end()), Buffer(value.begin(), value.end())); });
    read.drawings->Each([&](Bytes key, Bytes value) { kept.drawings.emplace(Buffer(key.begin(), key.end()), Buffer(value.begin(), value.end())); });
    return kept;
}

Buffer WriteKept(const Kept& kept) {
    // Its blocks, the first of them empty, and the names some of them go by.
    std::vector<Buffer> blocks(1);
    std::vector<std::pair<std::string, std::uint32_t>> variables;
    const auto add = [&](Buffer block) {
        blocks.push_back(std::move(block));
        return static_cast<std::uint32_t>(blocks.size() - 1);
    };
    Buffer header(kHeaderSize);
    static constexpr std::uint8_t kTag[] = {'R', 'A', 'T', 'C'}, kStorage = 17;
    std::ranges::copy(kTag, header.begin());
    header[8] = kStorage;
    std::ranges::copy(kMaker, header.begin() + kMakerAt);
    std::ranges::copy(std::string_view(kept.build).substr(0, 31), header.begin() + kMakerAt + kMaker.size());
    variables.emplace_back("CARHEADER", add(std::move(header)));
    variables.emplace_back("KEYFORMAT", add(kept.format));
    // A tree of leaves alone under one branch; the maps are in the order of the bytes, which is the tree's.
    const auto tree = [&](const char* name, const auto& entries) {
        constexpr std::size_t kPage = 4096, kMost = (kPage - 16) / 8;
        std::vector<std::pair<std::uint32_t, std::uint32_t>> pairs, leaves;   // value and key; page and its largest key
        for (const auto& [key, value] : entries) {
            const std::uint32_t held = add(value);
            pairs.emplace_back(held, add(Buffer(key.begin(), key.end())));
        }
        const auto page = [&](bool leaf, std::span<const std::pair<std::uint32_t, std::uint32_t>> of, std::uint32_t forward, std::uint32_t backward) {
            // A branch has its last child after its pairs, without a key.
            const std::size_t count = leaf ? of.size() : of.size() - 1;
            Buffer made{0, static_cast<std::uint8_t>(leaf), static_cast<std::uint8_t>(count >> 8), static_cast<std::uint8_t>(count)};
            Big(&made, forward), Big(&made, backward);
            for (const auto& [first, second] : of.first(count)) Big(&made, first), Big(&made, second);
            if (!leaf) Big(&made, of.back().first);
            made.resize(kPage);
            return made;
        };
        const std::size_t count = std::max<std::size_t>((pairs.size() + kMost - 1) / kMost, 1);
        const std::uint32_t from = static_cast<std::uint32_t>(blocks.size());
        for (std::size_t i = 0; i < count; ++i) {
            const std::span<const std::pair<std::uint32_t, std::uint32_t>> of = std::span(pairs).subspan(i * kMost, std::min(kMost, pairs.size() - i * kMost));
            const std::uint32_t at = add(page(true, of, i + 1 < count ? from + static_cast<std::uint32_t>(i) + 1 : 0, i != 0 ? from + static_cast<std::uint32_t>(i) - 1 : 0));
            leaves.emplace_back(at, of.empty() ? 0 : of.back().second);
        }
        const std::uint32_t root = count == 1 ? from : add(page(false, leaves, 0, 0));
        Buffer head{'t', 'r', 'e', 'e'};
        Big(&head, 1), Big(&head, root), Big(&head, kPage), Big(&head, static_cast<std::uint32_t>(pairs.size()));
        head.push_back(0);
        Big(&head, 0);
        variables.emplace_back(name, add(std::move(head)));
    };
    tree("FACETKEYS", kept.names);
    tree("RENDITIONS", kept.drawings);

    constexpr std::size_t kStart = 512;
    Buffer body, index, named;
    Big(&index, static_cast<std::uint32_t>(blocks.size()));
    for (const Buffer& block : blocks) {
        Big(&index, block.empty() ? 0 : static_cast<std::uint32_t>(kStart + body.size()));
        Big(&index, static_cast<std::uint32_t>(block.size()));
        Add(&body, block);
        body.resize((body.size() + 3) / 4 * 4);
    }
    Big(&named, static_cast<std::uint32_t>(variables.size()));
    for (const auto& [name, block] : variables) {
        Big(&named, block);
        named.push_back(static_cast<std::uint8_t>(name.size()));
        Add(&named, Text(name));
    }
    Buffer file;
    Add(&file, Text("BOMStore"));
    const std::uint32_t indexAt = static_cast<std::uint32_t>(kStart + body.size()), indexSize = static_cast<std::uint32_t>(index.size());
    for (const std::uint32_t number : {1u, static_cast<std::uint32_t>(blocks.size()), indexAt, indexSize, indexAt + indexSize, static_cast<std::uint32_t>(named.size())}) Big(&file, number);
    file.resize(kStart);
    Add(&file, body), Add(&file, index), Add(&file, named);
    return file;
}

Buffer NoAliases() {
    // One object, an empty dictionary, whose offset is 8 and is written in one byte at 9.
    Buffer list;
    Add(&list, Text("bplist00"));
    list.insert(list.end(), {0xd0, 8});
    list.resize(list.size() + 6);
    list.insert(list.end(), {1, 1, 0, 0, 0, 0, 0, 0, 0, 1});
    list.resize(list.size() + 15);
    list.push_back(9);
    return list;
}

} // namespace Shard
