#pragma once

// A layer's filters (Glassier-Evidence Notes/QuartzCore/FilterNodes26B131.md): CA::Render::Filter as the commit carries
// it, and CA::OGL::Filter, the record prepare_filters makes of each one that draws. One record is one FilterNode; runs
// of colour matrices are one record; a diagonal colour matrix or a multiplyColor at the head of the list is folded into
// the layer's colour and makes none.

#include <Glassier/Material/KeyValueArray.h>
#include <Glassier/Material/Transform.h>
#include <Glassier/Render/DrawRecords.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace Glassier::Render {

// CA::Render::Filter.
struct LayerFields;

struct Filter {
    // The type atoms (AtomTable.md) this build knows.
    enum Type : std::uint16_t {
        kAlphaThreshold = 31,
        kColorAdd = 104,
        kColorBrightness = 106,
        kColorContrast = 108,
        kColorHueRotate = 111,
        kColorInvert = 112,
        kColorMatrix = 115,
        kColorMonochrome = 116,
        kColorSaturate = 119,
        kColorSubtract = 122,
        kGaussianBlur = 292,
        kGlassBackground = 295,
        kGlassForeground = 296,
        kLuminanceToAlpha = 530,
        kMultiplyColor = 560,
        kVariableBlur = 775,
        kVibrantColorMatrix = 779,
        kDestIn = 189,   // kCAFilterDestIn, a compositing filter (the blend mode RB's mode 22 gives)
        kDestOut = 191,  // kCAFilterDestOut, a compositing filter: blend 9 (DestOutCompositing26B131.md)
        kBackdropAwareVibrantColorMatrix = 61,   // a compositing filter: blend 42 (TintGroup26B131.md R4)
        kPlusD = 597,                            // plusDarker, a compositing filter: blend 26 (TintGroup26B131.md R4)
        kPlusL = 599,                            // plusLighter: blend 61, 12 under a node with extended range below (pass 17)
        kPlusLIgnoreAlpha = 600,                 // blend 22 while Renderer+238 is 1, its default; 12 inside a mask node
        kDarkenBlendMode = 182,                  // compositing filters: blends 30 and 31 (MaterialFilters26B131.md 4)
        kLightenBlendMode = 508,
        kClearIconBlendMode = 180,               // blends 53 and 16 (DockIconStyles26B131.md 5): what the Dock lays its clear and tinted dark icons with
        kScreenBlendMode = 660,
        // The other blend modes of prepare_compositing_filter (0x18deb7314), each a function of the fragment's.
        kColorBurnBlendMode = 107,
        kColorDodgeBlendMode = 109,
        kColorBlendMode = 105,
        kDestOver = 193,
        kDifferenceBlendMode = 194,
        kExclusionBlendMode = 247,
        kHardLightBlendMode = 305,
        kHueBlendMode = 320,
        kLuminosityBlendMode = 531,
        kMultiplyBlendMode = 559,
        kOverlayBlendMode = 583,
        kSaturationBlendMode = 655,
        kSoftLightBlendMode = 694,
        kSourceAtop = 697,
    };
    // Whether a compositing filter's type is a blend mode whose predicates and blend are read here.
    static bool IsBlendMode(std::uint32_t type);
    // +12, the object word: 0x100 enabled (a new CAFilter's _flags is 1), 0x200 cachesInputImage, 0x40000 an identity.
    // 0x80000: an input inputSourceSublayerName (atom 462) with a value.
    static constexpr std::uint32_t kEnabled = 0x100, kCachesInput = 0x200, kIdentity = 0x40000, kSourceSublayer = 0x80000;

    std::uint16_t type = 0;                   // +40
    std::uint32_t flags = 0x12 | kEnabled;    // +12
    std::uint32_t cacheId = 0;                // +16
    Material::Filter::KeyValueArray values;   // +56
    std::string sourceSublayerName;           // the value of key 462, a Render::String (empty: none)

    // The input 462 set, and the object word's 0x80000 with it when the name is not empty.
    void SetSourceSublayerName(std::string name);

    static std::shared_ptr<Filter> Make(std::uint16_t type);
};

using FilterList = std::vector<std::shared_ptr<const Filter>>;

// CA::OGL::Filter (64 bytes).
struct FilterRecord {
    const Filter* filter = nullptr;   // +16: the render filter drawn, or none for a matrix record
    std::uint32_t cacheId = 0;        // +40
    bool hasMatrix = false;           // +48 not null
    float matrix[20] {};              // +48: row-major 4 x 5
    bool unpremultiplied = false;     // +56
    bool extra = false;               // +57: add_primitive_filter's a5
};

// What prepare_filters leaves: the records in the list's order, the source requirement, and the folds into the layer.
struct PreparedFilters {
    std::vector<FilterRecord> records;
    int requirement = 0;
    std::uint64_t colour = 0x3C003C003C003C00ull;   // the top node's colour after the folds
    bool translucentFold = false;                   // a fold whose alpha is not 1: L flags |= 4, L+40 |= 1
};

// prepare_filters over `filters` with the top node's colour `colour`; `background` for backgroundFilters.
PreparedFilters PrepareFilters(std::span<const std::shared_ptr<const Filter>> filters, std::uint64_t colour, bool background);
// can_filter_in_place.
bool CanFilterInPlace(const FilterRecord& record);
// test_source_requirement: whether `transform` to the target is within what `requirement` allows.
bool TestSourceRequirement(int requirement, const Material::Filter::Transform& transform);

// filter_flags: bit 0 the source's ROI grows by a pixel, bit 1 and bit 2 marks on the source and the node, bit 5 mip levels,
// 0x40 an opaque identity.
std::uint32_t FilterFlags(const FilterRecord& record);
// The radius a gaussianBlur blurs by in the layer's space: max(inputRadius, get_glass_filter_fill_radius).
double BlurRadius(const Filter& filter);
// The same filter's reach on each side: the radius times the subclass's dirty_scale_factor (2.8, a variableBlur's 5.6).
double BlurReach(const Filter& filter);
// GaussianBlurFilter::get_bounds: the layer's rectangle a blur with one of the edge keys is cut to; none for a soft one.
std::optional<Material::Filter::Rect> BlurBounds(const Filter& filter, const LayerFields& layer);
// Whether the record's subclass maps domains and regions (identity_DOD and identity_ROI 0): the blurs and the glass filters.
bool FilterMapsRegions(const FilterRecord& record);
// A subclass's DOD and ROI on a rectangle in the layer's space (`layer` the filter's layer): a blur grows it by the
// radius times dirty_scale_factor, the glass filters by their keys (GlassRegions.cpp).
Material::Filter::Rect FilterDod(const FilterRecord& record, const LayerFields& layer, Material::Filter::Rect rect);
Material::Filter::Rect FilterRoi(const FilterRecord& record, const LayerFields& layer, Material::Filter::Rect rect);

// The glass filters' regions (FieldRegion26B131.md, the glass filters' regions), in the layer's space.
Material::Filter::Rect GlassBackgroundDod(const Filter& filter, const LayerFields& layer, Material::Filter::Rect rect);
Material::Filter::Rect GlassBackgroundRoi(const Filter& filter, Material::Filter::Rect rect);
Material::Filter::Rect GlassForegroundDod(const Filter& filter, Material::Filter::Rect rect);
// filter_source_roi: the rectangle the source sublayer must be drawn over for a clip `bounds` of the glass.
Bounds GlassBackgroundSourceRoi(const Filter& filter, const Bounds& bounds);
// BackdropLayer::get_backdrop_bounds: backdropRect, or the layer's bounds, outset by marginWidth.
Material::Filter::Rect BackdropBounds(const LayerFields& layer);

} // namespace Glassier::Render
