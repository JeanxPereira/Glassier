#include "Inspector.h"

#include <GlassierApp/App.h>

#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/Text.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <set>

namespace Glassier::App {

namespace {

using Runtime::LaidView;
using Runtime::LayoutWarning;

constexpr Color kOver{0.04f, 0.52f, 1.0f, 1.0f}, kPicked{1.0f, 0.62f, 0.04f, 1.0f}, kWrong{1.0f, 0.27f, 0.23f, 1.0f}, kText{1.0f, 1.0f, 1.0f, 0.92f}, kFaint{1.0f, 1.0f, 1.0f, 0.6f};
constexpr double kPanelWidth = 340.0, kPanelMargin = 12.0;
constexpr std::size_t kWarningsShown = 4;

bool enabled = false, shownFirst = false;

//@own: a length in points, with a tenth where it has one
std::string Points(double value) {
    std::array<char, 32> text{};
    std::snprintf(text.data(), text.size(), std::abs(value - std::round(value)) < 0.05 ? "%.0f" : "%.1f", value);
    return text.data();
}

//@own: a frame drawn as its edge, over a wash of the colour
Runtime::Element Edge(const Rect& frame, const Color& color, double wash) {
    Components::ControlOverlay ring;
    ring.color = color, ring.ring = 1.0;
    Color fill = color;
    fill.a *= static_cast<float>(wash);
    return Runtime::ZStack({}, {Components::Shape(Components::ShapeKind::Rectangle, fill), Components::Shape(Components::ShapeKind::Rectangle, ring)})
        .Frame(std::max(frame.width, 1.0), std::max(frame.height, 1.0))
        .Offset(frame.x, frame.y);
}

//@own: a line of the panel, as many as its words take
Runtime::Element Line(std::string text, const Color& color, double size = 11.0) {
    Components::ControlOverlay look;
    look.text = std::move(text), look.pointSize = size, look.color = color;
    return Components::TextBlock(std::move(look));
}

//@own: whether a point is in a rectangle
bool Holds(const Rect& r, Point p) { return p.x >= r.x && p.y >= r.y && p.x < r.x + r.width && p.y < r.y + r.height; }

// What a warning is the same as another by: the kind and the types of the views it is in. The rows of a list have one.
//@own: see the comment
std::string PlaceOf(const std::vector<LaidView>& views, const LayoutWarning& warning) {
    std::string place = std::to_string(static_cast<int>(warning.kind));
    for (std::size_t at = warning.view; at != LaidView::None; at = views[at].parent) place += '/' + views[at].name;
    return place;
}

} // namespace

//@own: see the header
void ViewInspector::Enable(bool shown) { enabled = true, shownFirst = shownFirst || shown; }
//@own: see the header
bool ViewInspector::Enabled() { return enabled; }

//@own: the tree and the place in its list of a view that is still there
std::optional<std::pair<std::size_t, std::size_t>> ViewInspector::Find(const std::optional<Picked>& picked) const {
    if (!picked) return std::nullopt;
    for (std::size_t t = 0; t < seen_.size(); ++t) {
        if (seen_[t].view != picked->view) continue;
        const auto found = std::ranges::find(seen_[t].views, picked->node, &LaidView::node);
        if (found != seen_[t].views.end()) return std::pair(t, static_cast<std::size_t>(found - seen_[t].views.begin()));
    }
    return std::nullopt;
}

//@own: the smallest view there, the last drawn of two alike, of the front tree that has one: what scrolls is under an area as large as all of it
std::optional<ViewInspector::Picked> ViewInspector::At(Point point) const {
    for (std::size_t t = seen_.size(); t-- > 0;) {
        const LaidView* least = nullptr;
        for (const LaidView& v : seen_[t].views) {
            if (v.kind == LaidView::Kind::Modifier || v.hidden || !Holds(v.frame, point) || (v.viewport && !Holds(*v.viewport, point))) continue;
            if (!least || v.frame.width * v.frame.height <= least->frame.width * least->frame.height) least = &v;
        }
        if (least) return Picked{seen_[t].view, least->node};
    }
    return std::nullopt;
}

//@own: the chosen number of the chosen view
void ViewInspector::Change(double by) {
    const auto at = Find(picked_);
    if (!at) return;
    const LaidView& view = seen_[at->first].views[at->second];
    if (amount_ < view.amounts.size()) seen_[at->first].view->Adjust(view.node, amount_, view.amounts[amount_].value + by);
}

//@own: see the header
bool ViewInspector::Key(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers) {
    using enum Runtime::Key;
    if (!enabled) return false;
    const bool up = phase == Runtime::KeyPhase::Up;
    if (key == I && modifiers.control && modifiers.shift) {
        if (phase == Runtime::KeyPhase::Down) shown_ = !shown_, picked_.reset(), over_.reset();
        return true;
    }
    if (!shown_ || !picked_ || modifiers.control || modifiers.option || modifiers.system) return false;
    if (key != Escape && key != Up && key != Down && key != Left && key != Right && key != Tab) return false;
    if (up) return true;
    if (key == Escape) return picked_.reset(), true;
    if (key == Left || key == Right) return Change((key == Left ? -1.0 : 1.0) * (modifiers.shift ? 10.0 : 1.0)), true;
    const auto at = Find(picked_);
    if (!at) return picked_.reset(), true;
    const std::vector<LaidView>& views = seen_[at->first].views;
    if (key == Tab) {
        if (const std::size_t count = views[at->second].amounts.size(); count > 0) amount_ = (amount_ + 1) % count;
        return true;
    }
    // The next one that has a place of its own: a modifier has its view's.
    std::size_t to = at->second;
    if (key == Up) {
        for (to = views[to].parent; to != LaidView::None && views[to].kind == LaidView::Kind::Modifier;) to = views[to].parent;
    } else {
        std::size_t of = to;
        for (to = of + 1; to < views.size(); ++to)
            if (views[to].parent == of) {
                if (views[to].kind != LaidView::Kind::Modifier) break;
                of = to;
            }
        if (to == views.size()) to = LaidView::None;
    }
    if (to != LaidView::None) picked_->node = views[to].node, amount_ = 0;
    return true;
}

//@own: see the header
bool ViewInspector::Pointer(const Platform::PointerEvent& event) {
    using Type = Platform::PointerEvent::Type;
    if (!shown_) return false;
    pointer_ = event.position;
    over_ = event.type == Type::Leave ? std::nullopt : At(event.position);
    if (event.type == Type::Down && event.button == 0) return picked_ = over_, amount_ = 0, pressing_ = true;
    if (event.type == Type::Up && std::exchange(pressing_, false)) return true;
    return pressing_;
}

//@own: the numbers of the view picked, or under the pointer, and the warnings
Runtime::Element ViewInspector::Panel(Size body) const {
    std::vector<Runtime::Element> lines;
    const auto at = picked_ ? Find(picked_) : Find(over_);
    if (at) {
        const std::vector<LaidView>& views = seen_[at->first].views;
        const LaidView& view = views[at->second];
        const Rect& f = view.frame;
        lines.push_back(Line(Runtime::PathOf(views, at->second), kText, 12.0));
        lines.push_back(Line(Points(f.width) + " by " + Points(f.height) + " at " + Points(f.x) + ", " + Points(f.y), kText));
        if (view.parent != LaidView::None) {
            // The nearest one around it that is larger.
            std::size_t around = view.parent;
            const auto same = [&](const Rect& r) { return r.x == f.x && r.y == f.y && r.width == f.width && r.height == f.height; };
            while (views[around].parent != LaidView::None && (views[around].kind == LaidView::Kind::Modifier || same(views[around].frame))) around = views[around].parent;
            const Rect& p = views[around].frame;
            lines.push_back(Line("in " + views[around].name + ": " + Points(f.x - p.x) + " left, " + Points(f.y - p.y) + " top, " + Points(p.x + p.width - f.x - f.width) + " right, " + Points(p.y + p.height - f.y - f.height) + " bottom", kFaint));
        }
        for (std::size_t i = 0; i < view.amounts.size(); ++i)
            lines.push_back(Line(view.amounts[i].name + " " + Points(view.amounts[i].value) + (picked_ && i == amount_ ? "   \u2190 \u2192" : ""), picked_ && i == amount_ ? kPicked : kText));
    }
    std::size_t count = 0;
    for (const Seen& seen : seen_)
        for (const LayoutWarning& warning : seen.warnings)
            if (count++ < kWarningsShown) lines.push_back(Line(warning.message, kWrong));
    if (count > kWarningsShown) lines.push_back(Line("and " + std::to_string(count - kWarningsShown) + " more", kWrong));
    lines.push_back(Line(picked_ ? "\u2191 \u2193 around and inside, \u2190 \u2192 change, Shift by 10, Tab the next number, Esc lets go" : "Press a view to pick it. Control-Shift-I closes.", kFaint, 10.0));
    // On the other side of what it tells of, where that is under it.
    const bool left = pointer_.x > body.width * 0.5, top = pointer_.y > body.height * 0.5;
    const Runtime::Alignment corner{left ? Runtime::HorizontalAlignment::Leading : Runtime::HorizontalAlignment::Trailing, top ? Runtime::VerticalAlignment::Top : Runtime::VerticalAlignment::Bottom};
    return Runtime::VStack({.alignment = Runtime::HorizontalAlignment::Leading, .spacing = 4.0}, std::move(lines))
        .Padding(10.0)
        .Frame({.width = std::min(kPanelWidth, body.width - 2.0 * kPanelMargin), .alignment = Runtime::Alignment::Leading()})
        .Background(Components::Shape(Components::ShapeKind::RoundedRectangle, Color{0.11f, 0.11f, 0.12f, 0.94f}, 10.0))
        .Padding(kPanelMargin)
        .Frame(body.width, body.height, corner);
}

//@own: the edges of what is wrong, of the view under the pointer and of the one picked, and the panel
Runtime::Element ViewInspector::Picture(Size body) const {
    std::vector<Runtime::Element> edges;
    for (const Seen& seen : seen_)
        for (const LayoutWarning& warning : seen.warnings)
            for (const std::size_t view : {warning.view, warning.other})
                if (view != LaidView::None) edges.push_back(Edge(seen.views[view].frame, kWrong, 0.12));
    if (const auto over = Find(over_)) edges.push_back(Edge(seen_[over->first].views[over->second].frame, kOver, 0.0));
    if (const auto picked = Find(picked_)) edges.push_back(Edge(seen_[picked->first].views[picked->second].frame, kPicked, 0.12));
    edges.push_back(Panel(body));
    return Runtime::ZStack(Runtime::Alignment::TopLeading(), std::move(edges)).Frame(body.width, body.height, Runtime::Alignment::TopLeading());
}

//@own: see the header
bool ViewInspector::Update(Platform::WindowRenderer& renderer, const std::vector<Tree>& trees, Size body, double scale, double now, const Components::HostingEnvironment& environment,
                           const std::filesystem::path& font, const std::filesystem::path& resources, std::string* error) {
    if (!std::exchange(started_, true)) shown_ = shownFirst;
    // While something moves and nothing is shown the layout is not looked at: what it comes to is.
    if (!shown_ && std::ranges::any_of(trees, [](const Tree& tree) { return tree.view->NeedsFrame(); })) return true;
    seen_.clear();
    for (const Tree& tree : trees) {
        Seen& seen = seen_.emplace_back(tree.view, tree.view->Inspect());
        seen.warnings = Runtime::LayoutWarnings(seen.views, tree.view->Offered());
        const Point by{tree.view->Origin().x + tree.corner.x, tree.view->Origin().y + tree.corner.y};
        for (LaidView& view : seen.views) {
            view.frame.x += by.x, view.frame.y += by.y;
            if (view.viewport) view.viewport->x += by.x, view.viewport->y += by.y;
        }
        // Each once in a run of the program.
        static std::set<std::string> told;
        for (const LayoutWarning& warning : seen.warnings)
            if (told.insert(PlaceOf(seen.views, warning)).second) Log("Glassier: " + warning.message);
    }
    if (!shown_) return true;
    if (!drawn_.PrepareLayers(renderer.Context(), font, resources, error)) return false;
    Components::HostingEnvironment own = environment;
    own.safeArea = {}, own.covered = {}, own.rightToLeft = false;
    drawn_.Show(Picture(body));
    drawn_.Layout(body, own);
    drawn_.UpdateLayers(renderer.Layers(), body, scale, now);
    return true;
}

} // namespace Glassier::App
