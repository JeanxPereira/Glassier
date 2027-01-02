#include "SwipeRow.h"

#include "SwipeModel.h"

#include <Glassier/Components/Button.h>
#include <Glassier/Components/ControlArt.h>
#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/LabelMeasure.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/WindowActions.h>

#include <algorithm>
#include <memory>
#include <utility>

namespace Glassier::Components {

namespace {

// The footnote's size, and the symbol's: an image view's at the large scale.
//@re D AppKit -[NSTableViewActionButton _reconfigureForSolariumIfNeeded]
constexpr double kLabelSize = 10.0;
//@re D AppKit -[NSTableViewActionButton setImage:]
constexpr double kSymbolSize = 13.0;
//@re D AppKit -[NSTableViewActionButton layoutStateForBounds:]
constexpr double kAcross = 8.0, kDown = 2.0, kLeastHeight = 20.0, kPlatter = 32.0, kUnder = 2.0;

// What a button is made of at the height of its row.
struct ButtonLayout {
    enum class Label { None, Beside, Alone, Under } label = Label::None;
    double height = 0.0;      // the platter's
    double required = 0.0;    // the button's width, with what is around the platter
};

//@re D AppKit -[NSTableViewActionButton layoutStateForBounds:]
ButtonLayout LayoutOf(const SwipeAction& action, Size label, double tallest, double rowHeight) {
    using Label = ButtonLayout::Label;
    const double room = std::max(rowHeight - 2.0 * kDown, kLeastHeight), platter = std::min(room - 2.0, kPlatter);
    const bool pictured = !action.symbol.empty(), titled = !action.title.empty();
    ButtonLayout layout{Label::None, platter, platter};
    if (pictured && titled && room >= kPlatter + kUnder + tallest) layout = {Label::Under, kPlatter, std::max(2.0 * label.width, kPlatter)};
    else if (pictured && titled) layout = {Label::Beside, platter, platter + 2.0 * label.width};
    else if (titled) layout = {Label::Alone, platter, 2.0 * label.width};
    layout.required += 2.0 * kAcross;
    return layout;
}

class SwipeInput final : public Runtime::InputHandler {
public:
    //@own: the swipe over one description of the row
    SwipeInput(std::shared_ptr<SwipeModel> model, Runtime::State<int> tick, Runtime::Binding<std::string> open, std::string id)
        : model_(std::move(model)), tick_(std::move(tick)), open_(std::move(open)), id_(std::move(id)) {}
    //@own: a press goes to what is under it
    bool Contains(Point, Size) const override { return false; }
    //@own: a finger across the row is a swipe
    bool TakesPan() const override { return true; }
    //@re D AppKit -[NSTableRowData _trackSwipeFromEvent:]
    bool OnPan(const Runtime::ScrollEvent& event, double now) override {
        using Phase = Runtime::ScrollPhase;
        if (event.phase == Phase::Began) {
            if (!model_->Begin(event.pointsX, now)) return false;
            if (open_.Get() != id_) open_.Set(id_);
        } else {
            if (event.pointsX != 0.0) model_->Move(event.pointsX, now);
            if (event.phase != Phase::Changed) model_->End(now);
        }
        tick_ = *tick_ + 1;
        return true;
    }
    //@own: a step for each frame while the row moves by itself
    std::optional<double> Wake(double now) override {
        const bool shown = model_->Shown();
        if (shown && !model_->Tracking() && open_.Get() != id_) model_->Close();
        if (!shown && !model_->Tracking() && !model_->Opening() && open_.Get() == id_) model_->Open();
        const bool moves = model_->Step(now);
        if (shown && !model_->Shown() && open_.Get() == id_) open_.Set(std::string());
        if (!moves && !std::exchange(stepped_, false)) return std::nullopt;
        stepped_ = moves;
        tick_ = *tick_ + 1;
        return now;
    }

private:
    std::shared_ptr<SwipeModel> model_;
    Runtime::State<int> tick_;
    Runtime::Binding<std::string> open_;
    std::string id_;
    bool stepped_ = false;
};

struct SwipeRowView {
    Runtime::Element row;
    std::string id;
    RowSwipes swipes;
    Runtime::Binding<std::string> open;
    double inset = 0.0;
    Runtime::State<std::shared_ptr<SwipeModel>> model = std::make_shared<SwipeModel>();
    Runtime::State<int> tick = 0;   // one more for each move
    Runtime::Element body();
};

//@re D AppKit -[NSTableViewActionButton layout]
Runtime::Element ActionButton(const SwipeAction& action, const ButtonLayout& layout, Size label, const SwipeModel::Pop& pop, double width, double height) {
    using Label = ButtonLayout::Label;
    const Appearance appearance = Runtime::Env<AppearanceKey>();
    constexpr Color White{1.0f, 1.0f, 1.0f, 1.0f};
    const auto art = Runtime::Env<ControlArtKey>();
    const std::optional<Color> system = art ? art->SystemColor(action.destructive ? "systemRedColor" : "systemBlueColor", appearance) : std::nullopt;
    const Color fill = action.tint.value_or(system.value_or(AccentColor(appearance)));
    const double platter = std::max(width - 2.0 * kAcross, 0.0);
    std::vector<Runtime::Element> on;
    if (!action.symbol.empty()) on.push_back(Runtime::Element(SymbolImage(action.symbol, kSymbolSize, White).ImageScale(ImageScale::Large)).Frame(layout.height, layout.height).ScaleEffect(pop.picture));
    if (layout.label == Label::Beside || layout.label == Label::Alone) on.push_back(TextLine(action.title, kLabelSize, White));
    Runtime::Element face = Runtime::HStack({.spacing = 0.0}, std::move(on)).FixedSize(true, true).Frame(platter, layout.height).Background(Shape(ShapeKind::Capsule, fill)).Clipped(layout.height * 0.5);
    if (layout.label == Label::Under)
        face = Runtime::VStack({.spacing = kUnder}, {std::move(face), TextLine(action.title, kLabelSize, HierarchicalColor(HierarchicalLevel::Secondary, appearance)).FixedSize(true, true).Frame(platter, label.height)});
    return std::move(face).Frame(width, height).ScaleEffect(pop.scale).Opacity(pop.opacity);
}

//@re D AppKit -[NSTableViewActionButtonsGroupView layoutActionButtons]
Runtime::Element SwipeRowView::body() {
    (void)*tick;
    const std::shared_ptr<SwipeModel> swipe = *model;
    const std::string shown = open.Get();
    const bool mirrored = Runtime::Env<Runtime::LayoutDirectionKey>() == Runtime::LayoutDirection::RightToLeft;
    // The model knows left and right.
    const std::vector<SwipeAction>&left = mirrored ? swipes.trailing : swipes.leading, &right = mirrored ? swipes.leading : swipes.trailing;
    const bool leftFull = mirrored ? swipes.trailingFull : swipes.leadingFull, rightFull = mirrored ? swipes.leadingFull : swipes.trailingFull;
    swipe->consumed = [left, right, open = open](bool leading) {
        const std::function<void()> act = (leading ? left : right).front().action;
        open.Set(std::string());
        if (act) act();
    };
    const auto measure = Runtime::Env<LabelMeasureKey>();
    const double scale = Runtime::Env<DisplayScaleKey>();
    const auto sizes = [&](const std::vector<SwipeAction>& actions) {
        std::vector<Size> labels;
        std::vector<std::string> seams;
        for (const SwipeAction& action : actions) labels.push_back(measure && !action.title.empty() ? measure->Measure(action.title, kLabelSize, scale, seams) : Size{});
        return labels;
    };
    auto input = std::make_shared<SwipeInput>(swipe, tick, open, id);
    const double offset = swipe->Offset();
    Runtime::Element over = Runtime::GeometryReader([=, leftSizes = sizes(left), rightSizes = sizes(right), inset = inset, open = open](const Runtime::GeometryProxy& proxy) {
        const Size size = proxy.GetSize();
        const double wide = std::max(size.width - 2.0 * inset, 0.0);
        const auto layouts = [&](const std::vector<SwipeAction>& actions, const std::vector<Size>& labels) {
            double tallest = 0.0;
            for (const Size& label : labels) tallest = std::max(tallest, label.height);
            std::vector<ButtonLayout> made;
            for (std::size_t i = 0; i < actions.size(); ++i) made.push_back(LayoutOf(actions[i], labels[i], tallest, size.height));
            return made;
        };
        const auto side = [](const std::vector<SwipeAction>& actions, const std::vector<ButtonLayout>& made, bool full) {
            SwipeSide one{0.0, actions.size(), full, !actions.empty() && actions.front().destructive};
            for (const ButtonLayout& layout : made) one.width += layout.required;
            return one;
        };
        const std::vector<ButtonLayout> leftMade = layouts(left, leftSizes), rightMade = layouts(right, rightSizes);
        swipe->SetGeometry(wide, side(left, leftMade, leftFull), side(right, rightMade, rightFull));
        std::vector<Runtime::Element> children;
        // While a row shows its buttons a press beside them closes it.
        if (!shown.empty()) children.push_back(PressArea([open] { open.Set(std::string()); }).Id("closes"));
        if (swipe->Shown()) {
            const bool leading = swipe->Leading();
            const std::vector<SwipeAction>& actions = leading ? left : right;
            const std::vector<ButtonLayout>& made = leading ? leftMade : rightMade;
            const std::vector<Size>& labels = leading ? leftSizes : rightSizes;
            const double group = swipe->GroupShown();
            std::vector<Runtime::Element> buttons;
            for (std::size_t i = 0; i < actions.size(); ++i) {
                const SwipeModel::Place place = swipe->ButtonAt(i);
                const double fade = i == 0 ? 1.0 : 1.0 - swipe->Consumed();
                buttons.push_back(ActionButton(actions[i], made[i], labels[i], swipe->PopOf(i), place.width, size.height)
                                      .Opacity(fade)
                                      .Overlay(TapArea([open, act = actions[i].action] {
                                          open.Set(std::string());
                                          if (act) act();
                                      }))
                                      .Accessibility({.label = actions[i].title, .role = Runtime::AccessibilityRole::Button})
                                      .Offset(leading ? place.x : group - place.x - place.width, 0.0)
                                      .Id(std::to_string(i)));
            }
            children.push_back(Runtime::ZStack(Runtime::Alignment::TopLeading(), std::move(buttons))
                                   .Frame(group, size.height, Runtime::Alignment::TopLeading())
                                   .Clipped()
                                   .Offset(leading ? inset : size.width - inset - group, 0.0)
                                   .Id("actions"));
        }
        return Runtime::ZStack(Runtime::Alignment::TopLeading(), std::move(children)).Frame(size.width, size.height, Runtime::Alignment::TopLeading()).Environment<Runtime::LayoutDirectionKey>(Runtime::LayoutDirection::LeftToRight);
    });
    return Runtime::Element(row).Offset(offset, 0.0).Overlay(std::move(over)).Overlay(Area(std::move(input)));
}

} // namespace

//@own: a row in the view that swipes it
Runtime::Element SwipingRow(Runtime::Element row, std::string id, RowSwipes swipes, Runtime::Binding<std::string> open, double inset) {
    return SwipeRowView{std::move(row), std::move(id), std::move(swipes), std::move(open), inset};
}

} // namespace Glassier::Components

namespace Glassier::Runtime {

//@re D SwiftUI View.swipeActions(edge:allowsFullSwipe:content:)
Element Element::SwipeActions(HorizontalEdge edge, std::vector<Components::SwipeAction> actions, bool allowsFullSwipe) && {
    const Components::RowSwipes* const said = TraitOf<Components::RowSwipesKey>();
    Components::RowSwipes swipes = said != nullptr ? *said : Components::RowSwipes{};
    if (edge == HorizontalEdge::Leading) swipes.leading = std::move(actions), swipes.leadingFull = allowsFullSwipe;
    else swipes.trailing = std::move(actions), swipes.trailingFull = allowsFullSwipe;
    return std::move(*this).Trait<Components::RowSwipesKey>(std::move(swipes));
}

} // namespace Glassier::Runtime
