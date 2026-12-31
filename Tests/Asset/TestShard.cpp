#include <doctest/doctest.h>

#include <Shard/Archive.h>
#include <Shard/Catalog.h>
#include <Shard/Recipe.h>
#include <Shard/Shard.h>

#include <Glassier/Asset/PropertyList.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <string_view>

namespace {

// A folder of the test's own, erased at its end.
struct Folder {
    std::filesystem::path path = std::filesystem::temp_directory_path() / "GlassierTestShard";
    Folder() { std::filesystem::remove_all(path), std::filesystem::create_directories(path); }
    ~Folder() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
};

void Save(const std::filesystem::path& file, const Shard::Crypto::Buffer& bytes) { std::ofstream(file, std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())); }

Shard::Crypto::Bytes Text(std::string_view text) { return {reinterpret_cast<const std::uint8_t*>(text.data()), text.size()}; }

// Enough drawings for a tree of several pages.
Shard::Kept Many() {
    Shard::Kept kept{"26B131", {'t', 'm', 'f', 'k', 0, 0, 0, 0, 1, 0, 0, 0, 17, 0, 0, 0}, {}, {}};
    for (int i = 0; i < 1200; ++i) {
        kept.names["symbol." + std::to_string(i)] = {0, 0, 0, 0, 1, 0, 17, 0, static_cast<std::uint8_t>(i), static_cast<std::uint8_t>(i >> 8)};
        kept.drawings[{static_cast<std::uint8_t>(i), static_cast<std::uint8_t>(i >> 8)}] = Shard::Crypto::Buffer(static_cast<std::size_t>(1 + i % 7), static_cast<std::uint8_t>(i));
    }
    return kept;
}

} // namespace

TEST_CASE("Shard: the small catalog reads back as it was written, whatever its size") {
    const Folder folder;
    const Shard::Kept kept = Many();
    const std::filesystem::path file = folder.path / "Assets.car";
    Save(file, Shard::WriteKept(kept));
    const std::optional<Shard::Kept> read = Shard::ReadKept(file);
    REQUIRE(read);
    CHECK(read->build == kept.build);
    CHECK(read->format == kept.format);
    CHECK(read->names == kept.names);
    CHECK(read->drawings == kept.drawings);

    // Found one by one as Glassier asks for them, across the pages.
    Shard::Cut cut;
    for (const auto& [name, value] : kept.names) cut.names.emplace_back(name, value);
    for (const auto& [key, value] : kept.drawings) cut.drawings.push_back({key, 0, 0});
    CHECK(Shard::Holds(file, "26B131", cut));
    CHECK_FALSE(Shard::Holds(file, "27A1", cut));
    cut.names.emplace_back("another", Shard::Crypto::Buffer());
    CHECK_FALSE(Shard::Holds(file, "26B131", cut));

    // One that does not say it is Shard's is Apple's own, whose older names are in a list beside it: the drawings are enough.
    Shard::Crypto::Buffer apples = Shard::WriteKept(kept);
    const std::string_view maker = "Shard 26B131";
    std::ranges::fill(std::ranges::search(apples, maker, {}, [](std::uint8_t byte) { return static_cast<char>(byte); }), std::uint8_t(0));
    Save(file, apples);
    CHECK(Shard::Holds(file, "26B131", cut));
    cut.drawings.push_back({{0xff, 0xff}, 0, 0});
    CHECK_FALSE(Shard::Holds(file, "26B131", cut));
}

TEST_CASE("Shard: the empty list of older names is a property list") {
    const Shard::Crypto::Buffer bytes = Shard::NoAliases();
    const Glassier::Asset::PropertyList list(bytes);
    REQUIRE(list.Valid());
    std::map<std::string, std::string> table;
    std::string error;
    CHECK(Glassier::Asset::StringDictionary(list, list.Top(), &table, &error));
    CHECK(table.empty());
}

TEST_CASE("Shard: a recipe reads back, and names no file outside its root") {
    const Folder folder;
    Shard::Recipe recipe;
    recipe.build = "26B131", recipe.url = "https://example.com/release.ipsw", recipe.archive = 7;
    recipe.blocks.push_back({0, 1ull << 40, 40, Shard::kBlockSize, {7}});
    recipe.blocks.push_back({3, 100, 50, 60, {1, 2, 3}});
    recipe.folders = {"System/A Folder/pt_BR.lproj"};
    recipe.files.push_back({"System/A File.car", 70000, true, {4, 5}, {{1, {{3 * Shard::kBlockSize + 5, 9}, {3 * Shard::kBlockSize + 40, 2}}}}, Shard::Cut{{1, 2}, {{"play.fill", {4}}}, {{{8, 9}, 65540, 3}, {{8, 9, 10}, 8, 700}}}});
    recipe.files.push_back({"System/A Font.ttf", 6, false, {6}, {{0, {{5, 6}}}}, {}});
    std::string error;
    const std::filesystem::path file = folder.path / "A.shard";
    REQUIRE(Shard::Write(recipe, file, &error));
    const std::optional<Shard::Recipe> read = Shard::Read(file, &error);
    REQUIRE_MESSAGE(read, error);
    REQUIRE(Shard::Write(*read, folder.path / "B.shard", &error));
    const auto text = [](const std::filesystem::path& from) {
        std::ifstream in(from, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), {});
    };
    CHECK(text(file) == text(folder.path / "B.shard"));
    CHECK(read->build == recipe.build);
    CHECK(read->url == recipe.url);
    CHECK(read->archive == recipe.archive);
    CHECK(read->folders == recipe.folders);
    REQUIRE(read->blocks.size() == 2);
    CHECK(read->blocks[1].at == 100);
    CHECK(read->blocks[1].raw == 60);
    CHECK(read->blocks[1].mark == recipe.blocks[1].mark);
    REQUIRE(read->files.size() == 2);
    const Shard::File& cut = read->files[0];
    CHECK(cut.path == recipe.files[0].path);
    CHECK(cut.packed);
    CHECK(cut.mark == recipe.files[0].mark);
    REQUIRE(cut.chunks.size() == 1);
    CHECK(cut.chunks[0].index == 1);
    REQUIRE(cut.chunks[0].spans.size() == 2);
    CHECK(cut.chunks[0].spans[1].at == 3 * Shard::kBlockSize + 40);
    CHECK(cut.chunks[0].spans[1].size == 2);
    REQUIRE(cut.cut);
    CHECK(cut.cut->format == recipe.files[0].cut->format);
    CHECK(cut.cut->names == recipe.files[0].cut->names);
    REQUIRE(cut.cut->drawings.size() == 2);
    CHECK(cut.cut->drawings[1].from == 8);
    CHECK(cut.cut->drawings[1].size == 700);
    CHECK(cut.cut->drawings[1].key == recipe.files[0].cut->drawings[1].key);
    CHECK_FALSE(read->files[1].cut);
    CHECK(read->files[1].chunks[0].spans[0].at == 5);
    CHECK(Shard::Weight(*read) == 90);
    CHECK(Shard::Missing(*read, folder.path).files.size() == 2);

    // Not a byte of it is taken that is not as it was written, nor one missing.
    const std::string whole = text(file);
    for (std::size_t i = 0; i <= whole.size(); ++i) {
        std::string other = whole;
        if (i < whole.size()) other[i] = static_cast<char>(other[i] ^ 1);
        else other.pop_back();
        std::ofstream(file, std::ios::binary) << other;
        CAPTURE(i);
        CHECK_FALSE(Shard::Read(file, &error));
    }

    for (const char* path : {"../outside", "System/../../outside", "/outside", "C:/outside", "System\\outside"}) {
        CAPTURE(path);
        recipe.files[0].path = path;
        REQUIRE(Shard::Write(recipe, file, &error));
        CHECK_FALSE(Shard::Read(file, &error));
    }
}

TEST_CASE("Shard: the ciphers give the standards' own answers") {
    using namespace Shard::Crypto;
    const auto hex = [](const auto& bytes) {
        std::string text;
        for (const std::uint8_t byte : bytes) text += "0123456789abcdef"[byte >> 4], text += "0123456789abcdef"[byte & 15];
        return text;
    };
    // RFC 5869, appendix A.1.
    const Buffer secret(22, 0x0b), salt{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12}, info{0xf0, 0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8, 0xf9};
    CHECK(hex(Expand(Extract(salt, secret), info, 42)) == "3cb25f25faacd57a90434f64d0362f2a2d2d0a90cf1a5a4c5db02d56ecc4c5bf34007208d5b887185865");
    // NIST SP 800-38A, F.5.5: the first two blocks, the counter carried over its last bytes.
    const Buffer key{0x60, 0x3d, 0xeb, 0x10, 0x15, 0xca, 0x71, 0xbe, 0x2b, 0x73, 0xae, 0xf0, 0x85, 0x7d, 0x77, 0x81, 0x1f, 0x35, 0x2c, 0x07, 0x3b, 0x61, 0x08, 0xd7, 0x2d, 0x98, 0x10, 0xa3, 0x09, 0x14, 0xdf, 0xf4};
    Buffer start(16), data(32);
    for (std::uint8_t i = 0; i < 16; ++i) start[i] = static_cast<std::uint8_t>(0xf0 + i);
    const Buffer plain{0x6b, 0xc1, 0xbe, 0xe2, 0x2e, 0x40, 0x9f, 0x96, 0xe9, 0x3d, 0x7e, 0x11, 0x73, 0x93, 0x17, 0x2a, 0xae, 0x2d, 0x8a, 0x57, 0x1e, 0x03, 0xac, 0x9c, 0x9e, 0xb7, 0x6f, 0xac, 0x45, 0xaf, 0x8e, 0x51};
    data = plain;
    REQUIRE(Counter(key, start, data));
    CHECK(hex(data) == "601ec313775789a5b7a7f504bbf3d228f443e3ca4d62b59aca84e990cacaf5c5");
    CHECK(hex(Sha256(Text("abc"))) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
}
