#pragma once

#include <Glassier/Asset/Bom.h>
#include <Glassier/Types.h>

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Glassier::Platform {
class MappedFile;
}

// An asset catalog (Assets.car) opened as CoreUI opens it: the file mapped, the header, the key format and the trees
// by name read at open, every facet and rendition looked up when asked for and never enumerated.
// Notes\CoreUI\AssetCatalog26B131.md, sections 1 to 3 and 6.
namespace Glassier::Asset {

// A key attribute (CUIThemeAttributeNameToString's ids) and its value.
struct Attribute {
    std::uint16_t id = 0;
    std::uint16_t value = 0;
};

// Key attribute ids this library sets.
enum AttributeId : std::uint16_t {
    kElement = 1,
    kPart = 2,
    kSize = 3,
    kDirection = 4,
    kValue = 6,
    kAppearance = 7,
    kDimension1 = 8,
    kScale = 12,
    kLocalization = 13,
    kPresentationState = 14,
    kIdiom = 15,
    kIdentifier = 17,
    kDisplayGamut = 24,
    kDeploymentTarget = 25,
    kGlyphWeight = 26,
    kGlyphSize = 27,
};

// The parts of a rendition's CSI block a reader needs.
struct Csi {
    std::uint32_t flags = 0;    // bit 0x40: the rendition may be mirrored (isFlippable)
    std::uint32_t width = 0, height = 0;
    std::uint32_t pixelFormat = 0;  // the four characters as a little-endian number: 'ARGB', 'GA8 ', 'RGBW', 'HEIF'
    std::uint16_t layout = 0;   // 1022 a binary vector glyph (BVG), 1017 a vector glyph (SVG), 1003 a link, 1004 a packed atlas
    std::uint32_t imageOffset = 0;  // the bitmap block's offset from the payload's start (the list's first entry)
    std::string name;           // "globe.svg"
    Bytes tlvs;                 // the TLV area
    Bytes payload;              // what follows the TLVs
};

// The CSI of a rendition's value; nothing (and *error set) when it is not one.
std::optional<Csi> ParseCsi(Bytes value, std::string* error);
// The first TLV record with `tag` in a TLV area (its bytes after the tag and length); nothing when there is none.
std::optional<Bytes> FindTlv(Bytes tlvs, std::uint32_t tag);
// A vector glyph's document: the payload's 'DWAR' header (flags, length) and its bytes, LZFSE-decoded when the flags
// say so. False (and *error set) when the header is not there or the data does not decode.
bool VectorGlyphData(const Csi& csi, std::vector<std::uint8_t>* data, std::string* error);

// Pixel formats (CSI +24) of the bitmaps this reader decodes.
enum PixelFormat : std::uint32_t {
    kPixelARGB = 0x41524742u,   // 4 bytes: B, G, R, A in memory, colour premultiplied by alpha
    kPixelJPEG = 0x4A504547u,   // a JPEG file, decoded to the first of these
    kPixelGA8 = 0x47413820u,    // 2 bytes: gray, alpha, premultiplied as CoreGraphics is told
    kPixelRGBW = 0x52474257u,   // 8 bytes: R, G, B, A as half floats, premultiplied, in extended sRGB (under 0 and over 1 past its gamut)
};

// A rendition's decoded pixels as CoreUI holds them: `height` rows `rowBytes` apart, in the CSI's pixel format.
struct Bitmap {
    std::uint32_t width = 0, height = 0;
    std::uint32_t pixelFormat = 0;
    std::size_t rowBytes = 0;
    std::vector<std::uint8_t> bytes;
};

// A bitmap as Glassier's float picture (premultiplied RGBA, 0 to 1); empty for a pixel format it does not take.
Image BitmapImage(const Bitmap& bitmap);

class Catalog {
public:
    // Nothing (and *error set) when the file cannot be mapped or is not a catalog this reader takes.
    static std::unique_ptr<Catalog> Open(const std::filesystem::path& car, std::string* error);
    ~Catalog();

    // The facet's attributes (FACETKEYS); nothing when the catalog has no facet of that name.
    std::optional<std::vector<Attribute>> Facet(std::string_view name) const;
    // The value (a CSI block) of the rendition whose key holds `attributes`; attributes outside the key format are
    // dropped and the others are 0. Nothing when the catalog has no such rendition.
    std::optional<Bytes> Rendition(std::span<const Attribute> attributes) const;
    // The pixels of the rendition whose key holds `attributes`: a link (layout 1003) resolved to its atlas and cropped, a
    // bitmap decoded. False (and *error set) when there is none or its compression or pixel format is not one read.
    bool Pixels(std::span<const Attribute> attributes, Bitmap* bitmap, std::string* error) const;
    // The 2 N key bytes of `attributes` in the key format's order (little-endian u16).
    std::vector<std::uint8_t> KeyBytes(std::span<const Attribute> attributes) const;
    // The id of a language in LOCALIZATIONKEYS (`ar`, `he`); nothing when the catalog does not localize to it.
    std::optional<std::uint16_t> LocalizationId(std::string_view language) const;
    // The colour `name` of the COLORS tree (a catalog's named colours: labelColor, systemRedColor), straight sRGB; nothing when the
    // catalog has none of that name.
    std::optional<Color> SystemColor(std::string_view name) const;

    const std::vector<std::uint16_t>& KeyFormat() const { return keyFormat_; }

private:
    Catalog() = default;
    std::unique_ptr<Platform::MappedFile> file_;
    std::optional<BomStore> store_;
    std::optional<BomTree> renditions_, facets_, localizations_, colors_;
    std::vector<std::uint16_t> keyFormat_;
};

// The catalog at `car`, opened once for the process and kept for it; null (and *error set) when it cannot be opened.
const Catalog* SharedCatalog(const std::filesystem::path& car, std::string* error);

// The picture of facet `name` at `appearance` (0 light, 1 dark) and `scale` (1 or 2), the other key attributes 0 (sRGB); a
// `direction` (4 or 5) as the resolver relaxes it: that one, the other, then 0. An empty Image (and *error set) when the catalog
// has none.
Image FacetImage(const Catalog& catalog, std::string_view name, std::uint16_t appearance, std::uint16_t scale, std::string* error,
                 std::uint16_t direction = 0);

// A layer of a stack of images (an Apple TV app's icon): where it lies in the stack's canvas, in points, and the key of its picture.
struct StackLayer {
    Rect frame;
    float opacity = 1.0f;
    std::uint32_t blendMode = 0;   // a CGBlendMode
    bool fixedFrame = false;       // it keeps its size where the others lean and grow with the focus
    std::vector<Attribute> key;
};
// The layers of facet `name` (layout 1002), back to front; none (and *error set) when it is not a stack.
std::vector<StackLayer> LayerStack(const Catalog& catalog, std::string_view name, std::string* error);
// A layer's picture at `scale` for Apple TV, the wide gamut's when there is none in sRGB. An empty Image (and *error set) without either.
Image StackLayerImage(const Catalog& catalog, const StackLayer& layer, std::uint16_t scale, std::string* error);

} // namespace Glassier::Asset
