#include <Glassier/Window/Frame.h>

#include <Glassier/Material/ContinuousCorner.h>
#include "Material/ImageOps.h"
#include "Material/WindowRim.h"
#include <Glassier/Material/WindowShadow.h>
#include <Glassier/Runtime/Timing.h>
#include <Glassier/Window/Metrics.h>

#include <algorithm>
#include <cstddef>
#include <exception>
#include <vector>

namespace Glassier::Window {

//@own: the shadow then the rim around a body, margins O1, state switch O8
bool PaintFrameShadow(const FrameInput& input, FrameLayers& layers, std::string* error) {
    const Size minimum = MinBodySize();
    layers = {};
    if (static_cast<double>(input.bodyWidthPx) < minimum.width * input.scale ||
        static_cast<double>(input.bodyHeightPx) < minimum.height * input.scale) {
        if (error != nullptr) {
            *error = "NOT VERIFIED: frame body below the minimum 161 x 161 points (the nine-part "
                     "shadow path needs 2 E below both sides; ShadowCache is unread)";
        }
        return false;
    }

    const Margins margins = ShadowMargins(input.scale);
    const int left = static_cast<int>(margins.left);
    const int top = static_cast<int>(margins.top);
    const int right = static_cast<int>(margins.right);
    const int bottom = static_cast<int>(margins.bottom);
    layers.marginPx = margins;
    // In full screen hasShadow is false (AppKit\FullScreen.md), so neither shadow nor rim is drawn.
    if (input.fullScreen) return true;
    const Material::ShadowRecord record = Material::ShadowRecordFor(input.appearance, input.state, input.scale);
    const Material::ShadowLayerProperties properties = Material::ShadowProperties(record, input.scale);
    layers.shadow = Image::Make(input.bodyWidthPx + left + right, input.bodyHeightPx + top + bottom);
    const Rect bodyPx{static_cast<double>(left), static_cast<double>(top),
                      static_cast<double>(input.bodyWidthPx), static_cast<double>(input.bodyHeightPx)};
    try {
        {
            Timing::Scope timing("paint.shadow");
            Material::PaintShadow(layers.shadow, bodyPx, properties, input.scale, true);
        }
        Timing::Scope timing("paint.rim");
        Material::PaintRim(layers.shadow, bodyPx, properties, input.scale);
    } catch (const std::exception& e) {
        if (error != nullptr) *error = e.what();
        layers = {};
        return false;
    }
    return true;
}

//@own: flatten the two layers into one image, body over shadow (O21)
Image Flatten(const FrameLayers& layers) {
    Image flat = layers.shadow;
    CompositeOver(flat, layers.body, static_cast<int>(layers.marginPx.left),
                  static_cast<int>(layers.marginPx.top));
    return flat;
}

//@own: the shadow window's image without its pixels under the opaque body, Notes\Platform\WindowPlacement.md option B (the experiment's transparent hole)
void CutBodyOutOfShadow(Image& shadow, int bodyWidthPx, int bodyHeightPx, double scale, const Margins& marginPx) {
    const int left = static_cast<int>(marginPx.left);
    const int top = static_cast<int>(marginPx.top);
    std::vector<float> coverage(static_cast<std::size_t>(std::max(bodyWidthPx, 0)));
    for (int y = 0; y < bodyHeightPx; ++y) {
        const int sy = y + top;
        if (sy < 0 || sy >= shadow.height) continue;
        Material::BodyMaskRow(bodyWidthPx, bodyHeightPx, scale, y, coverage.data());
        for (int x = 0; x < bodyWidthPx; ++x) {
            const int sx = x + left;
            if (sx < 0 || sx >= shadow.width) continue;
            if (coverage[static_cast<std::size_t>(x)] != 1.0f) continue;
            float* p = shadow.Pixel(sx, sy);
            p[0] = p[1] = p[2] = p[3] = 0.0f;
        }
    }
}

} // namespace Glassier::Window
