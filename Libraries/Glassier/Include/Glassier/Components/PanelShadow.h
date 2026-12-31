#pragma once

#include <Glassier/Components/LayerParts.h>
#include <Glassier/Material/WindowShadow.h>
#include <Glassier/Render/Layer.h>
#include <Glassier/Types.h>

#include <memory>
#include <string>
#include <vector>

// The window server's shadow of a small window without a title bar, as layers in the tree the window is drawn in: a combo box's list, a tool tip.
namespace Glassier::Components {

class PanelShadow {
public:
    // Around `frame`, in a tree as large as `parent`.
    void Update(Render::Context* context, const Rect& frame, double cornerRadius, Material::ShadowType type, Appearance appearance, Size parent, double scale);
    // The shadow, cut where the window is, and the rim around it.
    void AppendTo(std::vector<Render::Layer*>& layers);
    void Release();

private:
    Render::Layer shadow_, shade_, hole_, holeShape_;
    std::unique_ptr<ContentsLayer> rim_;
    std::string rimKey_;
};

} // namespace Glassier::Components
