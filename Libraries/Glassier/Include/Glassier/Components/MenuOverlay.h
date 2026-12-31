#pragma once

#include <Glassier/Components/MenuSession.h>

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// Menus in the tree of the window they belong to, for a surface that covers its screen (Platform::OverlayHost): a MenuSession drawn as layers
// over everything else, its glass over what the window shows now. Platform::MenuHost is the one with windows of its own.
namespace Glassier::Components {

class MenuOverlay {
public:
    bool Prepare(Render::Context& context, const std::filesystem::path& font, const std::filesystem::path& symbols, std::string* error);
    void Release();

    // Shows a menu in `room`, in the points of the window. `measure` outlives it.
    void Show(MenuRequest request, const LabelMeasure& measure, const Rect& room, Appearance appearance, double scale, double now);
    // While it is open every event is its own.
    bool Open() const { return session_ != nullptr; }
    void OnPointer(Runtime::PointerPhase phase, Point point, double now);
    void OnWheel(Point point, double lines, double now);
    void OnKey(Runtime::Key key, Runtime::KeyPhase phase, double now);
    void Hold(Runtime::KeyModifiers held, double now);
    // Whether Left or Right opens or closes a submenu now; a menu bar takes it to the next menu otherwise.
    bool TakesSideways(Runtime::Key key) const;

    // The open menus for a screen reader (MenuSession::Accessibility).
    std::vector<Runtime::AccessibilityNode> Accessibility(std::uint64_t space, double now);

    // What is due by `now`; the chosen action and the request's `closed` run here when the menu ends.
    void Step(double now);
    bool NeedsFrame() const;
    // A picture of an item arrived.
    void Refresh() { changed_ = changed_ || Open(); }
    void Update(Render::LayerContext& layers, Size parent, double scale);
    Render::Layer& Root() { return root_; }

private:
    void Follow(double now);

    struct Shown {
        Render::Layer root;
        GlassGroupLayer glass;
        ControlLayers parts;
    };
    Render::Context* context_ = nullptr;
    std::filesystem::path font_, symbols_;
    std::unique_ptr<MenuSession> session_, gone_;   // gone_: the one that fades
    double since_ = 0.0, opacity_ = 1.0;            // when its fade began, and its opacity now
    Appearance appearance_ = Appearance::Light;
    bool changed_ = false;
    Render::Layer root_;
    std::vector<std::unique_ptr<Shown>> levels_;
};

} // namespace Glassier::Components
