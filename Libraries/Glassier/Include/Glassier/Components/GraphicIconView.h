#pragma once

#include <Glassier/Icon/GraphicIcon.h>
#include <Glassier/Render/Layer.h>
#include <Glassier/Runtime/View.h>
#include <Glassier/Symbol/Glyph.h>

#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// IconServices' graphic icon (a symbol on an enclosure of a colour) as a view, and the layers that draw the ones of a draw list.
namespace Glassier::Components {

inline constexpr const char* GraphicIconKind = "GraphicIcon";

struct GraphicIconDrawing {
    std::string symbol;
    Color enclosure;
};
// The icon at `side` points.
Runtime::Element GraphicIcon(std::string symbol, const Color& enclosure, double side);

class GraphicIconLayers {
public:
    // An icon at its place, its layer kept by its node; throws when the icon kernel fails.
    Render::Layer* Show(Render::Context& context, const std::filesystem::path& symbols, const Runtime::DrawItem& item, Point origin, double scale);
    // The icons not shown since the last call go.
    void Reclaim() { std::erase_if(icons_, [](auto& one) { return !std::exchange(one.second.shown, false); }); }
    void Release() { icons_.clear(); }

private:
    const Symbol::MixedGlyph* Glyph(const std::filesystem::path& symbols, const std::string& name, bool rightToLeft);
    struct Kept {
        std::unique_ptr<Icon::GraphicIconLayer> layer;
        bool shown = false;
    };
    std::map<std::uint64_t, Kept> icons_;
    std::map<std::pair<std::string, bool>, std::unique_ptr<Symbol::MixedGlyph>> glyphs_;   // by its name and whether it is the right-to-left one, mixed once, null for one that cannot be read
};

} // namespace Glassier::Components
