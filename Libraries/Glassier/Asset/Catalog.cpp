#include <Glassier/Asset/Catalog.h>

#include "Asset/Deepmap2.h"
#include <Glassier/Platform/ImageIo.h>
#include <Glassier/Platform/MappedFile.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <map>
#include <mutex>

#include <lzfse.h>

namespace Glassier::Asset {

namespace {

//@own: a little-endian u32 at `at`, the catalog's own structures
std::uint32_t Little32(Bytes bytes, std::size_t at) {
    return std::uint32_t(bytes[at]) | std::uint32_t(bytes[at + 1]) << 8 | std::uint32_t(bytes[at + 2]) << 16 | std::uint32_t(bytes[at + 3]) << 24;
}

//@own: a little-endian u16 at `at`
std::uint16_t Little16(Bytes bytes, std::size_t at) { return std::uint16_t(bytes[at] | bytes[at + 1] << 8); }

//@own: a binary16 as a float, exact
float HalfToFloat(std::uint16_t bits) {
    const std::uint32_t sign = std::uint32_t(bits & 0x8000u) << 16, e = (bits >> 10) & 0x1Fu, m = bits & 0x3FFu;
    if (e == 0x1F) return std::bit_cast<float>(sign | 0x7F800000u | (m << 13));
    const float magnitude = e != 0 ? std::ldexp(float(m | 0x400u), int(e) - 25) : std::ldexp(float(m), -24);
    return sign != 0 ? -magnitude : magnitude;
}

//@own: sets *error and returns nothing
std::unique_ptr<Catalog> Refuse(std::string* error, const std::string& why) {
    if (error != nullptr) *error = why;
    return nullptr;
}

} // namespace

//@re D CoreUI -[CUICommonAssetStorage _commonInitWithStorage:forWritting:]
std::unique_ptr<Catalog> Catalog::Open(const std::filesystem::path& car, std::string* error) {
    std::unique_ptr<Catalog> catalog(new Catalog());
    catalog->file_ = Platform::MappedFile::Open(car, error);
    if (catalog->file_ == nullptr) return nullptr;
    catalog->store_ = BomStore::Open(catalog->file_->Bytes(), error);
    if (!catalog->store_) return nullptr;
    const BomStore& store = *catalog->store_;
    const std::string where = " in " + car.string();

    // CARHEADER: 436 bytes; the byte-swapped tag is refused; a smaller (older) header is filled with defaults by CoreUI,
    // whose storage version 4 and below also rewrites attribute 14 as 7 in every key: neither is taken here.
    const Bytes header = store.Block(store.Variable("CARHEADER"));
    if (header.size() != 436) return Refuse(error, "CARHEADER is not 436 bytes" + where);
    if (Little32(header, 0) == 0x52415443u) return Refuse(error, "CARHEADER is byte-swapped" + where);
    if (Little32(header, 8) <= 4) return Refuse(error, "NOT VERIFIED: a catalog of storage version 4 or below (attribute 14 to 7 rewrite)" + where);

    // KEYFORMAT: tag 'kfmt' (1801874804), version, N, N attribute ids; the block is exactly 4 N + 12 bytes. Its
    // absence means CUISystemThemeRenditionKeyFormat, which is not read.
    const Bytes format = store.Block(store.Variable("KEYFORMAT"));
    if (format.empty()) return Refuse(error, "NOT VERIFIED: a catalog without KEYFORMAT (CUISystemThemeRenditionKeyFormat)" + where);
    if (format.size() < 12 || Little32(format, 0) != 1801874804u) return Refuse(error, "KEYFORMAT has no kfmt tag" + where);
    const std::uint32_t count = Little32(format, 8);
    if (format.size() != 4ull * count + 12) return Refuse(error, "KEYFORMAT's size is not 4 N + 12" + where);
    for (std::uint32_t i = 0; i < count; ++i) catalog->keyFormat_.push_back(std::uint16_t(Little32(format, 12 + 4 * i)));
    if (store.Variable("KEYFORMATWORKAROUND") != 0) return Refuse(error, "NOT VERIFIED: KEYFORMATWORKAROUND" + where);

    // The trees by name: RENDITIONS is mandatory, the others may be absent.
    const auto tree = [&](const char* name) -> std::optional<BomTree> {
        const std::uint32_t block = store.Variable(name);
        return block == 0 ? std::nullopt : BomTree::Open(store, block, nullptr);
    };
    catalog->renditions_ = tree("RENDITIONS");
    if (!catalog->renditions_) return Refuse(error, "no RENDITIONS tree" + where);
    catalog->facets_ = tree("FACETKEYS");
    catalog->localizations_ = tree("LOCALIZATIONKEYS");
    catalog->colors_ = tree("COLORS");
    return catalog;
}

//@own: unmaps the file after the trees that view it
Catalog::~Catalog() = default;

//@re D CoreUI -[CUICommonAssetStorage _renditionKeyForName:hotSpot:]
std::optional<std::vector<Attribute>> Catalog::Facet(std::string_view name) const {
    // The key is the name's bytes without a terminator; the value is i16 hot spot x, i16 y, u16 count, count
    // (u16 attribute, u16 value) tokens.
    if (!facets_) return std::nullopt;
    const std::optional<Bytes> value = facets_->Find(Bytes(reinterpret_cast<const std::uint8_t*>(name.data()), name.size()));
    if (!value || value->size() < 6) return std::nullopt;
    const std::uint16_t count = Little16(*value, 4);
    if (value->size() < 6 + 4 * std::size_t(count)) return std::nullopt;
    std::vector<Attribute> attributes(count);
    for (std::uint16_t i = 0; i < count; ++i) attributes[i] = {Little16(*value, 6 + 4 * std::size_t(i)), Little16(*value, 8 + 4 * std::size_t(i))};
    return attributes;
}

//@re D CoreUI CUIFillCARKeyArrayForRenditionKey2
std::vector<std::uint8_t> Catalog::KeyBytes(std::span<const Attribute> attributes) const {
    // The array starts zeroed; attribute a's value goes to u16[position(a)]; attributes not in the format are dropped.
    std::vector<std::uint8_t> key(2 * keyFormat_.size(), 0);
    for (const Attribute& attribute : attributes) {
        for (std::size_t i = 0; i < keyFormat_.size(); ++i) {
            if (keyFormat_[i] != attribute.id) continue;
            key[2 * i] = std::uint8_t(attribute.value & 0xff);
            key[2 * i + 1] = std::uint8_t(attribute.value >> 8);
        }
    }
    return key;
}

//@re D CoreUI -[CUICommonAssetStorage assetForKey:]
std::optional<Bytes> Catalog::Rendition(std::span<const Attribute> attributes) const {
    const std::vector<std::uint8_t> key = KeyBytes(attributes);
    return renditions_->Find(key);
}

//@re D CoreUI -[CUICommonAssetStorage getColor:forName:]
std::optional<Color> Catalog::SystemColor(std::string_view name) const {
    // The key is 132 bytes: a zero word, then the name strlcpy'd into 128 zeroed bytes; the value must be 12 bytes, two words
    // and the colour's quad, its bytes blue, green, red and alpha (Notes\AppKit\ColorPaletteTable26B131.md, section 3.1).
    if (!colors_ || name.empty() || name.size() >= 128) return std::nullopt;
    std::uint8_t key[132] = {};
    std::memcpy(key + 4, name.data(), name.size());
    const std::optional<Bytes> value = colors_->Find(Bytes(key, sizeof key));
    if (!value || value->size() != 12) return std::nullopt;
    const auto channel = [&](std::size_t i) { return static_cast<float>((*value)[8 + i]) / 255.0f; };
    return Color{channel(2), channel(1), channel(0), channel(3)};
}

//@re D CoreUI -[CUICommonAssetStorage localizationIdentifierForName:]
std::optional<std::uint16_t> Catalog::LocalizationId(std::string_view language) const {
    // LOCALIZATIONKEYS maps a language code to a u16 id (key attribute 13).
    if (!localizations_) return std::nullopt;
    const std::optional<Bytes> value = localizations_->Find(Bytes(reinterpret_cast<const std::uint8_t*>(language.data()), language.size()));
    if (!value || value->size() < 2) return std::nullopt;
    return Little16(*value, 0);
}

//@re D CoreUI -[CUIThemeRendition _initWithCSIData:forKey:version:]
std::optional<Csi> ParseCsi(Bytes value, std::string* error) {
    // Tag 'ISTC', at least 176 bytes; layout u16 at +36, name at +40 (128), TLV length at +168, N at +172, the
    // N-entry list at +176 and one more u32; the TLV area starts at +180 + 4 N and the payload follows it.
    const auto refuse = [&](const char* why) -> std::optional<Csi> {
        if (error != nullptr) *error = why;
        return std::nullopt;
    };
    if (value.size() < 176 || Little32(value, 0) != 0x43545349u) return refuse("not a CSI block");
    const std::uint64_t tlvLength = Little32(value, 168), count = Little32(value, 172);
    const std::uint64_t tlvAt = 180 + 4 * count;
    if (tlvAt + tlvLength > value.size()) return refuse("CSI data has invalid chainsize or image count");
    Csi csi;
    csi.flags = Little32(value, 8);
    csi.width = Little32(value, 12), csi.height = Little32(value, 16);
    csi.pixelFormat = Little32(value, 24);
    csi.layout = Little16(value, 36);
    if (count > 0) csi.imageOffset = Little32(value, 176);
    const char* name = reinterpret_cast<const char*>(value.data() + 40);
    csi.name.assign(name, strnlen(name, 128));
    csi.tlvs = value.subspan(tlvAt, tlvLength);
    csi.payload = value.subspan(tlvAt + tlvLength);
    return csi;
}

//@re D CoreUI -[_CUIThemeVectorGlyphRendition _initalizeMetadataFromCSIData:version:]
std::optional<Bytes> FindTlv(Bytes tlvs, std::uint32_t tag) {
    // { u32 tag; u32 length; length bytes } from the first record while the cursor is inside the area: no table.
    for (std::size_t at = 0; at + 8 <= tlvs.size();) {
        const std::uint32_t recordTag = Little32(tlvs, at), length = Little32(tlvs, at + 4);
        if (at + 8 + std::uint64_t(length) > tlvs.size()) return std::nullopt;
        if (recordTag == tag) return tlvs.subspan(at + 8, length);
        at += 8 + std::size_t(length);
    }
    return std::nullopt;
}

//@re D CoreUI -[_CUIThemeVectorGlyphRendition rawData]
bool VectorGlyphData(const Csi& csi, std::vector<std::uint8_t>* data, std::string* error) {
    // 'DWAR', u32 flags, u32 length, then length bytes; non-zero flags run CUIUncompressDataWithLZFSE over them.
    const auto refuse = [&](std::string why) {
        if (error != nullptr) *error = std::move(why);
        return false;
    };
    const Bytes payload = csi.payload;
    if (payload.size() < 12 || std::memcmp(payload.data(), "DWAR", 4) != 0) return refuse(csi.name + "'s payload has no DWAR header");
    const std::uint32_t flags = Little32(payload, 4), length = Little32(payload, 8);
    if (12 + std::uint64_t(length) > payload.size()) return refuse(csi.name + "'s payload runs past its rendition");
    const Bytes stored = payload.subspan(12, length);
    if (flags == 0) {
        data->assign(stored.begin(), stored.end());
        return true;
    }
    // The decoded size is not stored beside the stream: grow the buffer until the decoder leaves room to spare.
    std::vector<std::uint8_t> scratch(lzfse_decode_scratch_size());
    for (std::size_t capacity = std::max<std::size_t>(4 * stored.size(), 4096); capacity <= (std::size_t(1) << 30); capacity *= 2) {
        data->resize(capacity);
        const std::size_t written = lzfse_decode_buffer(data->data(), capacity, stored.data(), stored.size(), scratch.data());
        if (written == 0) return refuse(csi.name + "'s payload does not LZFSE-decode");
        if (written < capacity) {
            data->resize(written);
            return true;
        }
    }
    return refuse(csi.name + "'s payload decodes past 1 GiB");
}

namespace {

// A link's TLV 1010: the rectangle of the target it shows and the token list that names the target.
struct Link {
    std::uint32_t x = 0, y = 0, width = 0, height = 0;
    std::vector<Attribute> target;
};

//@re D CoreUI -[_CUIInternalLinkRendition _initWithCSIHeader:version:]
std::optional<Link> ReadLink(const Csi& csi) {
    // 'KLNI', a word, x, y, width, height (u32), the target's layout (u16), the key list's length (u32, at most 88),
    // then (attribute, value) u16 pairs ended by a (0, 0) pair.
    const std::optional<Bytes> data = FindTlv(csi.tlvs, 1010);
    if (!data || data->size() < 30) return std::nullopt;
    Link link;
    link.x = Little32(*data, 8), link.y = Little32(*data, 12), link.width = Little32(*data, 16), link.height = Little32(*data, 20);
    const std::size_t length = std::min<std::size_t>(Little32(*data, 26), 0x58);
    if (30 + length > data->size()) return std::nullopt;
    for (std::size_t at = 30; at + 4 <= 30 + length; at += 4) {
        const Attribute token{Little16(*data, at), Little16(*data, at + 2)};
        if (token.id == 0) break;
        link.target.push_back(token);
    }
    return link;
}

//@re D CoreGraphics CGBitmapGetAlignedBytesPerRow
std::size_t AlignedRowBytes(std::size_t bytes) { return (bytes + 31) & ~std::size_t(31); }

//@re D CoreUI -[_CSIRenditionBlockData expandCSIBitmapData:fromSlice:makeReadOnly:]
bool ExpandBitmap(const Csi& csi, Bitmap* bitmap, std::string* error) {
    // The 'MLEC' block at the payload's start plus the list's first offset: flags (bit 0 chunked), compression, the
    // data's length or the chunk count, the data. Compression 11 is deepmap2 (CUIUncompressDeepmap2ImageData), a
    // block header and a blob per chunk; the destination's rows are CGBitmapGetAlignedBytesPerRow of the pixel row.
    const auto refuse = [&](std::string why) {
        if (error != nullptr) *error = csi.name + ": " + std::move(why);
        return false;
    };
    if (csi.pixelFormat == kPixelJPEG) {
        // 'RAWD', a word, the file's length and the file (-[_CUIRawPixelRendition]'s block), whose size the header leaves at 0.
        const Bytes data = csi.payload;
        if (data.size() < 12 || Little32(data, 0) != 0x52415744u || Little32(data, 8) > data.size() - 12) return refuse("no RAWD block");
        ByteImage picture = LoadImageTexels(data.subspan(12, Little32(data, 8)), error);
        if (picture.bgra.empty()) return false;
        bitmap->width = static_cast<std::uint32_t>(picture.width), bitmap->height = static_cast<std::uint32_t>(picture.height);
        bitmap->pixelFormat = kPixelARGB, bitmap->rowBytes = std::size_t{4} * bitmap->width, bitmap->bytes = std::move(picture.bgra);
        return true;
    }
    std::size_t pixelBytes = 0;
    if (csi.pixelFormat == kPixelARGB) pixelBytes = 4;
    else if (csi.pixelFormat == kPixelGA8) pixelBytes = 2;
    else if (csi.pixelFormat == kPixelRGBW) pixelBytes = 8;
    else return refuse("pixel format " + std::to_string(csi.pixelFormat) + " is not decoded here");
    const Bytes payload = csi.payload;
    if (std::uint64_t(csi.imageOffset) + 16 > payload.size()) return refuse("the bitmap block lies outside the rendition");
    const Bytes block = payload.subspan(csi.imageOffset);
    if (Little32(block, 0) != 0x43454C4Du) return refuse("no MLEC bitmap block");
    const std::uint32_t flags = Little32(block, 4), compression = Little32(block, 8), length = Little32(block, 12);
    if (compression != 11 && compression != 4) return refuse("compression " + std::to_string(compression) + " is not decoded here");
    bitmap->width = csi.width, bitmap->height = csi.height, bitmap->pixelFormat = csi.pixelFormat;
    bitmap->rowBytes = AlignedRowBytes(pixelBytes * csi.width);
    bitmap->bytes.assign(bitmap->rowBytes * csi.height, 0);
    if (compression == 4) {
        // lzfse: the stream read a row at a time (0x18f2127f4), a row TLV 1007's source row bytes when the rendition has it, else the
        // buffer's; each lands at the start of its destination row.
        const Bytes data = block.subspan(16);
        std::size_t source = bitmap->rowBytes;
        if (const std::optional<Bytes> rows = FindTlv(csi.tlvs, 1007); rows && rows->size() >= 4 && Little32(*rows, 0) != 0) source = Little32(*rows, 0);
        std::vector<std::uint8_t> scratch(lzfse_decode_scratch_size());
        const auto inflate = [&](Bytes stream, std::size_t row, std::size_t rows) {
            std::vector<std::uint8_t> decoded(source * rows + 1);
            const std::size_t written = lzfse_decode_buffer(decoded.data(), decoded.size(), stream.data(), stream.size(), scratch.data());
            if (written < source * rows) return refuse("the lzfse stream is short (Truncated)");
            const std::size_t copied = std::min(source, bitmap->rowBytes);
            for (std::size_t y = 0; y < rows; ++y)
                std::memcpy(bitmap->bytes.data() + (row + y) * bitmap->rowBytes, decoded.data() + y * source, copied);
            return true;
        };
        if ((flags & 1) == 0) {
            if (length > data.size()) return refuse("the bitmap's data runs past the rendition");
            return inflate(data.first(length), 0, csi.height);
        }
        std::size_t at = 0, row = 0;
        for (std::uint32_t chunk = 0; chunk < length; ++chunk) {
            if (at + 20 > data.size() || Little32(data, at) != 0x4342434Bu) return refuse("chunk " + std::to_string(chunk) + " has no KCBC header");
            const std::uint32_t rows = Little32(data, at + 12), bytes = Little32(data, at + 16);
            if (rows == 0 || row + rows > csi.height || at + 20 + std::uint64_t(bytes) > data.size()) return refuse("chunk " + std::to_string(chunk) + " does not fit");
            if (!inflate(data.subspan(at + 20, bytes), row, rows)) return false;
            row += rows, at += 20 + std::size_t(bytes);
        }
        return true;
    }
    const auto decode = [&](Bytes data, std::size_t row, std::size_t rows) {
        const auto header = Deepmap2::ReadBlockHeader(data);
        if (!header) return refuse(header.error());
        const Deepmap2::Target target{bitmap->bytes.data() + row * bitmap->rowBytes, rows, csi.width, bitmap->rowBytes};
        const auto written = Deepmap2::Decode(target, header->formatWord, data.subspan(16, std::size_t(header->compressedBytes)));
        if (!written) return refuse(written.error());
        return true;
    };
    const Bytes data = block.subspan(16);
    if ((flags & 1) == 0) {
        if (length > data.size()) return refuse("the bitmap's data runs past the rendition");
        return decode(data.first(length), 0, csi.height);
    }
    std::size_t at = 0, row = 0;
    for (std::uint32_t chunk = 0; chunk < length; ++chunk) {
        if (at + 20 > data.size() || Little32(data, at) != 0x4342434Bu) return refuse("chunk " + std::to_string(chunk) + " has no KCBC header");
        const std::uint32_t rows = Little32(data, at + 12), bytes = Little32(data, at + 16);
        if (rows == 0 || row + rows > csi.height || at + 20 + std::uint64_t(bytes) > data.size()) return refuse("chunk " + std::to_string(chunk) + " does not fit");
        if (!decode(data.subspan(at + 20, bytes), row, rows)) return false;
        row += rows, at += 20 + std::size_t(bytes);
    }
    return true;
}

} // namespace

//@re D CoreUI -[_CUIInternalLinkRendition unslicedImage]
bool Catalog::Pixels(std::span<const Attribute> attributes, Bitmap* bitmap, std::string* error) const {
    // A link asks its store for exactly its target's token list (no relaxation) and shows the rectangle (x, H - (y + h),
    // w, h) of the target's image: y counts from the bottom; link and target share the scale, so nothing is resized.
    const std::optional<Bytes> value = Rendition(attributes);
    if (!value) {
        if (error != nullptr) *error = "the catalog has no such rendition";
        return false;
    }
    const std::optional<Csi> csi = ParseCsi(*value, error);
    if (!csi) return false;
    if (csi->layout != 1003) return ExpandBitmap(*csi, bitmap, error);
    const std::optional<Link> link = ReadLink(*csi);
    if (!link) {
        if (error != nullptr) *error = csi->name + ": a link without its TLV 1010";
        return false;
    }
    const std::optional<Bytes> targetValue = Rendition(link->target);
    if (!targetValue) {
        if (error != nullptr) *error = "Unable to resolve link " + csi->name + " to parent image";
        return false;
    }
    const std::optional<Csi> target = ParseCsi(*targetValue, error);
    Bitmap atlas;
    if (!target || !ExpandBitmap(*target, &atlas, error)) return false;
    if (std::uint64_t(link->x) + link->width > atlas.width || std::uint64_t(link->y) + link->height > atlas.height) {
        if (error != nullptr) *error = csi->name + ": the link's rectangle lies outside its atlas";
        return false;
    }
    const std::size_t pixelBytes = atlas.pixelFormat == kPixelRGBW ? 8 : atlas.pixelFormat == kPixelARGB ? 4 : 2, top = atlas.height - (link->y + link->height);
    bitmap->width = link->width, bitmap->height = link->height, bitmap->pixelFormat = atlas.pixelFormat;
    bitmap->rowBytes = link->width * pixelBytes;
    bitmap->bytes.resize(bitmap->rowBytes * link->height);
    for (std::size_t r = 0; r < link->height; ++r)
        std::memcpy(bitmap->bytes.data() + r * bitmap->rowBytes, atlas.bytes.data() + (top + r) * atlas.rowBytes + link->x * pixelBytes, bitmap->rowBytes);
    return true;
}

// The formats are premultiplied as CoreUI hands them to CoreGraphics: the image provider's options say kCGImageProviderAlphaIsPremultiplied
// unless the bitmap is opaque (block 0x18f1fe54c), whatever the pixel format (ImageRenditions26B131.md, the GA8 addendum).
//@re D CoreUI newImageFromCSIDataSlice
Image BitmapImage(const Bitmap& bitmap) {
    if (bitmap.pixelFormat != kPixelARGB && bitmap.pixelFormat != kPixelGA8 && bitmap.pixelFormat != kPixelRGBW) return {};
    Image image = Image::Make(int(bitmap.width), int(bitmap.height));
    for (std::size_t y = 0; y < bitmap.height; ++y) {
        const std::uint8_t* row = bitmap.bytes.data() + y * bitmap.rowBytes;
        float* out = image.rgba.data() + 4 * y * bitmap.width;
        for (std::size_t x = 0; x < bitmap.width; ++x, out += 4) {
            if (bitmap.pixelFormat == kPixelARGB) {
                const std::uint8_t* p = row + 4 * x;
                out[0] = p[2] / 255.0f, out[1] = p[1] / 255.0f, out[2] = p[0] / 255.0f, out[3] = p[3] / 255.0f;
            } else if (bitmap.pixelFormat == kPixelRGBW) {
                for (std::size_t k = 0; k < 4; ++k) out[k] = HalfToFloat(Little16({row, bitmap.rowBytes}, 8 * x + 2 * k));
            } else {
                const float alpha = row[2 * x + 1] / 255.0f, gray = row[2 * x] / 255.0f;
                out[0] = gray, out[1] = gray, out[2] = gray, out[3] = alpha;
            }
        }
    }
    return image;
}

//@own: Glassier's process-wide cache of opened catalogs, so each file is mapped and its trees read once
const Catalog* SharedCatalog(const std::filesystem::path& car, std::string* error) {
    static std::mutex mutex;
    static std::map<std::filesystem::path, std::unique_ptr<Catalog>> opened;
    std::lock_guard lock(mutex);
    std::unique_ptr<Catalog>& slot = opened[car];
    if (!slot) slot = Catalog::Open(car, error);
    return slot.get();
}

// The direction step of the resolver (_private_resolvedRenditionKeyFromThemeRef:...): a request with a direction tries it, then the other of the pair (5 for 4, else 4),
// then 0; a request without one asks for 0 alone.
//@re D CoreUI -[CUICatalog _private_resolvedRenditionKeyFromThemeRef:withBaseKey:scaleFactor:deviceIdiom:deviceSubtype:displayGamut:layoutDirection:sizeClassHorizontal:sizeClassVertical:memoryClass:graphicsClass:graphicsFallBackOrder:deviceSubtypeFallBackOrder:localizationIdentifier:adjustRenditionKeyWithBlock:]
Image FacetImage(const Catalog& catalog, std::string_view name, std::uint16_t appearance, std::uint16_t scale, std::string* error, std::uint16_t direction) {
    std::optional<std::vector<Attribute>> attributes = catalog.Facet(name);
    if (!attributes) {
        if (error != nullptr) *error = "the catalog has no facet " + std::string(name);
        return {};
    }
    attributes->push_back({kAppearance, appearance});
    attributes->push_back({kScale, scale});
    std::vector<std::uint16_t> directions{direction};
    if (direction != 0) directions.push_back(direction == 4 ? 5 : 4), directions.push_back(0);
    attributes->push_back({kDirection, directions.front()});
    for (const std::uint16_t each : directions) {
        attributes->back().value = each;
        if (catalog.Rendition(*attributes)) break;
    }
    Bitmap bitmap;
    std::string why;
    if (!catalog.Pixels(*attributes, &bitmap, &why)) {
        if (error != nullptr) *error = std::string(name) + ": " + why;
        return {};
    }
    Image image = BitmapImage(bitmap);
    if (image.width == 0 && error != nullptr) *error = std::string(name) + ": a pixel format Glassier does not take";
    return image;
}

// TLV 1012: the count, a word, then for each layer flags (bit 0 the fixed frame), x, y, width, height, the blend mode, the opacity, the key
// list's length (at most 88 are read) and the list.
//@re D CoreUI -[_CUILayerStackRendition _initWithCSIHeader:version:]
std::vector<StackLayer> LayerStack(const Catalog& catalog, std::string_view name, std::string* error) {
    const auto refuse = [&](const char* why) {
        if (error != nullptr) *error = std::string(name) + ": " + why;
        return std::vector<StackLayer>{};
    };
    std::optional<std::vector<Attribute>> attributes = catalog.Facet(name);
    if (!attributes) return refuse("the catalog has no such facet");
    attributes->push_back({kScale, 1});
    const std::optional<Bytes> value = catalog.Rendition(*attributes);
    const std::optional<Csi> csi = value ? ParseCsi(*value, error) : std::nullopt;
    if (!csi || csi->layout != 1002) return refuse("not a stack of layers");
    const std::optional<Bytes> data = FindTlv(csi->tlvs, 1012);
    if (!data || data->size() < 8) return refuse("a stack without its layers");
    std::vector<StackLayer> layers(Little32(*data, 0) <= data->size() / 32 ? Little32(*data, 0) : 0);
    std::size_t at = 8;
    for (StackLayer& layer : layers) {
        if (at + 32 > data->size()) return refuse("a layer past the stack's end");
        const auto word = [&](std::size_t i) { return Little32(*data, at + 4 * i); };
        const std::size_t length = word(7);
        if (at + 32 + length > data->size()) return refuse("a layer's key past the stack's end");
        layer.fixedFrame = (word(0) & 1) != 0;
        layer.frame = {double(std::int32_t(word(1))), double(std::int32_t(word(2))), double(word(3)), double(word(4))};
        layer.blendMode = word(5), layer.opacity = std::bit_cast<float>(word(6));
        for (std::size_t k = 0; k + 4 <= std::min<std::size_t>(length, 88); k += 4) {
            const Attribute token{Little16(*data, at + 32 + k), Little16(*data, at + 34 + k)};
            if (token.id == 0) break;
            layer.key.push_back(token);
        }
        at += 32 + length;
    }
    return layers;
}

//@own: the renditions of the TV's idiom and of none, sRGB before the wide gamut, at the scale asked for (the resolver's order over the whole key was not read)
Image StackLayerImage(const Catalog& catalog, const StackLayer& layer, std::uint16_t scale, std::string* error) {
    constexpr std::uint16_t kTelevision = 3;
    for (const std::uint16_t gamut : {std::uint16_t(0), std::uint16_t(1)})
        for (const std::uint16_t idiom : {kTelevision, std::uint16_t(0)}) {
            std::vector<Attribute> key = layer.key;
            key.push_back({kScale, scale}), key.push_back({kIdiom, idiom}), key.push_back({kDisplayGamut, gamut});
            if (!catalog.Rendition(key)) continue;
            Bitmap bitmap;
            return catalog.Pixels(key, &bitmap, error) ? BitmapImage(bitmap) : Image{};
        }
    if (error != nullptr) *error = "a stack's layer has no picture at scale " + std::to_string(scale);
    return {};
}

} // namespace Glassier::Asset
