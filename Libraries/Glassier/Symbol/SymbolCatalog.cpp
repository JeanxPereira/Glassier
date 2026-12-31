#include <Glassier/Symbol/SymbolCatalog.h>

#include <Glassier/Asset/Catalog.h>
#include <Glassier/Asset/Locations.h>
#include <Glassier/Asset/PropertyList.h>
#include <Glassier/Platform/MappedFile.h>
#include "Symbol/Bvg.h"
#include "Symbol/Svg.h"

#include <cstring>
#include <mutex>
#include <utility>

namespace Glassier::Symbol {

namespace {

//@own: a little-endian u32 of a CSI record
std::uint32_t Word(std::span<const std::uint8_t> bytes, std::size_t at) {
    return std::uint32_t(bytes[at]) | std::uint32_t(bytes[at + 1]) << 8 | std::uint32_t(bytes[at + 2]) << 16 | std::uint32_t(bytes[at + 3]) << 24;
}

//@own: a little-endian float of a CSI record
float FloatWord(std::span<const std::uint8_t> bytes, std::size_t at) {
    const std::uint32_t word = Word(bytes, at);
    float value;
    std::memcpy(&value, &word, sizeof value);
    return value;
}

//@own: false, with `why` in *error
bool Fail(std::string* error, std::string why) {
    if (error != nullptr) *error = std::move(why);
    return false;
}

} // namespace

//@re D CoreUI -[_CUIThemeVectorGlyphRendition _initalizeMetadataFromCSIData:version:]
bool ReadMetrics(std::span<const std::uint8_t> tlv, MasterMetrics* metrics) {
    // flags, standardPointSize, baseline, capline, templateVersion, four insets (left, bottom, right, top), the
    // vectorSize count and its (index, size) pairs.
    if (tlv.size() < 40) return false;
    metrics->flags = Word(tlv, 0);
    metrics->standardPointSize = Word(tlv, 4);
    metrics->baseline = FloatWord(tlv, 8);
    metrics->capline = FloatWord(tlv, 12);
    metrics->templateVersion = FloatWord(tlv, 16);
    metrics->insetLeft = FloatWord(tlv, 20);
    metrics->insetBottom = FloatWord(tlv, 24);
    metrics->insetRight = FloatWord(tlv, 28);
    metrics->insetTop = FloatWord(tlv, 32);
    const std::uint32_t count = Word(tlv, 36);
    if (tlv.size() < 40 + std::size_t(count) * 8) return false;
    metrics->vectorSizes.clear();
    for (std::uint32_t i = 0; i < count; ++i) metrics->vectorSizes.emplace_back(Word(tlv, 40 + i * 8), Word(tlv, 44 + i * 8));
    return true;
}

//@own: the catalog mapped and its bundle's aliases read once
std::unique_ptr<SymbolCatalog> SymbolCatalog::Open(const std::filesystem::path& car, const std::filesystem::path& aliases, std::string* error) {
    std::unique_ptr<SymbolCatalog> symbols(new SymbolCatalog());
    symbols->catalog_ = Asset::Catalog::Open(car, error);
    if (symbols->catalog_ == nullptr) return nullptr;
    if (!aliases.empty()) {
        // -[CUIStructuredThemeStore aliasForName:]: name_aliases.strings, a flat string-to-string binary plist.
        const std::unique_ptr<Platform::MappedFile> file = Platform::MappedFile::Open(aliases, error);
        if (file == nullptr) return nullptr;
        const Asset::PropertyList list(file->Bytes());
        std::map<std::string, std::string> table;
        if (!list.Valid() || !Asset::StringDictionary(list, list.Top(), &table, error)) {
            if (error != nullptr) *error = "not a string dictionary: " + aliases.string();
            return nullptr;
        }
        symbols->aliases_.insert(table.begin(), table.end());
    }
    return symbols;
}

//@own: the catalog outlives the trees that view it
SymbolCatalog::~SymbolCatalog() = default;

//@re D CoreUI -[CUICatalog containsLookupForName:]
bool SymbolCatalog::Contains(std::string_view name) const { return catalog_->Facet(name).has_value() || aliases_.contains(name); }

//@re D CoreUI -[CUICatalog namedVectorGlyphWithName:scaleFactor:deviceIdiom:layoutDirection:glyphContinuousSize:glyphContinuousWeight:glyphPointSize:appearanceName:locale:]
bool SymbolCatalog::Load(std::string_view name, SymbolOutline* outline, std::string* error, LayoutDirection direction) const {
    // _baseVectorGlyphForName: the facet; when there is none, the alias replaces the name once (no chain).
    std::optional<std::vector<Asset::Attribute>> facet = catalog_->Facet(name);
    if (!facet) {
        const auto alias = aliases_.find(name);
        if (alias != aliases_.end()) facet = catalog_->Facet(alias->second);
    }
    if (!facet) return Fail(error, "no symbol named " + std::string(name));

    // The base key: the facet's tokens with element 85 and part 59 (the vector glyph); then each interpolation source
    // at glyph size 1 and weight 1, 4, 9 (containsVectorGlyphInterpolationSources), scale 1, appearance 0, localization 0.
    // The direction asked is 5 left to right, 4 right to left (SwiftUI's and AppKit's callers); the resolver relaxes it
    // to the other one, then to 0 (Notes\CoreUI\GlyphDirection26B131.md).
    std::vector<Asset::Attribute> key;
    for (const Asset::Attribute& token : *facet) {
        if (token.id == Asset::kElement || token.id == Asset::kPart) continue;
        key.push_back(token);
    }
    key.push_back({Asset::kElement, 85});
    key.push_back({Asset::kPart, 59});
    key.push_back({Asset::kScale, 1});
    key.push_back({Asset::kGlyphSize, 1});
    key.push_back({Asset::kDirection, 0});
    key.push_back({Asset::kGlyphWeight, 0});
    const std::uint16_t asked = direction == LayoutDirection::RightToLeft ? 4 : 5;

    outline->name = std::string(name);
    outline->masters.clear();
    outline->mirrored = false;
    for (const int weight : {1, 4, 9}) {
        key.back().value = std::uint16_t(weight);
        std::optional<Asset::Bytes> value;
        std::uint16_t found = 0;
        for (const std::uint16_t candidate : {asked, std::uint16_t(asked == 4 ? 5 : 4), std::uint16_t(0)}) {
            key[key.size() - 2].value = candidate;
            value = catalog_->Rendition(key);
            // A catalog built for one release alone keys its symbols by that deployment target (SystemStatusUI's: 5).
            if (!value) {
                std::vector<Asset::Attribute> dated = key;
                dated.push_back({Asset::kDeploymentTarget, 5});
                value = catalog_->Rendition(dated);
            }
            if (value) {
                found = candidate;
                break;
            }
        }
        if (!value) return Fail(error, "NOT VERIFIED: " + std::string(name) + " has no weight " + std::to_string(weight) + " master at appearance 0");
        const std::optional<Asset::Csi> csi = Asset::ParseCsi(*value, error);
        if (!csi) return false;
        if (csi->layout != 1022 && csi->layout != 1017)
            return Fail(error, std::string(name) + "'s master is not a vector glyph (layout " + std::to_string(csi->layout) + ")");
        // NS_needsHorizontalFlipForRequestedLayoutDirection: a glyph of direction 0 or of the one asked is drawn as it
        // is; another, when the rendition is flippable, is mirrored.
        if (weight == 4) outline->mirrored = found != 0 && found != asked && (csi->flags & 0x40) != 0;

        OutlineMaster master;
        master.glyphWeight = weight;
        const std::optional<Asset::Bytes> metrics = Asset::FindTlv(csi->tlvs, 1018);
        if (!metrics || !ReadMetrics(*metrics, &master.metrics)) return Fail(error, std::string(name) + " has no readable vector glyph metrics (TLV 1018)");
        std::vector<std::uint8_t> document;
        if (!Asset::VectorGlyphData(*csi, &document, error)) return false;
        // isBinarySpec: 1022 holds a BVG (CUICreateVectorGlyphSVGDocumentFromData), 1017 an SVG text (CGSVGDocumentCreateFromData).
        std::string reason;
        const bool decoded = csi->layout == 1022 ? Bvg::DecodeMaster(document, &master, &reason)
                                                 : Svg::DecodeMaster(std::string(document.begin(), document.end()), &master, &reason);
        if (!decoded) return Fail(error, std::string(name) + " weight " + std::to_string(weight) + " does not decode: " + reason);
        outline->masters.push_back(std::move(master));
    }
    return true;
}

//@re D AppKit __NSImageGetCoreGlyphsCatalog_block_invoke
std::unique_ptr<SystemSymbols> SystemSymbols::Open(const std::filesystem::path& assetsRoot, std::string* error) {
    // Each catalog through its bundle, so each reads its own name_aliases.strings.
    std::unique_ptr<SystemSymbols> symbols(new SystemSymbols());
    const auto open = [&](const std::filesystem::path& bundle) {
        const std::filesystem::path resources = bundle / "Contents/Resources";
        return SymbolCatalog::Open(resources / "Assets.car", resources / "name_aliases.strings", error);
    };
    symbols->public_ = open(Asset::CoreGlyphsBundle(assetsRoot));
    if (symbols->public_ == nullptr) return nullptr;
    symbols->private_ = open(Asset::CoreGlyphsPrivateBundle(assetsRoot));
    if (symbols->private_ == nullptr) return nullptr;
    return symbols;
}

//@re D AppKit catalogWithSystemSymbolName
bool SystemSymbols::Load(std::string_view name, SymbolOutline* outline, std::string* error, LayoutDirection direction) const {
    // containsLookupForName: on the public catalog first; only when it says no, the private one.
    const SymbolCatalog& catalog = public_->Contains(name) || !private_->Contains(name) ? *public_ : *private_;
    return catalog.Load(name, outline, error, direction);
}

namespace {

// The catalogs opened so far, by assets root and bundle; a failed open is not kept.
struct OpenedCatalogs {
    std::mutex mutex;
    std::map<std::filesystem::path, std::unique_ptr<SystemSymbols>> system;
    std::map<std::filesystem::path, std::unique_ptr<SymbolCatalog>> designLibrary, systemStatus;
    std::vector<std::unique_ptr<SymbolCatalog>> program;   // AddProgramSymbols's
};

//@own: the process's table of opened catalogs, built on first use
OpenedCatalogs& Opened() {
    static OpenedCatalogs opened;
    return opened;
}

} // namespace

//@own: a catalog of the program's, beside those of the system
bool AddProgramSymbols(const std::filesystem::path& car, std::string* error) {
    std::unique_ptr<SymbolCatalog> catalog = SymbolCatalog::Open(car, {}, error);
    if (!catalog) return false;
    OpenedCatalogs& opened = Opened();
    const std::lock_guard lock(opened.mutex);
    opened.program.push_back(std::move(catalog));
    return true;
}

//@own: each catalog under the root opened once and kept for the process (see SymbolCatalog.h); lookups only read the mapped file
bool LoadSymbol(const std::filesystem::path& assetsRoot, std::string_view name, SymbolOutline* outline, std::string* error,
                SymbolBundle bundle, LayoutDirection direction) {
    OpenedCatalogs& opened = Opened();
    if (bundle == SymbolBundle::System) {
        const SystemSymbols* symbols = nullptr;
        {
            const std::lock_guard lock(opened.mutex);
            for (const std::unique_ptr<SymbolCatalog>& own : opened.program)
                if (own->Contains(name)) return own->Load(name, outline, error, direction);
            std::unique_ptr<SystemSymbols>& slot = opened.system[assetsRoot];
            if (!slot) slot = SystemSymbols::Open(assetsRoot, error);
            symbols = slot.get();
        }
        return symbols != nullptr && symbols->Load(name, outline, error, direction);
    }
    // DesignLibrary's ImageResource(name:bundle:) over its own framework's catalog (sub_195F8EA68, sub_195F8EB18);
    // how SwiftUI turns the resource into the catalog's lookup is unread past the facet and its masters.
    const SymbolCatalog* catalog = nullptr;
    {
        const std::lock_guard lock(opened.mutex);
        const bool design = bundle == SymbolBundle::DesignLibrary;
        std::unique_ptr<SymbolCatalog>& slot = (design ? opened.designLibrary : opened.systemStatus)[assetsRoot];
        // The status bar's is asked of Apple's server by what draws the status bar, not by every program that draws a symbol.
        if (!slot) slot = SymbolCatalog::Open(design ? Asset::DesignLibraryCatalog(assetsRoot) : assetsRoot / "iOS/System/Library/PrivateFrameworks/SystemStatusUI.framework/Assets.car", {}, error);
        catalog = slot.get();
    }
    return catalog != nullptr && catalog->Load(name, outline, error, direction);
}

} // namespace Glassier::Symbol
