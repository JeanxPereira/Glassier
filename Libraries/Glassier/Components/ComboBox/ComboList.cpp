#include <Glassier/Components/ComboList.h>

#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/ScrollIndicator.h>

#include <algorithm>

namespace Glassier::Components {

// _textAttributesWithInteriorBackgroundStyle: controlTextColor (black or white at 0xd8), white on an emphasized background.
//@re D AppKit -[NSTextFieldCell _textAttributesWithInteriorBackgroundStyle:]
Color ComboRowTextColor(Appearance appearance, bool selected) {
    if (selected) return {1.0f, 1.0f, 1.0f, 1.0f};
    const float v = appearance == Appearance::Dark ? 1.0f : 0.0f;
    return {v, v, v, 0xd8 / 255.0f};
}

//@own: the rows' font over the window's context
bool ComboListLayers::SetFonts(Render::Context& context, const std::filesystem::path& font, const std::filesystem::path& symbols, std::string* error) {
    context_ = &context;
    return rows_.SetFonts(context, font, symbols, error);
}

//@own: what was made on the context, given back while it lives
void ComboListLayers::Release() {
    ArrangeSublayers(root_, {});
    rows_.Release(), shadow_.Release();
    context_ = nullptr;
}

// The window: its material under the rows' clip, the selection and the texts in the clip; the shadow over the whole, cut where the window is.
//@re D AppKit -[NSComboBoxWindow initWithContentRect:comboBoxCell:]
void ComboListLayers::Update(Render::LayerContext& layers, const ComboListPicture& picture, Size parent, double scale) {
    SetLayerFrame(root_, {0.0, 0.0, parent.width, parent.height});
    SetLayerFrame(window_, picture.frame);
    const Rect local{0.0, 0.0, picture.frame.width, picture.frame.height};
    material_.Update(local, ComboListCornerRadius, true, picture.appearance);
    SetLayerFrame(clip_, {picture.content.x - picture.frame.x, picture.content.y - picture.frame.y, picture.content.width, picture.content.height});
    clip_.SetMasksToBounds(true);
    const Point at{picture.content.x, picture.content.y};
    std::vector<ControlOverlay> parts;
    if (picture.selection) {
        ControlOverlay fill;
        fill.frame = {picture.selection->x - at.x, picture.selection->y - at.y, picture.selection->width, picture.selection->height};
        fill.cornerRadius = ComboSelectionRadius, fill.continuous = true;
        fill.color = AccentColor(picture.appearance);
        parts.push_back(fill);
    }
    for (const ComboListRow& row : picture.rows) {
        ControlOverlay text;
        text.frame = {row.text.x - at.x, row.text.y - at.y, row.text.width, row.text.height};
        text.text = row.title, text.pointSize = picture.pointSize;
        text.color = ComboRowTextColor(picture.appearance, row.selected);
        parts.push_back(std::move(text));
    }
    if (picture.knob && picture.knobAlpha > 0.0) {
        ControlOverlay knob;
        knob.frame = {picture.knob->x - at.x, picture.knob->y - at.y, picture.knob->width, picture.knob->height};
        knob.cornerRadius = picture.knob->width * 0.5, knob.continuous = true;
        knob.color = ScrollIndicatorKnobColor(picture.appearance);
        knob.opacity = picture.knobAlpha;
        parts.push_back(knob);
    }
    if (picture.rightToLeft)
        for (ControlOverlay& part : parts) MirrorPart(part, picture.content.width);
    rows_.Update(layers, parts, {}, {picture.content.width, picture.content.height}, scale);
    Render::Layer* const clipped[] = {&rows_.Root()};
    ArrangeSublayers(clip_, clipped);
    std::vector<Render::Layer*> window;
    material_.AppendTo(window);
    window.push_back(&clip_);
    ArrangeSublayers(window_, window);
    shadow_.Update(context_, picture.frame, ComboListCornerRadius, Material::ShadowType::Panel, picture.appearance, parent, scale);
    std::vector<Render::Layer*> order = {&window_};
    shadow_.AppendTo(order);
    ArrangeSublayers(root_, order);
}

} // namespace Glassier::Components
