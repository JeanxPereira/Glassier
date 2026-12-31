#include <Shard/Recipe.h>

#include <Shard/Crypto.h>

#include <lzfse.h>

#include <algorithm>
#include <bit>
#include <cstring>
#include <fstream>
#include <iterator>
#include <limits>
#include <set>
#include <string_view>
#include <system_error>
#include <type_traits>

// A `.shard` file, little endian:
//    0  "SHRD"
//    4  the version, 2
//    8  the body's size, and the size it is packed to
//   16  the mark of the sixteen bytes above and of all that follows this header
//   32  the body, packed with LZFSE
//    .  the marks of the blocks, then of the files: nothing packs them
// The body is made of columns, each thing's one number after the other's, for like lies beside like there. A number is told as how far it is from what
// the ones before lead to expect, and what goes as expected is a row of zeros. `Tell` below is its whole layout.
namespace Shard {

namespace {

using Crypto::Buffer;

constexpr char kMagic[4] = {'S', 'H', 'R', 'D'};
constexpr std::uint32_t kVersion = 2;
constexpr std::uint32_t kLargest = 1 << 26, kMost = 1 << 20;   // of a body's bytes, and of things of a kind
struct Header {
    char magic[4];
    std::uint32_t version, size, packed;
    Mark mark;
};
static_assert(sizeof(Header) == 32 && std::endian::native == std::endian::little);

// The body, written or read: the same calls do both, so there is one description of it.
class Body {
public:
    Body() = default;
    explicit Body(Buffer bytes) : bytes_(std::move(bytes)), reading_(true) {}

    bool Reading() const { return reading_; }
    bool Good() const { return good_; }
    bool Ended() const { return at_ == bytes_.size(); }
    const Buffer& Bytes() const { return bytes_; }

    void Byte(std::uint8_t* byte) {
        if (!reading_) bytes_.push_back(*byte);
        else if (at_ < bytes_.size()) *byte = bytes_[at_++];
        else good_ = false, *byte = 0;
    }

    // One number of each of `things`: `field` gives the number itself, `expected` what the thing before (none for the first) leads to. The zeros all of
    // them end in are told once, and their bytes are laid the highest of all first.
    template <typename Things, typename Field, typename Expected> void Numbers(Things& things, Field field, Expected expected) {
        std::vector<std::uint64_t> told(things.size());
        std::uint8_t width = 0, shift = 0;
        if (!reading_) {
            std::uint64_t all = 0, largest = 0;
            for (std::size_t i = 0; i < told.size(); ++i) all |= told[i] = static_cast<std::uint64_t>(field(things[i])) - expected(i == 0 ? nullptr : &things[i - 1], things[i]);
            shift = all == 0 ? std::uint8_t(0) : static_cast<std::uint8_t>(std::countr_zero(all));
            for (std::uint64_t& number : told) {
                const auto apart = static_cast<std::int64_t>(number) >> shift;
                largest |= number = static_cast<std::uint64_t>(apart) << 1 ^ static_cast<std::uint64_t>(apart >> 63);   // the sign last
            }
            width = static_cast<std::uint8_t>((std::bit_width(largest) + 7) / 8);
        }
        Byte(&width), Byte(&shift);
        if (reading_ && (width > 8 || shift > 63 || width * told.size() > bytes_.size() - at_)) good_ = false;
        if (!good_) return;
        for (int plane = width; plane-- > 0;)
            for (std::uint64_t& number : told) {
                auto byte = static_cast<std::uint8_t>(number >> 8 * plane);
                Byte(&byte);
                if (reading_) number = number << 8 | byte;
            }
        if (!reading_) return;
        for (std::size_t i = 0; i < told.size(); ++i) {
            const std::uint64_t apart = (told[i] >> 1 ^ (0 - (told[i] & 1))) << shift, number = apart + expected(i == 0 ? nullptr : &things[i - 1], things[i]);
            auto& to = field(things[i]);
            using Number = std::remove_reference_t<decltype(to)>;
            good_ = good_ && number <= std::numeric_limits<Number>::max();
            to = static_cast<Number>(number);
        }
    }
    template <typename Things, typename Field> void Numbers(Things& things, Field field) {
        Numbers(things, field, [](const auto*, const auto&) { return std::uint64_t(0); });
    }

    // How many things each of `lists` has, which are made when read.
    template <typename Lists, typename Expected> void Counts(const Lists& lists, Expected expected) {
        std::vector<std::uint32_t> counts;
        for (const auto* const list : lists) counts.push_back(static_cast<std::uint32_t>(list->size()));
        Numbers(counts, [](std::uint32_t& count) -> auto& { return count; }, [&](const std::uint32_t*, const std::uint32_t& count) { return expected(static_cast<std::size_t>(&count - counts.data())); });
        std::uint64_t all = 0;
        for (const std::uint32_t count : counts) all += count;
        good_ = good_ && all <= kMost;
        for (std::size_t i = 0; good_ && reading_ && i < lists.size(); ++i) lists[i]->resize(counts[i]);
    }
    template <typename Lists> void Counts(const Lists& lists) {
        Counts(lists, [](std::size_t) { return std::uint64_t(0); });
    }

    // Texts, each led by how much of the one before it begins with.
    void Texts(const std::vector<std::string*>& texts) {
        std::vector<std::uint32_t> shared(texts.size());
        std::vector<std::string> rests(texts.size());
        std::vector<std::string*> lists;
        for (std::string& rest : rests) lists.push_back(&rest);
        for (std::size_t i = 0; !reading_ && i < texts.size(); ++i) {
            if (i != 0) shared[i] = static_cast<std::uint32_t>(std::ranges::mismatch(*texts[i - 1], *texts[i]).in1 - texts[i - 1]->begin());
            rests[i] = texts[i]->substr(shared[i]);
        }
        Numbers(shared, [](std::uint32_t& each) -> auto& { return each; });
        Counts(lists);
        for (std::size_t i = 0; good_ && i < texts.size(); ++i) {
            for (char& letter : rests[i]) {
                auto byte = static_cast<std::uint8_t>(letter);
                Byte(&byte), letter = static_cast<char>(byte);
            }
            if (!reading_) continue;
            if (shared[i] > (i == 0 ? 0 : texts[i - 1]->size())) good_ = false;
            else *texts[i] = (i == 0 ? std::string() : texts[i - 1]->substr(0, shared[i])) + rests[i];
        }
    }

    // Runs of bytes that are alike: all the first bytes, then all the second, each told by how it differs from the one before.
    void Rows(const std::vector<Buffer*>& rows) {
        Counts(rows);
        std::size_t longest = 0;
        for (const Buffer* const row : rows) longest = std::max(longest, row->size());
        for (std::size_t i = 0; good_ && i < longest; ++i) {
            std::uint8_t before = 0;
            for (Buffer* const row : rows) {
                if (i >= row->size()) continue;
                auto byte = static_cast<std::uint8_t>((*row)[i] ^ before);
                Byte(&byte);
                if (reading_) (*row)[i] = static_cast<std::uint8_t>(byte ^ before);
                before = (*row)[i];
            }
        }
    }

private:
    Buffer bytes_;
    std::size_t at_ = 0;
    bool reading_ = false, good_ = true;
};

// The recipe's layout in a body, for both ways.
void Tell(Body& body, Recipe& recipe) {
    const auto itself = [](auto& number) -> auto& { return number; };
    body.Texts({&recipe.build, &recipe.url});
    std::vector<std::uint64_t> archive{recipe.archive};
    body.Numbers(archive, itself);
    recipe.archive = archive[0];

    std::vector<Block>& blocks = recipe.blocks;
    body.Counts(std::vector{&blocks});
    body.Numbers(blocks, [](Block& block) -> auto& { return block.index; }, [](const Block* before, const Block&) { return before == nullptr ? std::uint64_t(0) : before->index + std::uint64_t(1); });
    body.Numbers(blocks, [](Block& block) -> auto& { return block.packed; });
    body.Numbers(blocks, [](Block& block) -> auto& { return block.raw; }, [](const Block*, const Block&) { return kBlockSize; });
    body.Numbers(blocks, [](Block& block) -> auto& { return block.at; }, [](const Block* before, const Block&) { return before == nullptr ? std::uint64_t(0) : before->at + before->packed; });

    std::vector<std::string*> texts;
    body.Counts(std::vector{&recipe.folders});
    for (std::string& folder : recipe.folders) texts.push_back(&folder);
    body.Texts(texts);

    std::vector<File>& files = recipe.files;
    body.Counts(std::vector{&files});
    texts.clear();
    for (File& file : files) texts.push_back(&file.path);
    body.Texts(texts);
    body.Numbers(files, [](File& file) -> auto& { return file.size; });
    std::vector<std::uint8_t> kinds;   // 1 for one that is packed, 2 for one that is cut
    for (const File& file : files) kinds.push_back(static_cast<std::uint8_t>((file.packed ? 1 : 0) | (file.cut ? 2 : 0)));
    body.Numbers(kinds, itself);
    std::vector<Cut*> cuts;
    for (std::size_t i = 0; i < files.size(); ++i) {
        if (body.Reading()) files[i].packed = (kinds[i] & 1) != 0;
        if (body.Reading() && (kinds[i] & 2) != 0) files[i].cut.emplace();
        if (files[i].cut) cuts.push_back(&*files[i].cut);
    }

    // A whole file has every chunk there is of it, one after the other in the image.
    std::vector<std::vector<Chunk>*> pieces;
    for (File& file : files) pieces.push_back(&file.chunks);
    body.Counts(pieces, [&](std::size_t i) { return (files[i].size + kChunkSize - 1) / kChunkSize; });
    struct Placed {
        Chunk* chunk;
        const Chunk* before;   // in its file
    };
    std::vector<Placed> chunks;
    std::vector<std::vector<Span>*> lists;
    for (File& file : files)
        for (Chunk& chunk : file.chunks) chunks.push_back({&chunk, &chunk == file.chunks.data() ? nullptr : &chunk - 1}), lists.push_back(&chunk.spans);
    body.Numbers(chunks, [](const Placed& placed) -> auto& { return placed.chunk->index; }, [](const Placed*, const Placed& placed) { return placed.before == nullptr ? std::uint64_t(0) : placed.before->index + std::uint64_t(1); });
    body.Counts(lists, [](std::size_t) { return std::uint64_t(1); });
    std::vector<Span*> spans;
    for (std::vector<Span>* const list : lists)
        for (Span& span : *list) spans.push_back(&span);
    body.Numbers(spans, [](Span* span) -> auto& { return span->size; });
    body.Numbers(spans, [](Span* span) -> auto& { return span->at; }, [](Span* const* before, const Span*) { return before == nullptr ? std::uint64_t(0) : (*before)->at + (*before)->size; });

    std::vector<Buffer*> rows;
    std::vector<std::vector<std::pair<std::string, Buffer>>*> names;
    std::vector<std::vector<Drawing>*> sets;
    for (Cut* const cut : cuts) rows.push_back(&cut->format), names.push_back(&cut->names), sets.push_back(&cut->drawings);
    body.Rows(rows);
    body.Counts(names);
    body.Counts(sets);
    texts.clear(), rows.clear();
    std::vector<Drawing*> drawings;
    for (Cut* const cut : cuts) {
        for (auto& [name, value] : cut->names) texts.push_back(&name), rows.push_back(&value);
        for (Drawing& drawing : cut->drawings) drawings.push_back(&drawing);
    }
    body.Texts(texts);
    body.Rows(rows);
    rows.clear();
    for (Drawing* const drawing : drawings) rows.push_back(&drawing->key);
    body.Rows(rows);
    body.Numbers(drawings, [](Drawing* drawing) -> auto& { return drawing->size; });
    body.Numbers(drawings, [](Drawing* drawing) -> auto& { return drawing->from; }, [](Drawing* const* before, const Drawing*) { return before == nullptr ? std::uint64_t(0) : (*before)->from; });
}

// A path that goes nowhere but under the root it is given.
bool Inside(const std::string& path) {
    const std::filesystem::path read(path);
    return !path.empty() && path.find_first_of(std::string_view(":\\\0", 3)) == path.npos && read.is_relative() && !read.has_root_path() && std::ranges::none_of(read, [](const auto& part) { return part == ".."; });
}

// Whether its numbers can be true.
bool Sound(const Recipe& recipe) {
    return std::ranges::all_of(recipe.blocks, [](const Block& block) { return block.raw <= kBlockSize && block.packed <= 2 * kBlockSize; }) &&
           std::ranges::is_sorted(recipe.blocks, {}, &Block::index) && std::ranges::all_of(recipe.folders, Inside) && std::ranges::all_of(recipe.files, [](const File& file) {
               return Inside(file.path) &&
                      std::ranges::all_of(file.chunks, [&](const Chunk& chunk) { return chunk.index * kChunkSize < std::max<std::uint64_t>(file.size, 1) && std::ranges::all_of(chunk.spans, [](const Span& span) { return span.size <= 2 * kChunkSize; }); }) &&
                      (!file.cut || std::ranges::all_of(file.cut->drawings, [&](const Drawing& drawing) { return drawing.from <= file.size && drawing.size <= file.size - drawing.from; }));
           });
}

template <typename Each> void Marks(Recipe& recipe, Each each) {
    for (Block& block : recipe.blocks) each(block.mark);
    for (File& file : recipe.files) each(file.mark);
}

// Of the file but for the mark itself.
Mark MarkOfAll(const Buffer& file) {
    Buffer rest(file.begin(), file.begin() + offsetof(Header, mark));
    rest.insert(rest.end(), file.begin() + sizeof(Header), file.end());
    return Crypto::MarkOf(rest);
}

} // namespace

const Block* Recipe::Find(std::uint32_t index) const {
    const auto at = std::ranges::lower_bound(blocks, index, {}, &Block::index);
    return at != blocks.end() && at->index == index ? &*at : nullptr;
}

std::optional<Recipe> Read(const std::filesystem::path& file, std::string* error) {
    const auto refuse = [&](const char* why) {
        if (error != nullptr) *error = file.string() + ": " + why;
        return std::nullopt;
    };
    std::ifstream in(file, std::ios::binary);
    if (!in) return refuse("cannot be read");
    const Buffer bytes{std::istreambuf_iterator<char>(in), {}};
    Header header{};
    if (bytes.size() >= sizeof header) std::memcpy(&header, bytes.data(), sizeof header);
    if (std::memcmp(header.magic, kMagic, sizeof kMagic) != 0 || header.version != kVersion) return refuse("is not a recipe of this version");
    if (header.size > kLargest || header.packed > bytes.size() - sizeof header || MarkOfAll(bytes) != header.mark) return refuse("is damaged");
    Buffer raw(std::size_t(header.size) + 1);   // one more, by which a longer one is told
    if (lzfse_decode_buffer(raw.data(), raw.size(), bytes.data() + sizeof header, header.packed, nullptr) != header.size) return refuse("does not unpack");
    raw.resize(header.size);
    Body body(std::move(raw));
    Recipe recipe;
    Tell(body, recipe);
    const std::size_t marks = sizeof header + header.packed;
    if (!body.Good() || !body.Ended() || bytes.size() - marks != sizeof(Mark) * (recipe.blocks.size() + recipe.files.size()) || !Sound(recipe)) return refuse("says what cannot be");
    const std::uint8_t* at = bytes.data() + marks;
    Marks(recipe, [&](Mark& mark) { std::memcpy(mark.data(), at, sizeof mark), at += sizeof mark; });
    return recipe;
}

bool Write(const Recipe& recipe, const std::filesystem::path& file, std::string* error) {
    Recipe told = recipe;
    std::ranges::sort(told.blocks, {}, &Block::index);
    Body body;
    Tell(body, told);
    Buffer bytes(sizeof(Header) + body.Bytes().size() + 4096);
    Header header{{}, kVersion, static_cast<std::uint32_t>(body.Bytes().size()), 0, {}};
    std::memcpy(header.magic, kMagic, sizeof kMagic);
    header.packed = static_cast<std::uint32_t>(lzfse_encode_buffer(bytes.data() + sizeof header, bytes.size() - sizeof header, body.Bytes().data(), body.Bytes().size(), nullptr));
    bytes.resize(sizeof header + header.packed);
    Marks(told, [&](const Mark& mark) { bytes.insert(bytes.end(), mark.begin(), mark.end()); });
    std::memcpy(bytes.data(), &header, sizeof header);
    header.mark = MarkOfAll(bytes);
    std::memcpy(bytes.data(), &header, sizeof header);
    std::ofstream to(file, std::ios::binary);
    if (header.packed != 0 && body.Bytes().size() <= kLargest) to.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    else to.setstate(std::ios::failbit);
    to.close();
    if (!to && error != nullptr) *error = "cannot write " + file.string();
    return static_cast<bool>(to);
}

std::vector<std::uint32_t> BlocksOf(const std::vector<File>& files) {
    std::set<std::uint32_t> blocks;
    for (const File& file : files)
        for (const Chunk& chunk : file.chunks)
            for (const Span& span : chunk.spans)
                for (std::uint64_t i = span.at / kBlockSize; span.size != 0 && i <= (span.at + span.size - 1) / kBlockSize; ++i) blocks.insert(static_cast<std::uint32_t>(i));
    return {blocks.begin(), blocks.end()};
}

} // namespace Shard
