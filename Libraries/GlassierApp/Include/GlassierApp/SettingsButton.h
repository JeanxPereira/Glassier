#pragma once
// The title bar's settings button: the sharing-form window control (Glassier/Window/SharingButton.h) with a gear in place of
// the screen-sharing glyph. Glassier's own: the gear (CoreGlyphs' gearshape, small regular master) is drawn as tall as the
// ScreenSharing glyph's drawn part (12 pt of its 22 x 20 asset); a symbol does not take the control's image chain.
#include <Glassier/Render/Contents.h>
#include <Glassier/Render/Layer.h>
#include <Glassier/Window/SharingButton.h>

#include <filesystem>
#include <memory>
#include <string>

namespace Glassier::App {

class SettingsButton {
public:
    // Draws the button for this frame into its layer (placed at the body bitmap's frame); false with the reason when an asset
    // is missing.
    bool Update(Render::Context& context, const std::filesystem::path& appleDir, double scale, Appearance appearance, std::string* error);
    // True when the event clicked the button.
    bool OnPointer(const Platform::PointerEvent& event) { return controller_.OnPointer(event); }
    bool Consumed() const { return controller_.Consumed(); }
    // The window's toolbar, which places the traffic lights and the button after them.
    void SetToolbar(const Window::TitlebarToolbar& toolbar) { controller_.SetToolbar(toolbar); }
    void Advance(double seconds) { controller_.Advance(seconds); }
    bool NeedsFrame() const { return controller_.NeedsFrame(); }
    // Whether it shows otherwise than it was last drawn.
    bool Stale() const { return controller_.PressOpacity() != drawnPress_; }
    Render::Layer& Layer() { return layer_; }
    void Release();

private:
    Window::SharingButtonController controller_;
    Render::Layer layer_;
    std::unique_ptr<Render::Contents> contents_;
    Image body_, gear_;
    double scale_ = 0.0;
    Appearance appearance_ = Appearance::Light;
    float drawnPress_ = -1.0f;
};

} // namespace Glassier::App
