#pragma once

// A SearchFieldScene as layers (SearchFieldScene.h has the scene and its seams): each field's glass, the .quinary fill as a background
// colour, the symbols and the text as contents.
#include <Glassier/Components/GlassButtonScene.h>
#include <Glassier/Components/ControlParts.h>
#include <Glassier/Components/LabelMeasure.h>
#include <Glassier/Components/LayerParts.h>
#include <Glassier/Components/SearchFieldScene.h>
#include <Glassier/Text/FontFace.h>

#include <filesystem>
#include <memory>
#include <vector>

namespace Glassier::Components {

class SearchFieldLayers {
public:
    // Over `context`, with the system font file for the text and the symbols' directory; null and *error when the font cannot be read.
    static std::unique_ptr<SearchFieldLayers> Create(Render::Context& context, const std::filesystem::path& font, std::string* error,
                                                     const std::filesystem::path& symbols = {});
    // The same with fonts that others draw with too.
    static std::unique_ptr<SearchFieldLayers> Create(Render::Context& context, std::shared_ptr<ControlFonts> fonts);
    // `now` is the host's time: the fields' glasses adapt under it (LayerParts.h), and stay as the environment's without one.
    void Update(Render::LayerContext& context, const SearchFieldScene& scene, Size size, double scale, std::optional<double> now = std::nullopt);
    bool Adapting() const;
    std::optional<double> AdaptationDue() const;
    Render::Layer& Root() { return root_; }
    // Contents uploaded so far.
    int Uploads() const;

private:
    explicit SearchFieldLayers(Render::Context& context) : context_(context) {}

    Render::Context& context_;
    std::shared_ptr<ControlFonts> fonts_;
    GlassGateCache gates_;
    Render::Layer root_;
    std::vector<std::unique_ptr<GlassGroupLayer>> glass_;
    std::size_t shown_ = 0;
    std::vector<std::unique_ptr<Render::Layer>> fills_;
    std::vector<std::unique_ptr<ContentsLayer>> texts_;
    CutLayers cuts_;
};

} // namespace Glassier::Components
