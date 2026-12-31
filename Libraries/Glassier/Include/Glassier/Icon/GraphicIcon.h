#pragma once

// A graphic icon (ISGraphicIconConfiguration: an enclosure colour and a symbol) as one layer whose contents the IconRender kernel
// draws, again only when its size, scale or colours change.

#include <Glassier/Icon/IconRendering.h>
#include <Glassier/Render/Layer.h>

#include <memory>
#include <optional>
#include <string>

namespace Glassier::Render {
class Contents;
class Context;
} // namespace Glassier::Render

namespace Glassier::Icon {

struct GraphicIcon {
    Color enclosure;
    // Mixed at continuous size 1.0 (the size-adjusted copy's). A layer takes the glyph at one address as one glyph: a glyph changed in
    // place is drawn again after Release.
    const Symbol::MixedGlyph* symbol = nullptr;
    Color symbolColor{1, 1, 1, 1};
};

class GraphicIconLayer {
public:
    GraphicIconLayer();
    ~GraphicIconLayer();

    // The icon at `side` points framed at `frame` (its square centred there). False with *error when the kernel fails.
    bool Update(Render::Context& context, const GraphicIcon& icon, Rect frame, double side, double scale, std::string* error);
    Render::Layer& Root() { return layer_; }
    void Release();

private:
    Render::Layer layer_;
    std::unique_ptr<Render::Contents> contents_;
    std::vector<float> drawn_;
    // What the last Update drew from: the colours, the side, the scale and the glyph's address.
    struct Key {
        float enclosure[4], symbolColor[4];
        double side, scale;
        const Symbol::MixedGlyph* symbol;
        bool operator==(const Key&) const = default;
    };
    std::optional<Key> key_;
};

} // namespace Glassier::Icon
