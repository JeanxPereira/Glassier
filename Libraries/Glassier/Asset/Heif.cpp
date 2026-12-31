#include "Asset/Heif.h"

#include <algorithm>
#include <cstring>
#include <map>
#include <optional>
#include <utility>

namespace Glassier::Asset {

namespace {

using Span = std::span<const std::uint8_t>;

// Big-endian numbers one after another; past the end they are zeros and `good` falls.
struct Reader {
    Span bytes;
    std::size_t at = 0;
    bool good = true;
    //@own: the next n bytes as one number
    std::uint64_t Take(std::size_t n) {
        if (n > bytes.size() - std::min(at, bytes.size())) {
            good = false;
            return 0;
        }
        std::uint64_t value = 0;
        for (std::size_t i = 0; i < n; ++i) value = value << 8 | bytes[at++];
        return value;
    }
};

struct Box {
    std::string type;
    Span body;
};

//@own: the boxes side by side in a span
std::vector<Box> BoxesOf(Span bytes) {
    std::vector<Box> boxes;
    for (std::size_t at = 0; bytes.size() - at >= 8;) {
        Reader reader {bytes, at};
        std::uint64_t size = reader.Take(4);
        std::string type(reinterpret_cast<const char*>(bytes.data() + at + 4), 4);
        reader.at += 4;
        if (size == 1) size = reader.Take(8);
        if (size == 0) size = bytes.size() - at;
        if (size < reader.at - at || size > bytes.size() - at) break;
        boxes.push_back({std::move(type), bytes.subspan(reader.at, size - (reader.at - at))});
        at += size;
    }
    return boxes;
}

//@own: the first box of a type
std::optional<Span> Find(const std::vector<Box>& boxes, const char* type) {
    const auto it = std::ranges::find(boxes, type, &Box::type);
    return it == boxes.end() ? std::nullopt : std::optional(it->body);
}

//@own: a box's body past its version and flags
Span Full(Span body) { return body.subspan(std::min<std::size_t>(4, body.size())); }

//@own: a NAL unit after a start code
void AppendUnit(std::vector<std::uint8_t>& stream, Span unit) {
    stream.insert(stream.end(), {0, 0, 0, 1});
    stream.insert(stream.end(), unit.begin(), unit.end());
}

} // namespace

//@own: ISO/IEC 23008-12's boxes: pitm, iloc, iref (dimg), ipma and ipco, for a grid of hvc1 items or one alone
bool ReadHeif(std::span<const std::uint8_t> file, HeifPicture* picture, std::string* error) {
    const auto fail = [&](const char* why) {
        if (error != nullptr) *error = std::string("ReadHeif: ") + why;
        return false;
    };
    *picture = {};
    const std::optional<Span> meta = Find(BoxesOf(file), "meta");
    if (!meta) return fail("no meta box");
    const std::vector<Box> boxes = BoxesOf(Full(*meta));
    const std::optional<Span> pitm = Find(boxes, "pitm"), iloc = Find(boxes, "iloc"), iprp = Find(boxes, "iprp");
    if (!pitm || !iloc || !iprp || pitm->empty() || iloc->empty()) return fail("no primary item, places or properties");
    Reader primaryReader {Full(*pitm)};
    const std::uint64_t primary = primaryReader.Take((*pitm)[0] == 0 ? 2 : 4);

    // Where each item's bytes are.
    std::map<std::uint64_t, std::vector<std::uint8_t>> items;
    {
        const Span idat = Find(boxes, "idat").value_or(Span {});
        const unsigned version = (*iloc)[0];
        Reader r {Full(*iloc)};
        const auto sizes = static_cast<unsigned>(r.Take(2));
        const std::size_t offsetSize = sizes >> 12, lengthSize = sizes >> 8 & 15, baseSize = sizes >> 4 & 15, indexSize = version > 0 ? sizes & 15 : 0;
        const std::uint64_t count = r.Take(version < 2 ? 2 : 4);
        for (std::uint64_t i = 0; i < count && r.good; ++i) {
            const std::uint64_t id = r.Take(version < 2 ? 2 : 4), method = version > 0 ? r.Take(2) & 15 : 0;
            r.Take(2);
            const std::uint64_t base = r.Take(baseSize), extents = r.Take(2);
            const Span from = method == 1 ? idat : file;
            for (std::uint64_t e = 0; e < extents && r.good; ++e) {
                r.Take(indexSize);
                const std::uint64_t offset = base + r.Take(offsetSize), length = r.Take(lengthSize);
                if (method > 1 || offset > from.size() || length > from.size() - offset) return fail("an item's bytes are not in the file");
                const Span bytes = from.subspan(offset, length);
                items[id].insert(items[id].end(), bytes.begin(), bytes.end());
            }
        }
        if (!r.good) return fail("the item places are cut short");
    }
    // Each item's properties, by their place in ipco.
    const std::vector<Box> parts = BoxesOf(*iprp);
    const std::vector<Box> properties = BoxesOf(Find(parts, "ipco").value_or(Span {}));
    std::map<std::uint64_t, std::vector<std::size_t>> owned;
    if (const std::optional<Span> ipma = Find(parts, "ipma"); ipma && ipma->size() >= 4) {
        const bool wide = ((*ipma)[3] & 1) != 0;
        Reader r {Full(*ipma)};
        const std::uint64_t count = r.Take(4);
        for (std::uint64_t i = 0; i < count && r.good; ++i) {
            const std::uint64_t id = r.Take((*ipma)[0] < 1 ? 2 : 4), n = r.Take(1);
            for (std::uint64_t k = 0; k < n; ++k)
                if (const std::uint64_t index = r.Take(wide ? 2 : 1) & (wide ? 0x7FFFu : 0x7Fu); index > 0 && index <= properties.size()) owned[id].push_back(index - 1);
        }
    }
    const auto property = [&](std::uint64_t item, const char* type) -> std::optional<Span> {
        for (const std::size_t i : owned[item])
            if (properties[i].type == type) return properties[i].body;
        return std::nullopt;
    };
    const auto extent = [&](std::uint64_t item, int& width, int& height) {
        const std::optional<Span> ispe = property(item, "ispe");
        if (!ispe) return false;
        Reader r {Full(*ispe)};
        const std::uint64_t w = r.Take(4), h = r.Take(4);
        width = static_cast<int>(w), height = static_cast<int>(h);
        return r.good && w > 0 && h > 0 && w <= 16384 && h <= 16384;
    };
    if (!extent(primary, picture->width, picture->height)) return fail("the picture has no size");
    if (const std::optional<Span> turned = property(primary, "irot"); turned && !turned->empty() && ((*turned)[0] & 3) != 0) return fail("a turned picture");
    if (property(primary, "imir")) return fail("a mirrored picture");

    // The tiles a grid is derived from, or the item itself.
    std::vector<std::uint64_t> tiles;
    if (const std::optional<Span> iref = Find(boxes, "iref"); iref && !iref->empty())
        for (const Box& reference : BoxesOf(Full(*iref))) {
            const std::size_t wide = (*iref)[0] == 0 ? 2 : 4;
            Reader r {reference.body};
            if (reference.type != "dimg" || r.Take(wide) != primary) continue;
            for (std::uint64_t n = r.Take(2); n > 0 && r.good; --n) tiles.push_back(r.Take(wide));
        }
    if (tiles.empty()) {
        tiles.push_back(primary);
    } else {
        // The grid: a version, flags, the rows and the columns less one, then the size again.
        const std::vector<std::uint8_t>& grid = items[primary];
        if (grid.size() < 8) return fail("no grid");
        picture->rows = grid[2] + 1, picture->columns = grid[3] + 1;
    }
    if (tiles.size() != static_cast<std::size_t>(picture->rows) * static_cast<std::size_t>(picture->columns)) return fail("a grid of another number of tiles");
    if (!extent(tiles[0], picture->tileWidth, picture->tileHeight)) return fail("the tiles have no size");
    if (picture->tileWidth * picture->columns < picture->width || picture->tileHeight * picture->rows < picture->height) return fail("the tiles do not cover the picture");
    for (const std::uint64_t item : {primary, tiles[0]})
        if (const std::optional<Span> colr = property(item, "colr"); colr && colr->size() >= 11 && std::memcmp(colr->data(), "nclx", 4) == 0) {
            Reader r {*colr, 8};
            picture->matrix = static_cast<int>(r.Take(2)), picture->fullRange = (r.Take(1) & 0x80) != 0;
            break;
        }
    for (const std::uint64_t item : tiles) {
        const std::optional<Span> hvcc = property(item, "hvcC");
        if (!hvcc || hvcc->size() < 23) return fail("a tile that is no HEVC picture");
        std::vector<std::uint8_t>& stream = picture->tiles.emplace_back();
        Reader r {*hvcc, 21};
        const std::size_t lengthBytes = (r.Take(1) & 3) + 1;
        for (std::uint64_t arrays = r.Take(1); arrays > 0 && r.good; --arrays) {
            r.Take(1);
            for (std::uint64_t units = r.Take(2); units > 0 && r.good; --units) {
                const std::uint64_t length = r.Take(2);
                if (!r.good || length > r.bytes.size() - r.at) return fail("a parameter set is cut short");
                AppendUnit(stream, r.bytes.subspan(r.at, length));
                r.at += length;
            }
        }
        const std::vector<std::uint8_t>& coded = items[item];
        for (Reader units {coded}; units.at < coded.size();) {
            const std::uint64_t length = units.Take(lengthBytes);
            if (!units.good || length > coded.size() - units.at) return fail("a tile is cut short");
            AppendUnit(stream, Span(coded).subspan(units.at, length));
            units.at += length;
        }
    }
    return true;
}

} // namespace Glassier::Asset
