#include <Glassier/Components/TabView.h>

#include <Glassier/Components/ControlArt.h>

#include <Glassier/Asset/Catalog.h>
#include <Glassier/Components/ButtonBorderShape.h>
#include <Glassier/Components/ColorPanel.h>
#include <Glassier/Components/SegmentedControl.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace Glassier::Components {

namespace {

//@re D AppKit -[NSTabView _themeContentRect]
bool Small(ControlSize size) { return size == ControlSize::Small; }
//@re D AppKit -[NSTabView _themeContentRect]
bool Mini(ControlSize size) { return size == ControlSize::Mini; }

} // namespace

//@re D AppKit -[NSTabView _themeContentRect]
double TabStripHeight(ControlSize controlSize) {
    if (Mini(controlSize)) return 15.0 + 4.0;
    if (Small(controlSize)) return 20.0 + 6.0 - 1.0;
    return 24.0 + 8.0 + 1.0;
}

//@re D AppKit -[NSTabView _themeContentRect]
Rect TabContentRect(const Rect& bounds, ControlSize controlSize, bool hasTabs) {
    const double top = hasTabs ? TabStripHeight(controlSize) : 7.0;
    return {bounds.x + 10.0, bounds.y + top, bounds.width - 20.0, bounds.height - top - 13.0};
}

//@re D AppKit -[NSTabView _bezelLayerFrame]
Rect TabBezelFrame(const Rect& bounds, ControlSize controlSize, bool hasTabs) {
    Rect r = bounds;
    if (hasTabs) {
        const double d = Mini(controlSize) ? 8.0 : Small(controlSize) ? 10.0 : 14.0;
        r = {bounds.x + 4.0, bounds.y + d, bounds.width - 8.0, bounds.height - d - 6.0};
    }
    return {r.x + 3.0, r.y + 2.0, r.width - 6.0, r.height - 6.0};
}

//@re D AppKit -[NSTabView _tabViewButtonFrame]
Rect TabHeaderFrame(const Rect& bounds, const Rect& content, Size header, double scale) {
    const double stripWidth = bounds.width - 22.0, stripHeight = content.y - bounds.y;
    const double w = std::min(header.width, stripWidth);
    const double x = bounds.x + 11.0 + (stripWidth - w) * 0.5, y = bounds.y + (stripHeight - header.height) * 0.5;
    const auto nearest = [scale](double v) { return std::round(v * scale) / scale; };
    const double left = nearest(x), top = nearest(y);
    return {left, top, nearest(x + w) - left, nearest(y + header.height) - top};
}

//@re D AppKit -[NSTabView _findPreviousNextTab:loop:invertForR2L:startingAtTabItem:]
std::optional<int> TabStep(int from, int delta, int count, bool rightToLeft, const std::function<bool(int)>& selectable) {
    if (count < 2 || from < 0 || from >= count) return std::nullopt;
    if (rightToLeft) delta = -delta;
    int i = from;
    for (int n = 0; n < count; ++n) {
        i = (i + delta + count) % count;
        if (!selectable || selectable(i)) return i;
    }
    return std::nullopt;
}

//@re D AppKit -[NSTabView _keyboardNavigateToTabAtIndex:]
void TabKeyboardFocus(TabKeyboard& keyboard, int index, double now, bool enhancedUserInterface) {
    keyboard.focused = index;
    keyboard.due = enhancedUserInterface ? std::nullopt : std::optional<double>(now + TabKeyboardSelectDelay);
}

//@re D AppKit -[NSTabView _keyboardNavigateDoSelectOfFocusItem:]
std::optional<int> TabKeyboardDue(TabKeyboard& keyboard, int selected, double now) {
    if (!keyboard.due || now < *keyboard.due) return std::nullopt;
    keyboard.due.reset();
    if (keyboard.focused < 0 || keyboard.focused == selected) return std::nullopt;
    return keyboard.focused;
}

namespace {

// The keyboard's focus item, kept across descriptions; `armed` a move whose 0.5 s starts at the next frame's time.
struct KeyState {
    TabKeyboard keyboard;
    bool armed = false;
    int key = -1;   // the header's key segment, set by the arrows (its value before the first is not read)
};

// The tab view as the first responder: the arrows move the focus item (moveLeft:, moveRight:) and the header's key segment, and the
// selection follows after the delay. The ring is the key segment's own (_shouldShowFirstResponderForCell: YES).
class BoxInput final : public Runtime::InputHandler {
public:
    //@own: the tab view's keys at its drawing
    BoxInput(std::shared_ptr<KeyState> state, int count, int selected, std::function<void(int)> action, std::shared_ptr<const TabPaneDrawing> pane)
        : state_(std::move(state)), count_(count), selected_(selected), action_(std::move(action)), pane_(std::move(pane)) {}

    //@re D AppKit -[NSTabView moveRight:]
    bool OnKey(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers) override {
        if (phase == Runtime::KeyPhase::Up || (key != Runtime::Key::Left && key != Runtime::Key::Right)) return false;
        const int from = state_->keyboard.focused >= 0 ? state_->keyboard.focused : selected_;
        const std::optional<int> next = TabStep(from, key == Runtime::Key::Right ? 1 : -1, count_, false);
        if (!next) return true;
        state_->keyboard.focused = *next;
        state_->key = *next;
        state_->armed = true;
        return true;
    }

    //@re D AppKit -[NSTabView _keyboardNavigateDoSelectOfFocusItem:]
    std::optional<double> Wake(double now) override {
        if (state_->armed) TabKeyboardFocus(state_->keyboard, state_->keyboard.focused, now), state_->armed = false;
        if (const std::optional<int> pick = TabKeyboardDue(state_->keyboard, selected_, now)) {
            state_->keyboard.focused = -1;
            if (action_) action_(*pick);
        }
        return state_->keyboard.due;
    }

    bool Focusable() const override { return count_ > 0; }
    // The ring is the segmented control's (designatedFocusRingView): its key segment's focusEffect shape alone (sub_195E1F3C0), in
    // navigation all four corners at SegmentFocusRadius whatever the segment. Before the arrows move it the key segment is not read
    // (NSSegmentedCell's initial keySegment): no ring then (seam TabKeySegment).
    //@re D DesignLibrary sub_195E1F3C0
    FocusShape Focus(Size) const override {
        const std::vector<double>& widths = *pane_->segments;
        if (state_->key < 0 || !pane_->header || state_->key >= static_cast<int>(widths.size())) return {};
        double x = pane_->header->x;
        for (int i = 0; i < state_->key; ++i) x += widths[static_cast<std::size_t>(i)];
        const Rect segment{x, pane_->header->y, widths[static_cast<std::size_t>(state_->key)], pane_->header->height};
        const ControlSize size = pane_->controlSize;
        return {segment, SegmentFocusRadius(pane_->shape, size, MacSizeClassOf(size), true, segment)};
    }

private:
    std::shared_ptr<KeyState> state_;
    int count_, selected_;
    std::function<void(int)> action_;
    std::shared_ptr<const TabPaneDrawing> pane_;
};

struct TabViewBody {
    std::vector<std::string> titles;
    int selected = -1;
    std::function<void(int)> action;
    Runtime::Element content;
    Runtime::State<std::shared_ptr<KeyState>> keys = std::make_shared<KeyState>();
    Runtime::Element body();
};

} // namespace

//@own: one rendition of the pane's art as a picture
std::shared_ptr<const Image> TabPanePicture(const Asset::Catalog& catalog, std::uint16_t scale, std::string* error) {
    const Asset::Attribute key[] = {{Asset::kElement, 21}, {Asset::kPart, 22}, {14, 0}, {Asset::kScale, scale}};
    Asset::Bitmap bitmap;
    if (!catalog.Pixels(key, &bitmap, error)) return nullptr;
    Image image = Asset::BitmapImage(bitmap);
    if (image.width == 0) return nullptr;
    return std::make_shared<const Image>(std::move(image));
}

//@re D CoreUI CUICoreThemeRenderer::DrawTabPane
std::shared_ptr<const TabPaneArt> LoadTabPaneArt(const Asset::Catalog& aqua, const Asset::Catalog& darkAqua, std::string* error) {
    auto art = std::make_shared<TabPaneArt>();
    for (std::uint16_t s = 1; s <= 2; ++s) {
        art->light[s - 1] = TabPanePicture(aqua, s, error);
        art->dark[s - 1] = TabPanePicture(darkAqua, s, error);
        if (!art->light[s - 1] || !art->dark[s - 1]) return nullptr;
    }
    return art;
}

//@re D CoreUI CUICoreThemeRenderer::DrawTabPane
Rect TabPaneCenter(double scale) {
    if (scale >= 2.0) return {8.0 / 24.0, 8.0 / 18.0, 8.0 / 24.0, 2.0 / 18.0};
    return {4.0 / 16.0, 4.0 / 9.0, 8.0 / 16.0, 1.0 / 9.0};
}

// The box below (zPosition -1), the selected item's view at contentRect, the header over both. The layout writes the header's frame, in
// the box's coordinates, into the box's drawing: the cut follows it.
//@re D AppKit -[NSTabView _layoutSegmentedControl]
Runtime::Element TabViewBody::body() {
    const ControlSize size = Runtime::Env<ControlSizeKey>();
    const double scale = Runtime::Env<DisplayScaleKey>();
    const bool hasTabs = !titles.empty();
    auto pane = std::make_shared<TabPaneDrawing>();
    pane->controlSize = size, pane->shape = ControlBorderShape(size), pane->appearance = Runtime::Env<AppearanceKey>();
    if (const auto art = Runtime::Env<ControlArtKey>()) pane->art = art->TabPane();
    Runtime::LeafOptions leaf;
    leaf.kind = TabPaneKind;
    leaf.sizing = [](const Runtime::ProposedSize& p) { return Size{p.width.value_or(0.0), p.height.value_or(0.0)}; };
    leaf.input = std::make_shared<BoxInput>(*keys, static_cast<int>(titles.size()), selected, action, pane);
    leaf.payload = pane;
    std::vector<Runtime::Element> children{Runtime::Leaf(std::move(leaf)), content};
    if (hasTabs) children.push_back(Runtime::Element(SegmentedControlView{titles, selected, action, SegmentedControlMorphology::Navigation, false, pane->segments}));
    auto rects = [pane, size, scale, hasTabs](Size bounds, std::span<Runtime::LayoutChild* const> placed) {
        const Rect b{0.0, 0.0, bounds.width, bounds.height};
        const Rect content = TabContentRect(b, size, hasTabs);
        const Rect box = TabBezelFrame(b, size, hasTabs);
        std::vector<Rect> out{box, content};
        pane->header.reset();
        if (hasTabs) {
            const Rect at = TabHeaderFrame(b, content, placed[2]->SizeThatFits({}), scale);
            pane->header = Rect{at.x - box.x, at.y - box.y, at.width, at.height};
            pane->headerRadius = BorderShapeCornerRadius(pane->shape, size, at);
            out.push_back(at);
        }
        return out;
    };
    return Runtime::CustomLayout(std::make_shared<ColorPanelRects>(rects), std::move(children)).AccessibilityElement(Runtime::AccessibilityChildren::Contain);
}

//@own: a tab view as a Runtime element
Runtime::Element TabView(std::vector<std::string> titles, int selected, std::function<void(int)> action, Runtime::Element content) {
    return TabViewBody{std::move(titles), selected, std::move(action), std::move(content)};
}

// _addAndUpdateBezelLayerIfNeeded: the bezel layer and, with tabs, its "NSTabViewBezel-mask" sublayer under destOut. The bezel is the
// TabPane facet drawn into 12 x 12 points with contentsCenter (5/12, 5/12, 1/6, 1/6) (_updateBackgroundBezelLayerIfRequired): the art's
// 4-point corners are kept and its stretch cells are one value, so the art nine-sliced at its own slices gives the same pixels. The mask
// is the header's interaction path filled with the context's default (opaque) colour at the header's frame (the Aquaduck
// _drawBackgroundWithFrame:inView:): the background's continuous rounded rectangle.
//@re D AppKit -[NSTabView _addAndUpdateBezelLayerIfNeeded]
void AppendTabPanes(Runtime::DrawSpan list, Point origin, double scale, std::vector<ControlOverlay>& parts) {
    for (const Runtime::DrawItem& item : list) {
        if (item.kind != TabPaneKind || item.payload == nullptr) continue;
        const ContainerCut cut(item, origin, parts);
        const auto& d = *static_cast<const TabPaneDrawing*>(item.payload.get());
        if (!d.art) continue;
        const int at = scale >= 2.0 ? 1 : 0;
        ControlOverlay box;
        box.frame = {origin.x + item.frame.x, origin.y + item.frame.y, item.frame.width, item.frame.height};
        box.picture = d.appearance == Appearance::Dark ? d.art->dark[at] : d.art->light[at];
        box.pictureKey = std::string("tabpane") + (d.appearance == Appearance::Dark ? "d" : "l") + std::to_string(at);
        box.center = TabPaneCenter(scale);
        if (d.header) box.cut = ControlCut{*d.header, d.headerRadius, true};
        parts.push_back(std::move(box));
    }
}

} // namespace Glassier::Components
