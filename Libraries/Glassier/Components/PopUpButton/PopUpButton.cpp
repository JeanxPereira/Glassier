#include <Glassier/Components/PopUpButton.h>

#include "Components/Control/Baseline.h"

#include <Glassier/Components/ButtonBorderShape.h>
#include <Glassier/Components/GlassButtonMetrics.h>
#include <Glassier/Components/GroupedForm.h>
#include <Glassier/Components/Menu.h>
#include <Glassier/Components/PushButton.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <utility>

namespace Glassier::Components {

namespace {

// By MacSizeClass: the label's paddings, the arrows' box, the trailing padding (3.5, 2.5 from the fifth class on).
//@re D DesignLibrary sub_195DEDE00
constexpr double kLeast[8] = {4.0, 5.0, 5.0, 5.0, 10.0, 3.0, 4.0, 5.0};
//@re D DesignLibrary sub_195DEDE00
constexpr double kIdeal[8] = {8.0, 10.0, 12.0, 14.0, 18.0, 5.0, 6.0, 8.0};
//@re D DesignLibrary sub_195DEDE00
constexpr double kVertical[8] = {1.0, 3.0, 4.0, 6.0, 10.0, 1.0, 2.0, 4.0};
//@re D DesignLibrary sub_195DEE6CC
constexpr double kArrowsWidth[8] = {12.0, 16.0, 20.0, 24.0, 30.0, 11.0, 12.0, 16.0};
//@re D DesignLibrary sub_195DEE6CC
constexpr double kArrowsHeight[8] = {16.0, 20.0, 20.0, 24.0, 30.0, 12.0, 12.0, 16.0};
// The corner of the arrows' own border where it is no circle.
//@re D DesignLibrary sub_195DEE6EC
constexpr double kArrowsCorner[8] = {999.0, 999.0, 0.0, 0.0, 0.0, 2.0, 2.0, 3.0};
//@re D DesignLibrary DesignLibrary.MacPopupButton.body_getter
constexpr double kFontSize[8] = {11.0, 11.0, 13.0, 13.0, 13.0, 10.0, 11.0, 13.0};

// A pop-up button's item icon and the gap after it, as in the menu.
constexpr double kIconSide = 16.0, kIconGap = 4.0;

//@own: a class's index in the tables
std::size_t ClassOf(ControlSize size) { return static_cast<std::size_t>(MacSizeClassOf(size)); }
//@re D DesignLibrary DesignLibrary.MacPopupButton.body_getter
double Trailing(std::size_t sizeClass) { return sizeClass < 5 ? 3.5 : 2.5; }

//@own: a character of UTF-8 at `at`, which goes past it; what is not UTF-8 is taken byte by byte
char32_t NextCharacter(const std::string& text, std::size_t& at) {
    const auto byte = [&](std::size_t i) { return static_cast<unsigned char>(text[i]); };
    const unsigned char first = byte(at);
    const std::size_t more = first >= 0xF0 ? 3 : first >= 0xE0 ? 2 : first >= 0xC0 ? 1 : 0;
    if (at + more >= text.size()) return byte(at++);
    char32_t c = more == 0 ? first : first & (0x3F >> more);
    for (std::size_t i = 1; i <= more; ++i) c = c << 6 | (byte(at + i) & 0x3F);
    at += more + 1;
    return c;
}

//@own: a capital's small letter in the Latin, Greek and Cyrillic blocks
char32_t Small(char32_t c) {
    const auto in = [&](char32_t from, char32_t to) { return c >= from && c <= to; };
    if (in(U'A', U'Z') || (in(0xC0, 0xDE) && c != 0xD7) || (in(0x391, 0x3A9) && c != 0x3A2) || in(0x410, 0x42F)) return c + 32;
    if (in(0x400, 0x40F)) return c + 80;
    if (in(0x100, 0x137) || in(0x14A, 0x177) || in(0x460, 0x481) || in(0x48A, 0x4BF)) return c | 1;
    if ((in(0x139, 0x148) || in(0x179, 0x17E)) && c % 2 == 1) return c + 1;
    return c;
}

// A press or a key opens the menu; its release is the menu's.
class Input final : public Runtime::InputHandler {
public:
    // The request without its place, made when the menu opens.
    using Make = std::function<MenuRequest()>;
    //@own: an input over one description
    Input(Make make, Runtime::State<bool> open, ControlSize size, BorderShape shape, std::shared_ptr<const std::function<void(MenuRequest)>> present, bool enabled, Size ideal,
          std::shared_ptr<PopUpSearch> search)
        : make_(std::move(make)), open_(std::move(open)), size_(size), shape_(shape), present_(std::move(present)), enabled_(enabled), ideal_(ideal), search_(std::move(search)) {}

    //@own: a press opens the menu
    void OnPointer(Runtime::PointerPhase phase, Point, Size size, int, Runtime::KeyModifiers) override {
        // A view that draws its own label is told of the pointer over it.
        if (hovered && (phase == Runtime::PointerPhase::Move || phase == Runtime::PointerPhase::Leave)) hovered(phase == Runtime::PointerPhase::Move);
        if (phase == Runtime::PointerPhase::Down) Open(size, true);
    }
    // Space and the vertical arrows open it; while a search is under way they are characters of it, an arrow one that no title has.
    //@re D AppKit -[NSPopUpButtonCell keyDown:inRect:ofView:]
    bool OnKey(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers) override {
        if (phase != Runtime::KeyPhase::Down || (key != Runtime::Key::Space && key != Runtime::Key::Up && key != Runtime::Key::Down)) return false;
        if (enabled_ && !search_->typed.empty()) {
            if (key != Runtime::Key::Space) search_->typed += "\xEF\x9C\x80", search_->due.reset();
            return true;
        }
        Open(ideal_, false);
        return enabled_;
    }
    //@re D AppKit -[NSPopUpButtonCell keyDown:inRect:ofView:]
    bool OnText(const std::string& utf8) override {
        if (!enabled_ || *open_ || utf8.empty() || static_cast<unsigned char>(utf8[0]) < 0x20 || (utf8[0] == ' ' && search_->typed.empty())) return false;
        search_->typed += utf8, search_->due.reset();
        return true;
    }
    //@own: a search ends with the focus it was typed in
    void OnFocus(bool) override { *search_ = {}; }
    //@re D AppKit -[NSPopUpButtonCell _doPopupSearchString]
    std::optional<double> Wake(double now) override {
        if (search_->typed.empty()) return std::nullopt;
        if (!search_->due) search_->due = now + PopUpSearchDelay;
        if (now < *search_->due) return search_->due;
        const std::string typed = std::exchange(*search_, PopUpSearch{}).typed;
        const MenuRequest request = make_();
        std::vector<std::string> titles;
        for (const MenuItem& item : request.items) titles.push_back(item.title);
        const int at = ItemWithPartialTitle(titles, typed);
        if (at < 0) return std::nullopt;
        const MenuItem& item = request.items[static_cast<std::size_t>(at)];
        if (item.enabled && item.submenu.empty() && !item.opens && item.action) item.action();
        return std::nullopt;
    }
    bool Focusable() const override { return enabled_; }
    std::function<void(bool)> hovered;
    //@own: the border's shape
    FocusShape Focus(Size size) const override {
        const Rect frame{0.0, 0.0, size.width, size.height};
        return {frame, BorderShapeCornerRadius(shape_, size_, frame)};
    }

private:
    // A pop-up menu is at least as wide as the button, a pull-down 4 less.
    //@re D AppKit -[NSPopUpButtonCell _menuMinimumWidthForEvent:inCellFrame:ofView:]
    void Open(Size size, bool pressed) {
        if (!enabled_ || !present_ || *open_) return;
        MenuRequest request = make_();
        if (request.items.empty()) return;
        request.controlSize = size_;
        if (request.positioned) request.at = {kIdeal[ClassOf(size_)], size.height * 0.5};
        else request.below = Rect{0.0, 0.0, size.width, size.height};
        request.minWidth = std::round(std::max(size.width - (request.positioned ? 0.0 : 4.0), 1.0));
        request.owner = this;
        request.pressed = pressed;
        request.closed = [open = std::make_shared<Runtime::State<bool>>(open_)] { *open = false; };
        open_ = true;
        (*present_)(std::move(request));
    }

    Make make_;
    Runtime::State<bool> open_;
    ControlSize size_;
    BorderShape shape_;
    std::shared_ptr<const std::function<void(MenuRequest)>> present_;
    bool enabled_;
    Size ideal_;   // for a menu a key opens
    std::shared_ptr<PopUpSearch> search_;
};

//@re D AppKit -[NSPopUpButtonCell accessibilityRoleAttribute]
void Describe(const Runtime::DrawItem& item, Runtime::AccessibilityNode& node) {
    const auto& d = *static_cast<const PopUpButtonDrawing*>(item.payload.get());
    node.role = d.pullsDown ? Runtime::AccessibilityRole::MenuButton : Runtime::AccessibilityRole::PopUpButton;
    (d.pullsDown ? node.label : node.value) = d.title;
    node.enabled = d.interaction != InteractionState::Disabled, node.expanded = d.interaction == InteractionState::Pressed;
    node.press = Runtime::AccessibilityPress(item);
    node.expand = [press = node.press, open = *node.expanded](bool opens) {
        if (opens && !open) press();
    };
}

// The leaf of either button: the widest of `titles` in its paddings, then the arrows.
//@re D DesignLibrary DesignLibrary.MacPopupButton.body_getter
Runtime::Element ButtonLeaf(const std::string& title, const std::vector<std::string>& titles, bool pullsDown, const Runtime::State<bool>& open, const Runtime::State<bool>& hovered,
                            std::shared_ptr<PopUpSearch> search, Input::Make make, bool hidesIndicator = false, const MenuItem* icon = nullptr) {
    auto drawing = std::make_shared<PopUpButtonDrawing>();
    const bool enabled = Runtime::Env<IsEnabledKey>();
    drawing->title = title, drawing->pullsDown = pullsDown, drawing->hidesIndicator = hidesIndicator;
    drawing->interaction = !enabled ? InteractionState::Disabled : *open ? InteractionState::Pressed : InteractionState::Idle;
    drawing->controlSize = Runtime::Env<ControlSizeKey>();
    drawing->shape = ControlBorderShape(drawing->controlSize);
    drawing->appearance = Runtime::Env<AppearanceKey>();
    drawing->appearsActive = Runtime::Env<AppearsActiveKey>();
    const bool waits = Runtime::Env<InGroupedFormKey>() && !hidesIndicator;
    drawing->waits = waits, drawing->bordered = !waits || (enabled && (*open || (*hovered && drawing->appearsActive)));
    const std::size_t at = ClassOf(drawing->controlSize);
    std::vector<std::string> seams;
    const auto measure = Runtime::Env<LabelMeasureKey>();
    if (measure)
        for (const std::string& each : titles) {
            const Size size = measure->Measure(each, kFontSize[at], Runtime::Env<DisplayScaleKey>(), seams);
            drawing->label = {std::max(drawing->label.width, size.width), std::max(drawing->label.height, size.height)};
            if (each == title) drawing->shown = size;
        }
    if (icon && (icon->picture || !icon->symbol.empty())) drawing->icon = *icon, drawing->iconSide = std::min(kIconSide, drawing->label.height), drawing->label.width += drawing->iconSide + kIconGap;
    const double rest = kArrowsWidth[at] + Trailing(at), height = drawing->label.height + 2.0 * kVertical[at];
    const double wide = drawing->label.width + 2.0 * kIdeal[at] + rest, narrow = drawing->label.width + 2.0 * kLeast[at] + rest;
    Runtime::LeafOptions leaf;
    leaf.kind = PopUpButtonKind;
    leaf.explicitAlignment = MiddleLine(measure.get(), kFontSize[at], drawing->label.height);
    leaf.sizing = [wide, narrow, height](const Runtime::ProposedSize& proposal) {
        return Size{proposal.width ? std::clamp(*proposal.width, narrow, wide) : wide, height};
    };
    auto input = std::make_shared<Input>(std::move(make), open, drawing->controlSize, drawing->shape, Runtime::Env<MenuPresenterKey>(), enabled, Size{wide, height}, std::move(search));
    if (waits) input->hovered = [hovered](bool over) { if (*hovered != over) hovered = over; };
    leaf.input = std::move(input);
    leaf.payload = std::move(drawing);
    leaf.describe = Describe;
    return Runtime::Leaf(std::move(leaf)).Trait<Runtime::ReducedFormRowBottomKey>(true);
}

} // namespace

//@re D AppKit -[NSMenu _indexOfItemWithPartialTitle:includingHiddenItems:]
int ItemWithPartialTitle(const std::vector<std::string>& titles, const std::string& typed) {
    const auto begins = [&](const std::string& title) {
        std::size_t t = 0, i = 0;
        while (i < typed.size())
            if (t >= title.size() || Small(NextCharacter(title, t)) != Small(NextCharacter(typed, i))) return false;
        return true;
    };
    const auto found = std::ranges::find_if(titles, begins);
    return found == titles.end() ? -1 : static_cast<int>(found - titles.begin());
}

//@own: the choices as a menu with the chosen one marked, over the button's title
Runtime::Element PopUpButtonView::body() {
    const bool chosen = selection >= 0 && selection < static_cast<int>(titles.size());
    return ButtonLeaf(chosen ? titles[static_cast<std::size_t>(selection)] : std::string(), titles, false, open, hovered, *search,
                      [titles = titles, selection = selection, action = action, icons = icons, preview = preview] {
                          MenuRequest request;
                          for (std::size_t i = 0; i < titles.size(); ++i) {
                              if (titles[i].empty()) {
                                  request.items.push_back(MenuItem::Separator());
                                  continue;
                              }
                              MenuItem item;
                              item.title = titles[i];
                              if (i < icons.size()) item.symbol = icons[i].symbol, item.picture = icons[i].picture, item.pictureKey = icons[i].pictureKey;
                              item.checked = static_cast<int>(i) == selection;
                              item.action = [action, i] {
                                  if (action) action(static_cast<int>(i));
                              };
                              if (preview) item.highlight = [preview, i](bool on) { preview(on ? static_cast<int>(i) : -1); };
                              request.items.push_back(std::move(item));
                          }
                          if (!titles.empty()) request.positioned = static_cast<std::size_t>(std::clamp(selection, 0, static_cast<int>(titles.size()) - 1));
                          return request;
                      }, false, chosen && static_cast<std::size_t>(selection) < icons.size() ? &icons[static_cast<std::size_t>(selection)] : nullptr);
}

// A pull-down keeps its arrow; a pop-up with no arrow (pullsDown NO) is MacPopupButton with hidesIndicator
// (PopUpButtonBody, sub_18B61CFB8: hidesIndicator when the arrow location is 0).
//@re D DesignLibrary sub_195DBEA94
Runtime::Element MenuButtonView::body() {
    Runtime::Element button = ButtonLeaf(title, {title}, !hidesIndicator, open, hovered, *search, [items = items] {
        MenuRequest request;
        request.items = items;
        return request;
    }, hidesIndicator);
    if (std::ranges::none_of(items, [](const MenuItem& item) { return item.shortcut || !item.command.empty() || !item.submenu.empty(); })) return button;
    Runtime::Responder keys;
    keys.equivalents = [items = items](const Runtime::KeyboardShortcut& pressed) {
        const MenuItem* const item = ItemWithKeys(items, pressed);
        if (item == nullptr) return false;
        const std::function<void()> act = item->action;
        return act(), true;
    };
    return std::move(button).Responds(std::move(keys));
}

//@own: an arrowless pop-up as a Runtime element
Runtime::Element ArrowlessPopUp(std::vector<MenuItem> items) {
    MenuButtonView view{"", std::move(items)};
    view.hidesIndicator = true;
    return view;
}

//@own: a pull-down button's input over a view's own label
Runtime::Element MenuArea(std::function<std::vector<MenuItem>()> items, Runtime::State<bool> open, std::function<void(bool)> hovered) {
    const ControlSize size = Runtime::Env<ControlSizeKey>();
    auto input = std::make_shared<Input>([items = std::move(items)] {
        MenuRequest request;
        request.items = items();
        return request;
    }, std::move(open), size, ControlBorderShape(size), Runtime::Env<MenuPresenterKey>(), Runtime::Env<IsEnabledKey>(), Size{}, std::make_shared<PopUpSearch>());
    input->hovered = std::move(hovered);
    Runtime::LeafOptions leaf;
    leaf.kind = "MenuArea";
    leaf.sizing = [](const Runtime::ProposedSize& proposal) { return Size{proposal.width.value_or(0.0), proposal.height.value_or(0.0)}; };
    leaf.input = std::move(input);
    return Runtime::Leaf(std::move(leaf));
}

//@own: Menu(title) { items }
Runtime::Element MenuButton(std::string title, std::vector<MenuItem> items) { return MenuButtonView{std::move(title), std::move(items)}; }

//@own: Picker(selection:) in the menu style
Runtime::Element PopUpButton(std::vector<std::string> titles, int selection, std::function<void(int)> action, std::function<void(int)> preview) {
    return PopUpButtonView{.titles = std::move(titles), .selection = selection, .action = std::move(action), .preview = std::move(preview)};
}

// The arrows' own border shows only where the button's waits for the pointer (sub_195DEE6EC): the same fill, in a circle for the classes medium,
// large and extraLarge, else in a rounded rectangle (0x195deee18).
//@re D DesignLibrary sub_195DEDE00
void AppendPopUpButtons(Runtime::DrawSpan list, Point origin, std::vector<ControlOverlay>& parts) {
    for (const Runtime::DrawItem& item : list) {
        if (item.kind != PopUpButtonKind || item.payload == nullptr) continue;
        const ContainerCut cut(item, origin, parts);
        const auto& drawing = *static_cast<const PopUpButtonDrawing*>(item.payload.get());
        const std::size_t at = ClassOf(drawing.controlSize);
        const Rect frame{origin.x + item.frame.x, origin.y + item.frame.y, item.frame.width, item.frame.height};
        const auto border = [&](const Rect& around, double corner) {
            AppendControlFill(parts, around, corner, PushButtonFillKind(TintProminence::None, drawing.appearsActive), drawing.interaction, false, drawing.appearance);
        };
        if (drawing.bordered) border(frame, BorderShapeCornerRadius(drawing.shape, drawing.controlSize, frame));
        const Color color = PushButtonLabelColor(TintProminence::None, drawing.interaction, drawing.appearsActive, drawing.appearance);
        const double arrows = frame.x + frame.width - Trailing(at) - kArrowsWidth[at];
        ControlOverlay label;
        // A choice narrower than the widest is at the start of the border, and beside the arrows without one.
        const double inset = std::min(kIdeal[at], (arrows - frame.x - drawing.label.width) * 0.5);
        label.frame = {drawing.waits ? arrows - inset - drawing.shown.width : frame.x + inset, frame.y + (frame.height - drawing.shown.height) * 0.5,
                       drawing.shown.width, drawing.shown.height};
        label.color = color, label.text = drawing.title, label.pointSize = kFontSize[at];
        if (drawing.iconSide > 0.0) {
            ControlOverlay icon;
            icon.frame = {label.frame.x, frame.y + (frame.height - drawing.iconSide) * 0.5, drawing.iconSide, drawing.iconSide};
            label.frame.x += drawing.iconSide + kIconGap;
            icon.picture = drawing.icon.picture ? drawing.icon.picture() : nullptr, icon.pictureKey = drawing.icon.pictureKey;
            if (icon.picture == nullptr) icon.symbol = drawing.icon.symbol, icon.color = color, icon.pointSize = kFontSize[at];
            parts.push_back(std::move(icon));
        }
        parts.push_back(std::move(label));
        // MacPopupButton's indicator at opacity 0 with hidesIndicator and the border at rest (sub_195DEDE00's opacity rule).
        if (drawing.hidesIndicator) continue;
        if (!drawing.bordered) {
            const Rect box{arrows, frame.y + (frame.height - kArrowsHeight[at]) * 0.5, kArrowsWidth[at], kArrowsHeight[at]};
            const double side = std::min(box.width, box.height), half = side * 0.5;
            if (at >= 2 && at <= 4) border({box.x + (box.width - side) * 0.5, box.y + (box.height - side) * 0.5, side, side}, half);
            else border(box, std::min(kArrowsCorner[at], half));
        }
        ControlOverlay symbol;
        symbol.frame = {arrows, frame.y, kArrowsWidth[at], frame.height};
        symbol.color = color, symbol.symbol = drawing.pullsDown ? "chevron.pulldown" : "chevron.popup",
        symbol.bundle = Symbol::SymbolBundle::DesignLibrary, symbol.pointSize = kFontSize[at];
        symbol.weight = at == 3 || at == 4 ? Symbol::MediumSemiboldScalars : Symbol::SmallSemiboldScalars;
        parts.push_back(std::move(symbol));
    }
}

} // namespace Glassier::Components
