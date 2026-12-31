// BomStore and BomTree over a BOM built here by the layout of Notes\CoreUI\AssetCatalog26B131.md, section 2: the
// variables, a two-level tree with inline keys (the RENDITIONS form) and one whose keys live in key blocks (FACETKEYS).
#include <Glassier/Asset/Bom.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

using namespace Glassier::Asset;

namespace {

void PutBig32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (int shift = 24; shift >= 0; shift -= 8) out.push_back(std::uint8_t(value >> shift));
}
void PutBig16(std::vector<std::uint8_t>& out, std::uint16_t value) {
    out.push_back(std::uint8_t(value >> 8));
    out.push_back(std::uint8_t(value));
}
std::vector<std::uint8_t> Text(const std::string& text) { return {text.begin(), text.end()}; }

// A BOM file: blocks 1.. in order, the variables, the block table.
class Builder {
public:
    std::uint32_t Add(std::vector<std::uint8_t> block) {
        blocks_.push_back(std::move(block));
        return std::uint32_t(blocks_.size());
    }
    void Name(const std::string& name, std::uint32_t block) { vars_.emplace_back(name, block); }
    // A page: (a, b) pairs, the trailing u32, and inline keys when given.
    static std::vector<std::uint8_t> Page(bool leaf, const std::vector<std::pair<std::uint32_t, std::uint32_t>>& pairs, std::uint32_t trailing,
                                          const std::vector<std::vector<std::uint8_t>>& inlineKeys = {}) {
        std::vector<std::uint8_t> page;
        PutBig16(page, leaf ? 1 : 0);
        PutBig16(page, std::uint16_t(pairs.size()));
        PutBig32(page, 0);
        PutBig32(page, 0);
        for (const auto& [a, b] : pairs) {
            PutBig32(page, a);
            PutBig32(page, b);
        }
        PutBig32(page, trailing);
        for (const auto& key : inlineKeys) page.insert(page.end(), key.begin(), key.end());
        return page;
    }
    static std::vector<std::uint8_t> TreeHeader(std::uint32_t root, std::uint32_t entries, std::uint32_t keySize) {
        std::vector<std::uint8_t> header = Text("tree");
        PutBig32(header, 1);
        PutBig32(header, root);
        PutBig32(header, 4096);
        PutBig32(header, entries);
        header.push_back(0);
        PutBig32(header, keySize);
        PutBig32(header, 0);
        return header;
    }
    std::vector<std::uint8_t> File() const {
        std::vector<std::uint8_t> file = Text("BOMStore");
        file.resize(32, 0);
        std::vector<std::pair<std::uint32_t, std::uint32_t>> entries{{0, 0}};
        for (const auto& block : blocks_) {
            entries.emplace_back(std::uint32_t(file.size()), std::uint32_t(block.size()));
            file.insert(file.end(), block.begin(), block.end());
        }
        const std::uint32_t varsAt = std::uint32_t(file.size());
        PutBig32(file, std::uint32_t(vars_.size()));
        for (const auto& [name, block] : vars_) {
            PutBig32(file, block);
            file.push_back(std::uint8_t(name.size()));
            file.insert(file.end(), name.begin(), name.end());
        }
        const std::uint32_t varsLength = std::uint32_t(file.size()) - varsAt, indexAt = std::uint32_t(file.size());
        PutBig32(file, std::uint32_t(entries.size()));
        for (const auto& [at, length] : entries) {
            PutBig32(file, at);
            PutBig32(file, length);
        }
        const std::uint32_t indexLength = std::uint32_t(file.size()) - indexAt;
        std::vector<std::uint8_t> head;
        PutBig32(head, 1);
        PutBig32(head, std::uint32_t(entries.size() - 1));
        PutBig32(head, indexAt);
        PutBig32(head, indexLength);
        PutBig32(head, varsAt);
        PutBig32(head, varsLength);
        std::copy(head.begin(), head.end(), file.begin() + 8);
        return file;
    }

private:
    std::vector<std::vector<std::uint8_t>> blocks_;
    std::vector<std::pair<std::string, std::uint32_t>> vars_;
};

// Two-byte keys compared as bytes: {01 00} < {02 00} < {00 01} as numbers, but as bytes {00 01} sorts first.
const std::vector<std::vector<std::uint8_t>> InlineKeys = {{0x00, 0x01}, {0x01, 0x00}, {0x02, 0x00}, {0x03, 0x00}};

std::vector<std::uint8_t> TwoLevelInline(std::uint32_t* headerBlock) {
    Builder builder;
    std::vector<std::uint32_t> values;
    for (char c : std::string("abcd")) values.push_back(builder.Add(Text(std::string("value-") + c)));
    // The separator: the largest key of the first child, as a key block and inline (every page of the tree carries its keys).
    const std::uint32_t sep0 = builder.Add(InlineKeys[1]);
    const std::uint32_t leaf0 = builder.Add(Builder::Page(true, {{values[0], 0}, {values[1], 0}}, 0, {InlineKeys[0], InlineKeys[1]}));
    const std::uint32_t leaf1 = builder.Add(Builder::Page(true, {{values[2], 0}, {values[3], 0}}, 0, {InlineKeys[2], InlineKeys[3]}));
    const std::uint32_t root = builder.Add(Builder::Page(false, {{leaf0, sep0}}, leaf1, {InlineKeys[1]}));
    *headerBlock = builder.Add(Builder::TreeHeader(root, 4, 2));
    builder.Name("RENDITIONS", *headerBlock);
    return builder.File();
}

} // namespace

TEST_CASE("BomStore: variables by name, blocks by id, the null block empty") {
    std::uint32_t header = 0;
    const std::vector<std::uint8_t> file = TwoLevelInline(&header);
    std::string error;
    const auto store = BomStore::Open(file, &error);
    REQUIRE_MESSAGE(store.has_value(), error);
    CHECK(store->Variable("RENDITIONS") == header);
    CHECK(store->Variable("FACETKEYS") == 0);
    CHECK(store->Block(0).empty());
    CHECK(std::string(store->Block(1).begin(), store->Block(1).end()) == "value-a");
}

TEST_CASE("BomStore: a file that is not a BOM is refused") {
    const std::vector<std::uint8_t> file(64, 0);
    std::string error;
    CHECK_FALSE(BomStore::Open(file, &error).has_value());
    CHECK_FALSE(error.empty());
}

TEST_CASE("BomTree: inline keys found through a branch, in byte order, absent keys not found") {
    std::uint32_t header = 0;
    const std::vector<std::uint8_t> file = TwoLevelInline(&header);
    const auto store = BomStore::Open(file, nullptr);
    REQUIRE(store.has_value());
    const auto tree = BomTree::Open(*store, header, nullptr);
    REQUIRE(tree.has_value());
    CHECK(tree->EntryCount() == 4);
    const char expected[] = "abcd";
    for (std::size_t i = 0; i < InlineKeys.size(); ++i) {
        const auto value = tree->Find(InlineKeys[i]);
        REQUIRE(value.has_value());
        CHECK(std::string(value->begin(), value->end()) == std::string("value-") + expected[i]);
    }
    CHECK_FALSE(tree->Find(std::vector<std::uint8_t>{0x04, 0x00}).has_value());
    CHECK_FALSE(tree->Find(std::vector<std::uint8_t>{0x00, 0x00}).has_value());
    CHECK_FALSE(tree->Find(std::vector<std::uint8_t>{0x01}).has_value());
}

TEST_CASE("BomTree: keys in key blocks, a shorter key before a longer one with the same start") {
    Builder builder;
    const std::uint32_t vGlobe = builder.Add(Text("G")), vGlobeFill = builder.Add(Text("GF")), vZ = builder.Add(Text("Z"));
    const std::uint32_t kGlobe = builder.Add(Text("globe")), kGlobeFill = builder.Add(Text("globe.fill")), kZ = builder.Add(Text("zzz"));
    const std::uint32_t leaf = builder.Add(Builder::Page(true, {{vGlobe, kGlobe}, {vGlobeFill, kGlobeFill}, {vZ, kZ}}, 0));
    const std::uint32_t header = builder.Add(Builder::TreeHeader(leaf, 3, 0xffffffffu));
    const std::vector<std::uint8_t> file = builder.File();
    const auto store = BomStore::Open(file, nullptr);
    REQUIRE(store.has_value());
    const auto tree = BomTree::Open(*store, header, nullptr);
    REQUIRE(tree.has_value());
    const auto find = [&](const std::string& name) {
        const auto value = tree->Find(Text(name));
        return value ? std::string(value->begin(), value->end()) : std::string("-");
    };
    CHECK(find("globe") == "G");
    CHECK(find("globe.fill") == "GF");
    CHECK(find("zzz") == "Z");
    CHECK(find("glob") == "-");
    CHECK(find("globe.") == "-");
}
