#pragma once

// The layers of a backgroundExtensionEffect (Notes: DesignLibrary\BackgroundExtension26B131.md): the view cut at its bounds, a reflection of it over each
// side and corner it goes past, and a blur over them all that begins at its bounds.
#include <Glassier/Components/LayerParts.h>
#include <Glassier/Render/Layer.h>
#include <Glassier/Runtime/Effects.h>

#include <memory>
#include <span>
#include <vector>

namespace Glassier::Components {

struct LeafFrame;

// Along one axis: a part of the view's length and where its reflection is, both from the view's start.
struct ReflectedPart {
    double from = 0.0, to = 0.0;       // of the view
    double start = 0.0, end = 0.0;     // of the reflection, in the order of the screen
    bool turned = false;
};
// The parts of the reflection past one end of a view `size` long, `reach` further: the view turned about the end, and past its own length stretched the more
// the further out, in ten parts of an even stretch.
std::vector<ReflectedPart> ReflectedParts(double size, double reach, bool atEnd, double scale);
// How much of the blur there is at a place of the extended frame.
double ExtensionBlurAt(double x, double y, Size size, const Runtime::DrawEffect::Reach& beyond);

class ExtensionLayers {
public:
    explicit ExtensionLayers(Render::Context& context) : mask_(context) {}
    Render::Layer& Update(const LeafFrame& frame, const Runtime::DrawEffect& effect, std::span<Render::Layer* const> inside);

private:
    struct Tile {
        Render::LayerMirror mirror;
        Render::Layer turned, cut;
    };
    ContentsLayer mask_;   // outlives the layer that reads it
    Render::Layer content_, view_, blur_;
    std::vector<std::unique_ptr<Tile>> tiles_;
    Render::Layer root_;
};

} // namespace Glassier::Components
