// Addresses are UIKitCore's.
#include "PhoneSwipe.h"

#include <Glassier/Components/Button.h>
#include <Glassier/Components/ControlArt.h>
#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/Idiom.h>
#include <Glassier/Components/LabelMeasure.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/WindowActions.h>
#include <Glassier/Runtime/AnimatedValue.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <numbers>
#include <utility>

namespace Glassier::Components {

namespace {

// -[UISwipeActionDynamicPullView _interButtonPadding].
constexpr double kBetween = 10.0;
// _UISwipeActionDynamicButtonView's layout: what is left over and under the filled part, its heights, widths and corner, and the gap to its title.
constexpr double kAround = 8.0, kFace = 50.0, kTallFace = 80.0, kWideFace = 60.0, kCorner = 16.0, kGap = 4.0, kLeastFace = 30.0, kMostUniform = 100.0;
constexpr double kSymbolPoints = 18.0, kSide = 12.0, kSlidCapsule = 32.0, kSlid = 16.0;
// _UISwipeActionSpringAnimationParameters over a mass of 2, which Core Animation solves as critically damped.
constexpr double kStiffness = 100.0, kOpenStiffness = 200.0;
// SwiftUI's spring of 0.5 seconds without a bounce.
constexpr double kButtonStiffness = (2.0 * std::numbers::pi / 0.5) * (2.0 * std::numbers::pi / 0.5);
constexpr double kOpenVelocity = 50.0, kMostVelocity = 200.0;
constexpr double kLeave = 0.15;

//@re D UIKitCore -[_UISwipeHandler _currentSwipeInfoWithTargetOffset:animated:usingSpringWithStiffness:]
double Relative(double speed, double way) { return std::abs(way) > 1e-7 ? std::clamp(speed / way, 0.0, kMostVelocity) : 0.0; }

} // namespace

//@re D UIKitCore -[_UISwipeActionDynamicButtonView layoutSubviews]
std::vector<PhoneSwipeLabel> PhoneSwipeLabels(const std::vector<PhoneSwipeParts>& buttons, double rowWidth, double rowHeight) {
    using Kind = PhoneSwipeLabel::Kind;
    const double room = std::floor(rowHeight) - kAround;
    bool symbols = false, titles = false, both = false;
    double widest = 0.0, tallest = 0.0;
    for (const PhoneSwipeParts& b : buttons) {
        (b.pictured && b.titled ? both : b.titled ? titles : symbols) = true;
        if (b.titled) widest = std::max(widest, b.title.width), tallest = std::max(tallest, b.title.height);
    }
    const bool mixed = static_cast<int>(symbols) + static_cast<int>(titles) + static_cast<int>(both) > 1;
    const double face = std::min(room, titles ? kTallFace : kFace);
    const auto beside = [&](const PhoneSwipeParts& b) { return 2.0 * kSide + b.title.width + (b.pictured ? b.picture + kGap : 0.0); };
    double sum = 0.0, most = 0.0;
    for (const PhoneSwipeParts& b : buttons) {
        const double one = b.titled ? beside(b) : face == kFace ? kFace : kWideFace;
        sum += one, most = std::max(most, one);
    }
    const double count = static_cast<double>(buttons.size()), gaps = kBetween * (count + 1.0);
    const bool fits = sum + gaps <= rowWidth, fitsEven = most * count + gaps <= rowWidth;
    std::vector<PhoneSwipeLabel> made;
    for (const PhoneSwipeParts& b : buttons) {
        PhoneSwipeLabel label{.capsule = !titles};
        double even = 0.0;
        if (b.pictured && b.titled && rowHeight >= 60.0 && !mixed && room - tallest - kGap >= kLeastFace) {
            const bool whole = rowHeight >= tallest + kGap + kFace + kAround;
            label.kind = Kind::Under, label.width = std::max(b.title.width, whole ? kFace : kWideFace), even = widest;
            label.face.height = whole ? kFace : std::min(room - tallest - kGap, kFace);
        } else if (b.titled && (!b.pictured || (fits && b.title.height <= std::min(room, kFace)))) {
            label.kind = Kind::Inline, label.width = beside(b), even = fitsEven ? most : 0.0;
            label.face.height = face;
        } else {
            label.face.height = rowHeight < 58.0 || titles ? room : kFace;
            label.width = label.face.height == kFace ? kFace : kWideFace;
        }
        if (even >= label.width && !mixed && even <= kMostUniform) label.width = even;
        label.face.width = label.width;
        made.push_back(label);
    }
    return made;
}

//@own: the row as it was laid out; a side whose buttons went closes at once
void PhoneSwipeModel::SetGeometry(double row, double inset, Side leading, Side trailing) {
    row_ = row, inset_ = inset, leadingSide_ = std::move(leading), trailingSide_ = std::move(trailing);
    if (Now().widths.empty()) at_ = pastAt_ = fullAt_ = 0.0, tracking_ = confirmed_ = false, spring_.reset(), past_.reset(), full_.reset(), leaves_.reset();
}

//@re D UIKitCore -[UISwipeActionDynamicPullView openThreshold]
double PhoneSwipeModel::OpensAt() const {
    double all = kBetween * (static_cast<double>(Now().widths.size()) + 1.0);
    for (const double width : Now().widths) all += width;
    return all;
}

// A destructive one at the row's other side; another past the half, which at the leading edge is never closer than 20 to the open row's place.
//@re D UIKitCore -[UISwipeOccurrence confirmationDistanceForPrimaryActionInSwipeActionPullView:]
std::optional<double> PhoneSwipeModel::ConfirmsAt() const {
    if (!Now().full || Now().widths.empty()) return std::nullopt;
    if (Now().destructive) return row_ - (leading_ ? 64.0 : 29.0);
    const double half = row_ * 0.525;
    return std::min(leading_ ? std::max(half, OpensAt() + 20.0) : half, row_);
}

//@re D UIKitCore -[_UISwipeHandler _swipeRecognizerBegan:]
bool PhoneSwipeModel::Begin(double points, double x, double now) {
    if (leaves_) return false;
    if (at_ <= 0.0) {
        if (points == 0.0 || (points > 0.0 ? leadingSide_ : trailingSide_).widths.empty()) return false;
        leading_ = points > 0.0, way_ = 0.0;
    } else way_ = spring_ ? spring_->to : at_;
    closes_ = false, tracking_ = true, jump_ = total_ = 0.0, speed_ = {};
    speed_.Add({}, now);
    Move(points, x, now);
    return true;
}

// The row follows on a spring that has the finger's speed. Past the place where the first action is done, or the open row's without one, it goes on
// by the way's power of 0.7. A destructive one is also done by a finger at the screen's side, half the way or more there: the row goes on to it.
//@re D UIKitCore -[_UISwipeHandler _swipeRecognizerChanged:]
void PhoneSwipeModel::Move(double points, double x, double now) {
    if (!tracking_) return;
    const double out = leading_ ? points : -points;
    way_ += out, total_ += out, moved_ = now;
    speed_.Add({total_, 0.0}, now);
    const double speed = speed_.Velocity().x;
    const std::optional<double> confirm = ConfirmsAt();
    double to = way_ + jump_;
    bool confirmed = confirm && to >= *confirm;
    if (confirm && !confirmed && Now().destructive) {
        const double screen = row_ + 2.0 * inset_, at = x + inset_, side = screen >= 414.0 ? 90.0 : screen == 375.0 ? 75.0 : 50.0;
        const double share = std::min(std::max(screen >= 414.0 ? 0.5 : 0.66, std::abs(speed) / 2500.0), screen >= 414.0 ? 0.75 : 0.8);
        if ((leading_ ? at > screen - side : at < side) && to > *confirm * share) {
            confirmed = true;
            if (jump_ == 0.0) jump_ = *confirm - to, to = *confirm;
        }
    }
    if (confirmed != confirmed_) confirmed_ = confirmed, full_ = SwipeSpring{fullAt_, confirmed ? 1.0 : 0.0, kButtonStiffness, 0.0, now};
    if (const double end = confirm.value_or(OpensAt()); to > end) to = end + std::pow(to - end, 0.7);
    GoTo(std::max(to, 0.0), kStiffness, speed, now);
}

//@re D UIKitCore -[_UISwipeHandler _swipeRecognizerEnded:wasCancelled:]
void PhoneSwipeModel::End(double now) {
    if (!tracking_) return;
    tracking_ = false;
    if (confirmed_) {
        if (Now().destructive) return static_cast<void>(leaves_ = Leaving{at_, now});
        GoTo(0.0, kStiffness, 0.0, now);
        if (consumed) consumed(leading_);
        return;
    }
    // A finger that rested before it left has no speed.
    constexpr double kRested = 0.1;
    const double speed = now - moved_ > kRested ? 0.0 : speed_.Velocity().x, open = OpensAt();
    const bool opens = std::abs(speed) <= kOpenVelocity ? way_ > open * 0.5 : speed > 0.0;
    GoTo(opens ? open : 0.0, kStiffness, speed, now);
}

//@re D UIKitCore +[_UISwipeAnimationFactory animatorForMoveWithOccurrence:]
void PhoneSwipeModel::GoTo(double to, double stiffness, double speed, double now) { spring_ = SwipeSpring{at_, to, stiffness, Relative(speed, to - at_), now}; }

//@own: what moves by itself taken to a time
bool PhoneSwipeModel::Step(double now) {
    if (std::exchange(opens_, false) && !tracking_ && !leaves_ && at_ <= 0.0 && !trailingSide_.widths.empty()) leading_ = false, GoTo(OpensAt(), kOpenStiffness, 0.0, now);
    if (std::exchange(closes_, false) && !tracking_ && !leaves_ && at_ > 0.0 && (!spring_ || spring_->to != 0.0)) GoTo(0.0, kStiffness, 0.0, now);
    if (spring_) {
        const SwipeSpring spring = *spring_;
        const bool over = spring.Over(now);
        if (over) spring_.reset();
        at_ = over ? spring.to : std::max(spring.At(now), 0.0);
        if (over && spring.to == 0.0 && !tracking_) fullAt_ = pastAt_ = 0.0, confirmed_ = false, full_.reset(), past_.reset();
    }
    if (const double past = at_ > OpensAt() && Now().full ? 1.0 : 0.0; past != (past_ ? past_->to : pastAt_)) past_ = SwipeSpring{pastAt_, past, kButtonStiffness, 0.0, now};
    const auto follow = [&](std::optional<SwipeSpring>& spring, double& value) {
        if (!spring) return;
        value = std::clamp(spring->At(now), 0.0, 1.0);
        if (spring->Over(now)) value = spring->to, spring.reset();
    };
    follow(past_, pastAt_), follow(full_, fullAt_);
    if (leaves_) {
        const double part = std::clamp((now - leaves_->since) / kLeave, 0.0, 1.0);
        at_ = leaves_->from + (std::max(row_, leaves_->from) - leaves_->from) * Runtime::TimingCubic::Through(0.0, 0.0, 0.58, 1.0).At(part);
        if (part >= 1.0) {
            leaves_.reset(), closes_ = true;
            if (consumed) consumed(leading_);
        }
    }
    return spring_ || past_ || full_ || leaves_ || closes_;
}

// Each button grows in its place as the row uncovers it, and is not seen before it is at 0.3. Past the open row's place the first takes the room, or
// with nothing to do there they go apart.
//@re D UIKitCore -[UISwipeActionDynamicPullView _moveToOffset:animator:interactive:duration:bounce:blendDuration:animated:]
PhoneSwipeModel::Button PhoneSwipeModel::ButtonAt(std::size_t button) const {
    const std::vector<double>& widths = Now().widths;
    const double open = OpensAt(), gaps = kBetween * static_cast<double>(button + 1);
    double before = 0.0;
    for (std::size_t i = 0; i < button; ++i) before += widths[i];
    Button made{before + gaps, widths[button]};
    if (at_ <= open) {
        const double end = made.x + made.width + kBetween, start = end - made.width + 2.0 * kBetween;
        made.scale = at_ >= end ? 1.0 : std::clamp((at_ - start) / std::max(end - start, 1.0), 0.0, 1.0);
        made.opacity = made.scale < 0.3 ? 0.0 : made.scale;
    } else if (!Now().full) {
        const double by = at_ / open;
        made.x = before * by + gaps * std::min(by, 1.1) + made.width * (by - 1.0) * 0.5;
    } else {
        const bool whole = !Now().destructive;
        const double grown = at_ - open;
        if (button == 0) {
            const double all = std::max(at_ - 2.0 * kBetween, widths[0]), shared = widths[0] + grown;
            made.width = whole ? shared + (all - shared) * fullAt_ : shared;
            made.slid = whole ? 0.0 : fullAt_;
        } else {
            const double dimmed = 1.0 - 0.7 * std::min(at_ / std::max(ConfirmsAt().value_or(at_), 1.0), 1.0);
            made.x += grown;
            made.opacity = 1.0 + (dimmed - 1.0) * pastAt_;
            if (whole) made.opacity *= 1.0 - fullAt_, made.scale = 1.0 - fullAt_;
        }
    }
    return made;
}

namespace {

class SwipeInput final : public Runtime::InputHandler {
public:
    //@own: the swipe over one description of the row
    SwipeInput(std::shared_ptr<PhoneSwipeModel> model, Runtime::State<int> tick, Runtime::Binding<std::string> open, std::string id)
        : model_(std::move(model)), tick_(std::move(tick)), open_(std::move(open)), id_(std::move(id)) {}
    //@own: a press goes to what is under it
    bool Contains(Point, Size) const override { return false; }
    //@own: a finger across the row is a swipe
    bool TakesPan() const override { return true; }
    //@re D UIKitCore -[_UISwipeHandler _swipeRecognizerDidRecognize:]
    bool OnPan(const Runtime::ScrollEvent& event, double now) override {
        using Phase = Runtime::ScrollPhase;
        if (event.phase == Phase::Began) {
            if (!model_->Begin(event.pointsX, event.position.x, now)) return false;
            if (open_.Get() != id_) open_.Set(id_);
        } else {
            if (event.pointsX != 0.0) model_->Move(event.pointsX, event.position.x, now);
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
        if (shown && !model_->Shown() && !model_->Tracking() && open_.Get() == id_) open_.Set(std::string());
        if (!moves && !std::exchange(stepped_, false)) return std::nullopt;
        stepped_ = moves;
        tick_ = *tick_ + 1;
        return now;
    }

private:
    std::shared_ptr<PhoneSwipeModel> model_;
    Runtime::State<int> tick_;
    Runtime::Binding<std::string> open_;
    std::string id_;
    bool stepped_ = false;
};

struct PhoneSwipeRowView {
    Runtime::Element row;
    std::string id;
    RowSwipes swipes;
    Runtime::Binding<std::string> open;
    double inset = 0.0;
    Runtime::State<std::shared_ptr<PhoneSwipeModel>> model = std::make_shared<PhoneSwipeModel>();
    Runtime::State<int> tick = 0;   // one more for each move
    Runtime::Element body();
};

struct Sizes {
    double title = 13.0, under = 13.0;   // a title in its button, and one under it
};

//@re D UIKitCore +[_UISwipeActionDynamicButtonView defaultButtonConfiguration]
Runtime::Element ActionButton(const SwipeAction& action, const PhoneSwipeLabel& label, const PhoneSwipeModel::Button& button, const Sizes& sizes, double underHeight, double height, bool leading) {
    using Kind = PhoneSwipeLabel::Kind;
    const Appearance appearance = Runtime::Env<AppearanceKey>();
    constexpr Color White{1.0f, 1.0f, 1.0f, 1.0f};
    const auto art = Runtime::Env<ControlArtKey>();
    const Color gray = appearance == Appearance::Dark ? Color{72.0f / 255.0f, 72.0f / 255.0f, 74.0f / 255.0f, 1.0f} : Color{199.0f / 255.0f, 199.0f / 255.0f, 204.0f / 255.0f, 1.0f};
    const std::optional<Color> red = art && action.destructive ? art->SystemColor("systemRedColor", appearance) : std::nullopt;
    const Color fill = action.tint.value_or(red.value_or(gray));
    std::vector<Runtime::Element> on;
    if (!action.symbol.empty()) on.push_back(Runtime::Element(SymbolImage(action.symbol, label.kind == Kind::Inline ? sizes.title : kSymbolPoints, White).ImageScale(ImageScale::Medium)).Id("picture"));
    if (label.kind == Kind::Inline) on.push_back(TextLine(action.title, sizes.title, White).Id("title"));
    // As the row goes its picture is at the row's side.
    const double slid = std::max((button.width - label.width) * 0.5 - (label.capsule ? kSlidCapsule : kSlid) + kSide, 0.0) * button.slid;
    Runtime::Element face = Runtime::HStack({.spacing = kGap}, std::move(on)).FixedSize(true, true).Offset(leading ? slid : -slid, 0.0).Frame(button.width, label.face.height)
                                .Background(label.capsule ? Shape(ShapeKind::Capsule, fill) : Shape(ShapeKind::RoundedRectangle, fill, kCorner));
    if (label.kind == Kind::Under)
        face = Runtime::VStack({.spacing = kGap}, {std::move(face), TextLine(action.title, sizes.under, HierarchicalColor(HierarchicalLevel::Secondary, appearance)).FixedSize(true, true).Frame(button.width, underHeight, Runtime::Alignment::Top()).Opacity(1.0 - button.slid)});
    return std::move(face).Frame(button.width, height).ScaleEffect(button.scale).Opacity(button.opacity);
}

//@re D UIKitCore -[UISwipeActionDynamicPullView prepareButtons]
Runtime::Element PhoneSwipeRowView::body() {
    (void)*tick;
    const std::shared_ptr<PhoneSwipeModel> swipe = *model;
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
    const DynamicTypeSize type = Runtime::Env<DynamicTypeSizeKey>();
    const Sizes sizes{TextStyleSize(TextStyle::Footnote, InterfaceIdiom::Phone, std::min(type, DynamicTypeSize::XXLarge)), TextStyleSize(TextStyle::Footnote, InterfaceIdiom::Phone, std::min(type, DynamicTypeSize::XLarge))};
    const auto parts = [&](const std::vector<SwipeAction>& actions) {
        std::vector<PhoneSwipeParts> made;
        std::vector<std::string> seams;
        for (const SwipeAction& action : actions) {
            PhoneSwipeParts one{!action.symbol.empty(), !action.title.empty()};
            if (measure && one.titled) one.title = measure->Measure(action.title, sizes.title, scale, seams);
            if (measure && one.pictured) one.picture = measure->MeasureSymbol(action.symbol, sizes.title, scale, seams).value_or(Size{}).width;
            made.push_back(one);
        }
        return made;
    };
    auto input = std::make_shared<SwipeInput>(swipe, tick, open, id);
    const double offset = swipe->Offset();
    Runtime::Element under = Runtime::GeometryReader([=, leftParts = parts(left), rightParts = parts(right), inset = inset, open = open](const Runtime::GeometryProxy& proxy) {
        const Size size = proxy.GetSize();
        const std::vector<PhoneSwipeLabel> leftMade = PhoneSwipeLabels(leftParts, size.width, size.height), rightMade = PhoneSwipeLabels(rightParts, size.width, size.height);
        const auto side = [](const std::vector<SwipeAction>& actions, const std::vector<PhoneSwipeLabel>& made, bool full) {
            PhoneSwipeModel::Side one{{}, full, !actions.empty() && actions.front().destructive};
            for (const PhoneSwipeLabel& label : made) one.widths.push_back(label.width);
            return one;
        };
        swipe->SetGeometry(size.width, inset, side(left, leftMade, leftFull), side(right, rightMade, rightFull));
        std::vector<Runtime::Element> children;
        // While a row shows its buttons a press beside them closes it.
        if (!shown.empty()) children.push_back(PressArea([open] { open.Set(std::string()); }).Id("closes"));
        if (swipe->Shown()) {
            const bool leading = swipe->Leading();
            const std::vector<SwipeAction>& actions = leading ? left : right;
            const std::vector<PhoneSwipeLabel>& made = leading ? leftMade : rightMade;
            double tallest = 0.0;
            for (const PhoneSwipeParts& one : leading ? leftParts : rightParts) tallest = std::max(tallest, one.title.height);
            for (std::size_t i = 0; i < actions.size(); ++i) {
                const PhoneSwipeModel::Button button = swipe->ButtonAt(i);
                children.push_back(ActionButton(actions[i], made[i], button, sizes, tallest, size.height, leading)
                                       .Overlay(TapArea([open, act = actions[i].action] {
                                           open.Set(std::string());
                                           if (act) act();
                                       }))
                                       .Accessibility({.label = actions[i].title, .role = Runtime::AccessibilityRole::Button})
                                       .Offset(leading ? button.x : size.width - button.x - button.width, 0.0)
                                       .Id("action" + std::to_string(i)));
            }
        }
        return Runtime::ZStack(Runtime::Alignment::TopLeading(), std::move(children)).Frame(size.width, size.height, Runtime::Alignment::TopLeading()).Environment<Runtime::LayoutDirectionKey>(Runtime::LayoutDirection::LeftToRight);
    });
    return Runtime::Element(row).Offset(offset, 0.0).Overlay(std::move(under)).Overlay(Area(std::move(input)));
}

} // namespace

//@own: a row in the view that swipes it
Runtime::Element PhoneSwipingRow(Runtime::Element row, std::string id, RowSwipes swipes, Runtime::Binding<std::string> open, double inset) {
    return PhoneSwipeRowView{std::move(row), std::move(id), std::move(swipes), std::move(open), inset};
}

} // namespace Glassier::Components
