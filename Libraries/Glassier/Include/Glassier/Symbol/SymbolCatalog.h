#pragma once

#include <Glassier/Symbol/Outline.h>

#include <filesystem>
#include <span>
#include <map>
#include <memory>
#include <string>
#include <string_view>

namespace Glassier::Asset {
class Catalog;
}

// Symbols read from Apple's catalogs at run time: a name's three vector masters (ultralight, regular, black at glyph
// size 1) decoded from the catalog when asked for. Notes\CoreUI\AssetCatalog26B131.md, sections 3 to 7.
namespace Glassier::Symbol {

// The layout direction a symbol is asked for in.
enum class LayoutDirection { LeftToRight, RightToLeft };

class SymbolCatalog {
public:
    // A catalog (Assets.car) and, when `aliases` names a file, the name_aliases.strings of its bundle (CoreUI reads
    // aliases only for a catalog opened by bundle). Nothing (and *error set) when the catalog cannot be opened.
    static std::unique_ptr<SymbolCatalog> Open(const std::filesystem::path& car, const std::filesystem::path& aliases, std::string* error);
    ~SymbolCatalog();

    // Whether the name is a facet of the catalog or one of its aliases (-[CUICatalog containsLookupForName:]).
    bool Contains(std::string_view name) const;
    // The name's masters at appearance 0 and the base localization, in `direction`; the facet first, then its alias.
    // False with *error when the catalog has neither or a master cannot be read.
    bool Load(std::string_view name, SymbolOutline* outline, std::string* error, LayoutDirection direction = LayoutDirection::LeftToRight) const;

private:
    SymbolCatalog() = default;
    std::unique_ptr<Asset::Catalog> catalog_;
    std::map<std::string, std::string, std::less<>> aliases_;
};

// The system's symbols: CoreGlyphs.bundle, then CoreGlyphsPrivate.bundle, under an assets root.
class SystemSymbols {
public:
    static std::unique_ptr<SystemSymbols> Open(const std::filesystem::path& assetsRoot, std::string* error);

    // The public catalog when it has the name, else the private one (AppKit's catalogWithSystemSymbolName with private
    // symbols allowed).
    bool Load(std::string_view name, SymbolOutline* outline, std::string* error, LayoutDirection direction = LayoutDirection::LeftToRight) const;

private:
    std::unique_ptr<SymbolCatalog> public_, private_;
};

// The catalog a symbol is asked from: the system's (CoreGlyphs, then CoreGlyphsPrivate) or DesignLibrary's own
// (its pop-up buttons' chevron.popup and chevron.pulldown), or iOS's SystemStatusUI's (wifi.statusbar.combined).
enum class SymbolBundle { System, DesignLibrary, SystemStatusUI };

// A symbol from the catalogs under an assets root. Each catalog is opened on first use and kept for the process, as
// AppKit keeps its CoreGlyphs catalog; safe to call from any thread. False with *error when the catalog cannot be
// opened or the symbol cannot be read.
bool LoadSymbol(const std::filesystem::path& assetsRoot, std::string_view name, SymbolOutline* outline, std::string* error,
                SymbolBundle bundle = SymbolBundle::System, LayoutDirection direction = LayoutDirection::LeftToRight);

// A program's own catalog of symbols (Assets.car), whose names are asked for as the system's are and are found before them. Kept for the process. False with
// *error when it cannot be opened.
bool AddProgramSymbols(const std::filesystem::path& car, std::string* error);

// The vector glyph metrics of a master: TLV 1018 of its rendition, as stored. False when the record is short.
bool ReadMetrics(std::span<const std::uint8_t> tlv, MasterMetrics* metrics);

} // namespace Glassier::Symbol
