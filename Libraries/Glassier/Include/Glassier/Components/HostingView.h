#pragma once

#include <Glassier/Components/ActionButton.h>
#include <Glassier/Components/ComboList.h>
#include <Glassier/Components/ControlParts.h>
#include <Glassier/Components/GlassPreference.h>
#include <Glassier/Components/GraphicIconView.h>
#include <Glassier/Components/ScrollContainer.h>
#include <Glassier/Components/Switch.h>
#include <Glassier/Components/TextField.h>
#include <Glassier/Components/Menu.h>
#include <Glassier/Components/ViewTree.h>
#include <Glassier/Runtime/Input.h>
#include <Glassier/Runtime/Touch.h>
#include <Glassier/Runtime/View.h>

#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>

// A description of controls in a window, as NSHostingView hosts a SwiftUI view: it keeps the Graph, takes the host's pointer and keys to
// the controls (Runtime/Input.h), runs their motions on the host's clock and draws them as layers. One thread at a time.
namespace Glassier::Components {

class HostedLeaves;

// A drag's image: views of a hosting view as they were when this was made, the one pressed first. One has a shadow under it; several are a heap
// with one shadow, and their number at its corner (Notes: AppKit\DragImage26B131.md). Its layers may be over another context than the window's.
// Open seams: DragGather (the views come to the heap from their places over 0.3 s; here they are in it at once), DragBadgeLook (the art of the
// number's ground and its font are not read: the system's red, and its font), DragImageClip (what cuts a view where it is does not cut its image).
class ViewPicture {
public:
    struct View {
        Runtime::DrawList items;
        Size size{};
        Point at{};   // its corner from that of the first
        double opacity = 1.0, turn = 0.0;
    };
    // The views from the back to the front but for the first of them, which is before all but the number, the last where `counted`.
    ViewPicture(std::shared_ptr<ControlFonts> fonts, std::vector<View> views, bool counted, SwitchScene switches, Appearance appearance);
    ~ViewPicture();
    // The room it takes with its shadow, from the corner of the first view.
    Rect Extent() const;
    // Its layers under Root(), the first view's corner at `at` of `parent` points.
    void Update(Render::Context& context, Render::LayerContext& layers, Point at, Size parent, double scale);
    Render::Layer& Root() { return root_; }

private:
    struct Shown;
    std::shared_ptr<ControlFonts> fonts_;
    std::vector<std::unique_ptr<Shown>> views_;
    bool counted_;
    SwitchScene switches_;
    Appearance appearance_;
    Render::Layer root_, group_;
};

class HostingView {
public:
    // `root` describes the content; `frame` is the part of a body it is offered and placed in from the top-left (the whole by default).
    // What a view presents has that view's environment, `inherited`, under the host's own values.
    explicit HostingView(Runtime::Element root, std::function<Rect(Size body)> frame = {}, Runtime::EnvironmentValues inherited = {});
    ~HostingView();

    // Another description from the next Layout on; what is the same view in both keeps its state.
    void Show(Runtime::Element root) { tree_.Show(std::move(root)); }
    // The description run again where it changed, laid out in `body` points, its controls' places taken for the input.
    void Layout(Size body, const HostingEnvironment& environment);
    const Runtime::DrawList& List() const { return list_; }
    Point Origin() const { return origin_; }
    // The frame of each view with an explicit id, in body points, as the last layout placed it.
    std::map<std::string, Rect> Frames() const;

    // For an inspector: the views as the last Layout placed them, in what they were offered, and one of their numbers changed (Glassier/Runtime/Inspect.h).
    std::vector<Runtime::LaidView> Inspect() const { return Runtime::Inspect(tree_.Graph()); }
    Size Offered() const { return offered_; }
    bool Adjust(std::uint64_t node, std::size_t amount, double value) { return tree_.Adjust(node, amount, value); }

    Runtime::InputRouter& Input() { return router_; }
    // What a screen reader is told of the views as they were laid out last, moved by `corner`; `space` tells this view's elements from another's.
    std::vector<Runtime::AccessibilityNode> Accessibility(std::uint64_t space = 0, Point corner = {});
    // A pointer event in body points, `now` on the host's clock (none: the last frame's); true when a frame is wanted.
    bool OnPointer(Runtime::PointerPhase phase, Point point, int clicks = 1, Runtime::KeyModifiers modifiers = {}, std::optional<double> now = std::nullopt);
    // A press of the other button there: true when a view has a context menu for it (TakeMenu).
    bool OnSecondaryPress(Point point) { return router_.SecondaryPress(point); }
    // A key: an open combo box list's first, then the focused control's; true when one took it.
    bool OnKey(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers);
    // A wheel of `lines` at a body point: true when an open combo box list took it (while one is open, every wheel is its).
    bool OnScroll(Point point, double lines);
    // A scroll at a body point, `now` on the host's clock: an open combo box list's, then the front scroll container's there; true when one
    // took it.
    bool OnScroll(const Runtime::ScrollEvent& event, double now);
    // What there is for a finger at a body point, and two fingers over the body: true when a view has a gesture for them.
    Runtime::TouchTarget Touched(Point point) const;
    bool OnTransform(const Runtime::TransformEvent& event, double now);

    // Whether a grouped Form's boxes and dividers are drawn under the controls, as they are by default; false for an owner that draws them
    // itself (AppendGroupedFormParts) to put something between.
    void SetDrawsFormBoxes(bool draws) { drawsFormBoxes_ = draws; }

    // The window's edge effect, drawn over what scrolls and behind the bar under the toolbar (TitlebarMark) from the next UpdateLayers on; none without.
    void SetEdgeEffect(Render::Layer* layer) { edge_ = layer; }

    // Over a window's context, the font and the assets root, before the first Layout; false and *error when one cannot be read.
    bool PrepareLayers(Render::Context& context, const std::filesystem::path& font, const std::filesystem::path& symbols, std::string* error);
    void ReleaseLayers();
    // The last layout as layers under Root(), in the order its views are drawn, whatever kind each is; at `time` (the host's clock in seconds; none: at rest).
    void UpdateLayers(Render::LayerContext& layers, Size body, double scale, std::optional<double> time);
    Render::Layer& Root() { return root_; }
    // What asks the window for a frame, from any thread: a state another thread wrote is shown by it (Runtime::Graph::SetWake), and other
    // languages of the process.
    void SetWake(std::function<void()> wake);
    // Whether a state was written since the last Layout.
    bool Stale() const { return tree_.Graph().NeedsUpdate(); }
    // Whether a motion goes on or a state waits for the next Layout.
    bool NeedsFrame() const;
    // Seconds from the last UpdateLayers until the next frame something waits for: the caret's next blink step, or the time a control's
    // handler asked to be woken at (InputHandler::Wake); none when nothing waits.
    std::optional<double> NextBlink() const { return blink_; }
    // The menu a control asked for since the last call, its point the body's; the press that asked for it is over for the controls.
    std::optional<MenuRequest> TakeMenu();
    // The view a drag began in as it looks now; null before PrepareLayers.
    std::unique_ptr<ViewPicture> PictureOf(const Runtime::DragLift& lift, const Runtime::DragGroup& group = {}) const;
    // The caret's rectangle in the body while a text field has the focus: where an input method belongs.
    std::optional<Rect> CaretFrame() const;

private:
    void WakeIn(double seconds);
    double CaretOpacityOf(const Runtime::DrawItem& item, std::optional<double> time);

    ViewTree tree_;
    std::shared_ptr<const void> languages_;   // the watch over the process's
    std::function<Rect(Size)> frame_;
    Runtime::InputRouter router_;
    Runtime::DrawList list_;
    Point origin_{};
    Render::Layer root_;
    std::shared_ptr<ControlFonts> fonts_;
    std::unique_ptr<HostedLeaves> leaves_;   // the list's, in its order
    ControlLayers ring_;                     // the focus ring, over them
    GraphicIconLayers icons_;
    Render::Layer* edge_ = nullptr;          // the window's
    Render::Context* context_ = nullptr;
    HostingEnvironment environment_;          // the last Layout's
    std::shared_ptr<const ControlArt> art_;   // of the assets root PrepareLayers was given
    bool drawsFormBoxes_ = true;
    std::optional<double> moved_;   // when the layout's motions were last taken on, while they go on
    std::unique_ptr<ComboListLayers> comboList_;
    Size body_{}, offered_{};
    double now_ = 0.0;   // the host's clock at the last UpdateLayers
    Appearance appearance_ = Appearance::Light;
    bool active_ = true;
    std::optional<Color> accent_;   // the program's own
    SwitchScene switches_;
    // The container a pan moves, and where it began: which one is known at its first move.
    std::weak_ptr<ScrollModel> panned_;
    std::optional<Point> panBegan_;
    std::optional<std::uint64_t> panLeaf_;   // the leaf that took the pan
    std::optional<Point> panFrom_;           // where a pan began that has not moved yet
    std::optional<bool> panDown_;            // it went up or down first
    std::optional<bool> PanLeaf(const Runtime::ScrollEvent& event, double now);
    SymbolReplaces replaces_;
    std::optional<double> replaced_;   // when they were last taken on
    ScrollModel::Targets ScrollTargets() const;
    bool scrollsMove_ = false;
    DragAutoscroll dragScroll_;
    std::optional<double> blink_;
    // The caret whose blink runs: its field, the change it started at and when.
    std::uint64_t caretNode_ = 0, caretMoves_ = 0;
    double caretSince_ = 0.0;
};

} // namespace Glassier::Components
