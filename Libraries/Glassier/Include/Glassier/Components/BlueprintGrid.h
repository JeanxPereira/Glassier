#pragma once

#include <Glassier/Render/Contents.h>
#include <Glassier/Render/Layer.h>
#include <Glassier/Types.h>

#include <deque>
#include <memory>
#include <string>

// A blueprint backdrop for testing components over: Glassier's own, with no Apple counterpart. A paper colour ruled by thin lines every
// `spacing` points and stronger ones every `majorEvery` lines, drawn once as a tile and repeated by layers over the bounds.
namespace Glassier::Components {

struct BlueprintStyle {
    Color paper{0.0f, 0.0f, 0.0f, 1.0f};
    Color lines{1.0f, 1.0f, 1.0f, 1.0f};
    double spacing = 20.0;
    int majorEvery = 5;
    float minorOpacity = 0.14f, majorOpacity = 0.32f;
    bool operator==(const BlueprintStyle& o) const {
        const auto same = [](const Color& a, const Color& b) { return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a; };
        return same(paper, o.paper) && same(lines, o.lines) && spacing == o.spacing && majorEvery == o.majorEvery && minorOpacity == o.minorOpacity &&
               majorOpacity == o.majorOpacity;
    }
};

// The paper in a light appearance (pale, blue lines) and in a dark one (blue, white lines).
BlueprintStyle LightBlueprint();
BlueprintStyle DarkBlueprint();

// The tile's side in points: `majorEvery` cells.
double BlueprintTileSide(const BlueprintStyle& style);
// The ruled paper over `size` points at `scale`, opaque: a line one pixel wide at each multiple of the spacing from the top-left corner.
Image BlueprintImage(const BlueprintStyle& style, Size size, double scale);

class BlueprintGridLayers {
public:
    explicit BlueprintGridLayers(Render::Context& context);
    // The paper over `bounds`; the tile is drawn again only when the style or the scale changes. False and *error on a failure.
    bool Update(Size bounds, double scale, const BlueprintStyle& style, std::string* error);
    Render::Layer& Root() { return root_; }

private:
    Render::Context& context_;
    std::unique_ptr<Render::Contents> contents_;
    Render::Texture* texture_ = nullptr;
    BlueprintStyle style_;
    double scale_ = 0.0;
    int sidePx_ = 0;
    Render::Layer root_;
    std::deque<Render::Layer> tiles_;
};

} // namespace Glassier::Components
