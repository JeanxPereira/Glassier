#pragma once

#include <Glassier/Render/Layer.h>
#include <Glassier/Types.h>

#include <cstdint>
#include <vector>

// A shape filled with one of SwiftUI's materials on macOS 27 (26B131), as SwiftUI's own table has them (mac-materials.json, "normal", active):
// what is behind the shape, saturated and blurred by 60 under a translucent grey, and over it a tone in the lighten blend mode (dark) or the darken
// one (light). Notes: System\SwiftUIMaterials26B131.md, QuartzCore\MaterialFilters26B131.md.
//
// The bar's is a blur alone under the page's grey at 0.8, and in a window that is not active that grey whole.
//
// Not drawn: the table's third layer, the chameleon at 0.05, whose colour the window server gives. Nor the entries for reduced transparency,
// increased contrast and an inactive container. Seam MaterialVibrancy: a text over a material keeps its label colour, where SwiftUI lights it by what is behind.
namespace Glassier::Components {

enum class FillMaterial : std::uint8_t { UltraThin, Thin, Regular, Thick, UltraThick, Bar };

struct MaterialLook {
    double grey = 0.0, greyOpacity = 0.0;   // over the backdrop
    double saturation = 1.0, blur = 0.0;
    double tone = 0.0;                      // the second layer's grey
    double toneOpacity = 1.0;
    bool blends = true;                     // the tone lightens or darkens; else it is over the backdrop
};
MaterialLook MaterialLookOf(FillMaterial material, Appearance appearance);

// The layers of one filled rectangle. They go among their parent's sublayers, with no layer of their own over them: the style's opacity is on
// each, and the blend reads what is under them in the parent.
class MaterialFill {
public:
    void Update(const Rect& frame, double cornerRadius, bool continuous, FillMaterial material, Appearance appearance, double opacity, bool active = true);
    void AppendTo(std::vector<Render::Layer*>& layers) { layers.push_back(&backdrop_), layers.push_back(&tone_); }

private:
    Render::Layer backdrop_, tone_;
    bool made_ = false;
    FillMaterial material_ = FillMaterial::Regular;
    Appearance appearance_ = Appearance::Light;
    bool active_ = true;
};

} // namespace Glassier::Components
