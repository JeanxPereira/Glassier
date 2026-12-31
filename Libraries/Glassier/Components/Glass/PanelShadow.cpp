#include <Glassier/Components/PanelShadow.h>

#include "Material/WindowRim.h"

#include <algorithm>
#include <cmath>
#include <exception>

namespace Glassier::Components {

// The window server's shadow of a small window, active: a layer shadow shaped by the window's corner,
// cut where the window is (punchoutShadow), and the outer rim around it (emit_rim_rounded_rect). The inner rim (the layer's border) is not
// drawn: its outer edge is open (WindowRim.h). One too small for the rim's field (its side under twice the corner) has no rim.
//@re D SkyLight WS::Updater::defenestrator3::ca_window_prep_ingestion_phase
void PanelShadow::Update(Render::Context* context, const Rect& frame, double cornerRadius, Material::ShadowType type, Appearance appearance, Size parent, double scale) {
    const Material::ShadowRecord record = Material::ShadowRecordFor(appearance, ActiveState::Active, scale, type);
    Material::ShadowLayerProperties properties = Material::ShadowProperties(record, scale);
    properties.cornerRadius = cornerRadius;
    for (Render::Layer* layer : {&shadow_, &hole_}) SetLayerFrame(*layer, {0.0, 0.0, parent.width, parent.height});
    shadow_.SetOpacity(static_cast<float>(properties.shadowOpacityByte) / 255.0f);
    shade_.SetShadowPathIsBounds(true), shade_.SetShadowOpacity(1.0f), shade_.SetCornerCurve(1);
    shade_.SetShadowRadius(static_cast<float>(properties.shadowRadius));
    shade_.SetShadowOffset(0.0f, static_cast<float>(properties.shadowOffsetDown.y));
    SetLayerFrame(shade_, frame);
    if (shade_.Fields().cornerRadius != cornerRadius) shade_.SetCornerRadius(cornerRadius);
    Render::Layer* const shades[] = {&shade_};
    ArrangeSublayers(shadow_, shades);
    SetLayerFrame(holeShape_, frame);
    SetLayerFill(holeShape_, {0.0f, 0.0f, 0.0f, 1.0f}, 1.0, cornerRadius);
    if (holeShape_.Fields().cornerCurve != 1) holeShape_.SetCornerCurve(1);
    Render::Layer* const holes[] = {&holeShape_};
    ArrangeSublayers(hole_, holes);
    if (shadow_.Mask() != &hole_) shadow_.SetMask(&hole_), shadow_.SetInvertsMask(true);

    // The rim: an image of the window's frame outset by the rim's width, painted when the size, the appearance or the scale changes.
    if (context == nullptr) return;
    const double pad = std::ceil(properties.rimWidth) + 1.0;
    const int w = static_cast<int>(std::lround((frame.width + 2.0 * pad) * scale)), h = static_cast<int>(std::lround((frame.height + 2.0 * pad) * scale));
    const std::string key = std::to_string(w) + "x" + std::to_string(h) + (appearance == Appearance::Dark ? "d" : "l");
    if (key != rimKey_) {
        Image image = Image::Make(w, h);
        try {
            Material::PaintRim(image, {pad * scale, pad * scale, frame.width * scale, frame.height * scale}, properties, scale);
        } catch (const std::exception&) {
            rimKey_.clear();
            return;
        }
        if (!rim_) rim_ = std::make_unique<ContentsLayer>(*context);
        rim_->Stretch(key, image, {frame.x - pad, frame.y - pad, frame.width + 2.0 * pad, frame.height + 2.0 * pad}, scale);
        rimKey_ = key;
    } else if (rim_) {
        rim_->Stretch(key, Image{}, {frame.x - pad, frame.y - pad, frame.width + 2.0 * pad, frame.height + 2.0 * pad}, scale);
    }
}

//@own: the layers in their order
void PanelShadow::AppendTo(std::vector<Render::Layer*>& layers) {
    layers.push_back(&shadow_);
    if (rim_ && !rimKey_.empty()) layers.push_back(&rim_->Root());
}

//@own: what was made on the context, given back while it lives
void PanelShadow::Release() { rim_.reset(), rimKey_.clear(); }

} // namespace Glassier::Components
