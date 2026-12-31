#pragma once

#include <Glassier/Components/ControlParts.h>
#include <Glassier/Components/LabelMeasure.h>
#include <Glassier/Components/MenuMaterial.h>
#include <Glassier/Components/PanelShadow.h>
#include <Glassier/Types.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// NSToolTipManager's tool tips, what help(_:) shows (Notes: AppKit\ToolTip26B131.md, AppKit\ToolTipLook26B131.md). Open seams: ToolTipFirstWidth
// (the width a tip is first tried in; here the largest it may have), ToolTipGeometry (whether a view that moves under a tip ends it).
namespace Glassier::Components {

inline constexpr double ToolTipPointSize = 11.0, ToolTipCornerRadius = 5.0;

// When a tip comes and goes, by the host's clock.
class ToolTipSession {
public:
    struct Shown {
        std::string text;
        Point pointer{};   // where the pointer was as it came
        double opacity = 1.0;
        std::uint64_t serial = 0;   // another for each tip
    };
    // The view with a tip under the pointer, or none. True when Step is wanted.
    bool Over(std::optional<std::uint64_t> view, const std::string& text, Point pointer, double now);
    // Gone at once, and none for the view the pointer is over until it comes in again: a press, a key, a menu, a window that is not active.
    void Abort(double now);
    // What fell due by `now`, and when it next wants to be told.
    std::optional<double> Step(double now);
    const std::optional<Shown>& Current() const { return shown_; }

private:
    void Gone(double now);
    void Show();

    std::optional<std::uint64_t> view_;
    std::string text_;
    Point pointer_{};
    std::optional<double> due_, fades_, left_;   // the pending one's time, the start of the fade, when the last one left the screen
    std::optional<Shown> shown_;
    std::uint64_t serial_ = 0;
};

struct ToolTipText {
    std::vector<std::string> lines;
    double lineHeight = 0.0;
    Size size;   // the window's
};
// The text broken so that the tip's sides are near the golden ratio, between 250 and 500 wide, when it does not go in a line.
ToolTipText LayOutToolTip(const std::string& text, const LabelMeasure& measure, double scale);
// Under the pointer, or over it where the screen ends.
Rect PlaceToolTip(Point pointer, Size size, const Rect& screen, bool rightToLeft = false);
MenuMaterialLook ToolTipMaterialLookOf(Appearance appearance);

class ToolTipLayers {
public:
    // How far from the tip its shadow is drawn.
    static constexpr double Margin = 16.0;
    bool SetFonts(Render::Context& context, const std::filesystem::path& font, const std::filesystem::path& symbols, std::string* error);
    void Release();
    // The tip at `frame` of a tree as large as `parent`; over `behind`, a picture of what is behind it, or over what the tree holds.
    void Update(Render::LayerContext& layers, const ToolTipText& text, const Rect& frame, Size parent, Appearance appearance, double scale, const Image* behind = nullptr,
                const std::string& behindKey = {}, bool rightToLeft = false);
    Render::Layer& Root() { return root_; }

private:
    Render::Context* context_ = nullptr;
    Render::Layer root_, window_;
    std::unique_ptr<ContentsLayer> behind_;
    MenuMaterial material_;
    ControlLayers text_;
    PanelShadow shadow_;
};

} // namespace Glassier::Components
