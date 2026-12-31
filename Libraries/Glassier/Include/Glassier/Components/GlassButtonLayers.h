#pragma once

// A GlassButtonScene as layers (GlassButtonScene.h has the scene and its seams), in the painter's order: each group's glass (a container's
// shapes of different glass each alone, ContainerGlass), the glow of each of its buttons over it, then the overlays: the interaction fill
// as a background colour, the labels and symbols as contents.
#include <Glassier/Components/GlassButtonScene.h>
#include <Glassier/Components/ControlParts.h>
#include <Glassier/Components/LabelMeasure.h>
#include <Glassier/Components/LayerParts.h>
#include <Glassier/Material/GlowTreeLayers.h>
#include <Glassier/Text/FontFace.h>

#include <filesystem>
#include <memory>
#include <vector>

namespace Glassier::Components {

class GlassButtonLayers {
public:
    static std::unique_ptr<GlassButtonLayers> Create(Render::Context& context, const std::filesystem::path& font, std::string* error,
                                                     const std::filesystem::path& symbols = {});
    // The same with fonts that others draw with too.
    static std::unique_ptr<GlassButtonLayers> Create(Render::Context& context, std::shared_ptr<ControlFonts> fonts);
    // `now` is the host's time, which the adaptive glasses keep their scheme by (GlassGroupLayer); without it none adapts.
    void Update(Render::LayerContext& context, const GlassButtonScene& scene, Size size, double scale, std::optional<double> now = std::nullopt);
    Render::Layer& Root() { return root_; }
    // By button index, the scheme the button's glass resolved with at the last Update; none for a glass that does not adapt.
    std::span<const std::optional<Appearance>> Adapted() const { return adapted_; }
    // A glass is between its schemes: frames are wanted.
    bool Adapting() const { return adapting_; }
    // When an Update is wanted again for the adapting glasses alone (a settle timer).
    std::optional<double> AdaptationDue() const { return due_; }
    int Uploads() const;

private:
    explicit GlassButtonLayers(Render::Context& context) : context_(context) {}
    bool Differs(const std::vector<GlassShape>& shapes);

    Render::Context& context_;
    std::shared_ptr<ControlFonts> fonts_;
    GlassGateCache gates_;
    std::vector<std::pair<std::vector<Material::Recipe::GlassConfiguration>, bool>> differs_;   // GlassContainerDiffers' last answers
    Render::Layer root_;
    std::vector<std::unique_ptr<GlassGroupLayer>> glass_;
    std::vector<std::unique_ptr<Material::Glow::GlowTreeLayers>> glows_;
    std::vector<std::unique_ptr<Render::Layer>> fills_;
    std::vector<std::unique_ptr<ContentsLayer>> texts_;
    CutLayers cuts_;
    std::vector<std::optional<Appearance>> adapted_;
    bool adapting_ = false;
    std::optional<double> due_;
};

} // namespace Glassier::Components
