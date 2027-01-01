#pragma once

#include <Glassier/Asset/Strings.h>
#include <Glassier/Components/ControlArt.h>
#include <Glassier/Components/ControlParts.h>
#include <Glassier/Components/GlassPreference.h>
#include <Glassier/Components/LabelMeasure.h>
#include <Glassier/Components/Menu.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/Switch.h>
#include <Glassier/Components/TextField.h>
#include <Glassier/Components/WindowActions.h>
#include <Glassier/Runtime/Animation.h>
#include <Glassier/Runtime/Input.h>
#include <Glassier/Runtime/Inspect.h>
#include <Glassier/Runtime/View.h>

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// A view tree over a model that is not the Runtime's: its owner describes the content again when the model changes, and what differs moves,
// comes and goes on the animation it changed with.
namespace Glassier::Components {

struct HostingEnvironment {
    Appearance appearance = Appearance::Light;
    bool appearsActive = true;
    double displayScale = 1.0;
    std::shared_ptr<const LabelMeasure> measure;
    std::shared_ptr<const Clipboard> clipboard = {};
    // The process's glassDiffusion as AppKit's environment builder hands it to a hosting view (NSGlassEffectView.Legibility.apply(to:)):
    // taken when the environment is made, so a change of the preference runs the bodies that read it again.
    GlassDiffusion glassDiffusion = GlassDiffusionKey::DefaultValue();
    // The languages of its strings, the process's: taken when the environment is made, as the diffusion.
    std::vector<std::string> languages = Asset::LanguagesKey::DefaultValue();
    bool rightToLeft = Asset::ProgramRightToLeft();   // the program's direction
    // What lies over the edges of the view: a window's toolbar over its content.
    Runtime::EdgeInsets safeArea = {};
    // How far the view goes on past its own edges under what is over it there, a sidebar beside a column (leading: the left).
    Runtime::EdgeInsets covered = {};
    std::optional<Color> accent = {};   // the program's own (Runtime::TintKey)
    std::shared_ptr<const ControlArt> art = {};   // what the controls draw of the catalogs; a HostingView has its own
    // What the view asks of its program's windows.
    OpenWindowAction openWindow = {};
    DismissAction dismiss = {};
    bool fullKeyboardAccess = false;   // Tab stops at every control, not at text and lists alone (macOS's Keyboard navigation, off there by default)
    bool reduceMotion = false;         // the person asked for less movement (ReduceMotionKey)
    bool operator==(const HostingEnvironment&) const = default;
};

// The graph over a content under its host's environment.
class ViewTree {
public:
    // `inherited` is the environment of the view that presents the content, under the host's own values.
    explicit ViewTree(Runtime::Element content, Runtime::EnvironmentValues inherited = {});
    ~ViewTree();
    ViewTree(ViewTree&&) noexcept;
    ViewTree& operator=(ViewTree&&) noexcept;

    // The content from the next Layout on.
    void Show(Runtime::Element content, const Runtime::Animation& animation = Runtime::Animation::None());
    // The bodies that changed run, the content sized in what it is offered and placed at the origin.
    Size Layout(Size offered, const HostingEnvironment& environment);
    void Advance(double seconds) { graph_->Advance(seconds); }
    Runtime::Graph& Graph() { return *graph_; }
    const Runtime::Graph& Graph() const { return *graph_; }
    // Runtime::Adjust: the next Layout is a new one.
    bool Adjust(std::uint64_t node, std::size_t amount, double value) { return laid_.reset(), Runtime::Adjust(*graph_, node, amount, value); }
    // The menu a control asked for since the last call.
    std::optional<MenuRequest> TakeMenu();

private:
    struct Slot;
    std::shared_ptr<Slot> slot_;
    std::unique_ptr<Runtime::Graph> graph_;
    Runtime::EdgeInsets covered_{};
    std::optional<std::pair<Size, Size>> laid_;   // what the last layout was offered and took
};

// A view tree drawn as parts among its owner's, who has the layers: symbols, text, shapes, dividers, glasses behind views and switches. It
// is laid out again where it is described again, in the size and the environment it has.
class PartsView {
public:
    PartsView() : PartsView(Runtime::VStack({}, std::vector<Runtime::Element>{})) {}
    explicit PartsView(Runtime::Element content);
    PartsView(Runtime::Element content, Size offered, const HostingEnvironment& environment);

    void Show(Runtime::Element content, const Runtime::Animation& animation = Runtime::Animation::None());
    // Nothing is done for a size and an environment it has already.
    void Layout(Size offered, const HostingEnvironment& environment);

    // Its content's frame as it is now, moving; and where the layout has put each view with an explicit id.
    Rect Bounds() const { return bounds_; }
    std::map<std::string, Rect> Frames() const { return tree_.Graph().Frames(); }
    Rect Frame(const std::string& id) const;
    const Runtime::DrawList& List() const { return list_; }

    // Points are the view's. True when a control was told.
    bool OnPointer(Runtime::PointerPhase phase, Point point);
    bool Takes(Point point) const { return router_.Takes(point); }

    // The motions `seconds` on, at `time` on the owner's clock.
    void Step(double seconds, double time);
    bool NeedsFrame() const { return changed_ || tree_.Graph().Animating() || switches_.NeedsFrame() || replaces_.Running(); }
    void Append(Point origin, double scale, std::vector<ControlOverlay>& parts, std::vector<ControlGlass>& glasses) const;

private:
    void Refresh();
    void Take();
    ViewTree tree_;
    Runtime::InputRouter router_;
    Runtime::DrawList list_;
    SwitchScene switches_;
    SymbolReplaces replaces_;
    HostingEnvironment environment_{};
    Size offered_{};
    Rect bounds_{};
    bool changed_ = true;
};

} // namespace Glassier::Components
