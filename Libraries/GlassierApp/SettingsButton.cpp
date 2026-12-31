#include <Glassier/Symbol/Name.h>
#include <Glassier/Symbol/SymbolCatalog.h>
#include <Glassier/Asset/Locations.h>
#include <GlassierApp/SettingsButton.h>

#include <Glassier/Components/LayerParts.h>
#include <Glassier/Symbol/Glyph.h>

namespace Glassier::App {

namespace {

// The ScreenSharing glyph's drawn height: rows 8 to 32 of its 40 px rendition at 2x.
constexpr double GearHeight = 12.0;

// The gear's coverage at a scale, as tall as the glyph it stands in for.
bool Gear(const std::filesystem::path& appleDir, double scale, Image* out, std::string* error) {
    Symbol::SymbolOutline outline;
    Symbol::MixedGlyph glyph;
    if (!Symbol::LoadSymbol(appleDir, "gearshape"_symbol, &outline, error)) return false;
    if (!Symbol::MixGlyph(outline, Symbol::SmallRegularScalars, &glyph, error)) return false;
    const Symbol::GlyphLayout unit = Symbol::LayoutGlyph(glyph, scale, 1.0);
    if (!(unit.content.height > 0.0)) {
        if (error != nullptr) *error = "the gear has no height";
        return false;
    }
    const Symbol::GlyphLayout layout = Symbol::LayoutGlyph(glyph, scale, GearHeight / unit.content.height);
    *out = Symbol::RasterizeGlyph(glyph, layout, scale, {1.0f, 1.0f, 1.0f, 1.0f});
    return true;
}

} // namespace

bool SettingsButton::Update(Render::Context& context, const std::filesystem::path& appleDir, double scale, Appearance appearance, std::string* error) {
    if (scale != scale_ || appearance != appearance_ || body_.width == 0) {
        if (!Window::LoadSharingBody(appleDir.wstring(), appearance, scale, &body_, error)) return false;
        if (scale != scale_ || gear_.width == 0)
            if (!Gear(appleDir, scale, &gear_, error)) return false;
        scale_ = scale, appearance_ = appearance, drawnPress_ = -1.0f;
    }
    const float press = controller_.PressOpacity();
    if (press != drawnPress_) {
        if (!contents_) contents_ = Render::Contents::Create(context);
        const Image picture = Window::PaintSharingButton(body_, gear_, press, scale);
        Render::Texture* texture = contents_->Set(picture, error);
        if (texture == nullptr) return false;
        layer_.SetContents(texture, picture.width, picture.height);
        layer_.SetContentsScale(scale);
        drawnPress_ = press;
    }
    Components::SetLayerFrame(layer_, Window::SharingBodyFrame(controller_.Toolbar()));
    return true;
}

void SettingsButton::Release() {
    contents_.reset();
    drawnPress_ = -1.0f;
}

} // namespace Glassier::App
