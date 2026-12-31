#pragma once

#include <Glassier/Render/Layer.h>
#include <Glassier/Types.h>

#include <vector>

// The materials of NSVisualEffectView the menus and the lock screen have. Material 5 on macOS 27.2.1 (26B131): NSVisualEffectViewCoreUIImpl in every appearance, CoreUI's "Mica: Menu" layer tree
// (element 168; Aqua.car renditions 7770 and 7771, DarkAqua.car 7740 and 7741) in the active state, behind-window blending. Bottom to top:
// the backdrop (blurred, then saturated), the fill, the tone in the darken (light) or lighten (dark) blend mode, every layer at the view's
// corner radius and curve. Notes: AppKit\ComboDate26B131.md section 9. Material 27 has the tree of "Mica: LoginWindowControl" (element 211;
// Aqua.car 7877, DarkAqua.car 7847), blended within its window. Notes: System\LockScreenMaterial26B131.md section 1.
//
// Not drawn: the tree's chameleon layer (opacity 0.05), whose colour the render context supplies (unread), and the kCAFilterSDRNormalize
// AppKit prepends to the backdrop's filters (seam MenuMaterialSDRNormalize).
namespace Glassier::Components {

struct MenuMaterialLook {
    double blurRadius = 0.0, saturation = 1.0;
    Color fill;          // its alpha the fill layer's
    double tone = 0.0;   // grey, opaque, in the blend mode
    bool darkens = false;   // the tone's blend mode: darken, else lighten
    Color backing = {};     // the backdrop layer's own background, under what it captures
    bool withinWindow = false;   // blending mode 1: the layers under it in its window, no substitute colour
};
// The active rendition of the appearance.
MenuMaterialLook MenuMaterialLookOf(Appearance appearance);
MenuMaterialLook LoginControlMaterialLookOf(Appearance appearance);

class MenuMaterial {
public:
    void Update(const Rect& frame, double cornerRadius, bool continuous, Appearance appearance, MenuMaterialLook (*look)(Appearance) = MenuMaterialLookOf);
    void AppendTo(std::vector<Render::Layer*>& layers) { layers.push_back(&backdrop_), layers.push_back(&fill_), layers.push_back(&tone_); }

private:
    Render::Layer backdrop_, fill_, tone_;
    bool made_ = false;
    Appearance appearance_ = Appearance::Light;
    MenuMaterialLook (*look_)(Appearance) = nullptr;
};

} // namespace Glassier::Components
