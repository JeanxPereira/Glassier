// Addresses are UIKitCore's.
#include "PhoneStage.h"

#include "PhoneControl.h"

#include <Glassier/Components/ButtonBorderShape.h>
#include <Glassier/Components/ControlArt.h>
#include <Glassier/Components/Font.h>
#include <Glassier/Components/GlassEffect.h>
#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/Idiom.h>
#include <Glassier/Components/LabelMeasure.h>
#include <Glassier/Components/Paragraph.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/Text.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <utility>

namespace Glassier::Components {

namespace {

// UIAlertControllerVisualStyleAlert's maximumWidth (185967288), and the action sheet's (185b24680).
constexpr double kAlertWidth = 320.0, kMenuWidth = 240.0;
// _labelHorizontalInsets (185af4238), and the margins of the two texts.
constexpr double kTextSide = 30.0, kAboveTitle = 18.0, kTextGap = 8.0;
// What of a line of the system's font is under its baseline, in parts of its size (the font's hhea).
constexpr double kDescent = 494.0 / 2048.0;
// UIInterfaceActionConcreteVisualStyle_iOS: actionSequenceEdgeInsets (184ffa2b4), actionSpacingForGroupViewState: (184ffa28c), minimumActionContentSize
// (184ffadd8), contentMargin (184ffa1e0), contentCornerRadius (184ffa1b4).
constexpr double kButtonsInset = 16.0, kButtonGap = 8.0, kButtonHeight = 48.0, kButtonMargin = 12.0, kCorner = 34.0;

// One button: a capsule of the tertiary fill under its title.
//@re D UIKitCore -[UIInterfaceActionConcreteVisualStyle_iOS actionTitleLabelColorForViewState:]
struct ActionRow {
    AlertButton button;
    std::function<void()> ended;
    Runtime::State<bool> pressed = false;
    //@re D UIKitCore -[UIInterfaceActionConcreteVisualStyle_iOS actionTitleLabelColorForViewState:]
    Runtime::Element body() const {
        using namespace Runtime;
        const Appearance appearance = Env<AppearanceKey>();
        Color color = HierarchicalColor(button.disabled ? HierarchicalLevel::Tertiary : HierarchicalLevel::Primary, appearance);
        if (const auto art = Env<ControlArtKey>(); art && !button.disabled && button.role == AlertButtonRole::Destructive) color = art->SystemColor("systemRedColor", appearance).value_or(color);
        FlexFrameOptions wide;
        wide.maxWidth = std::numeric_limits<double>::infinity(), wide.minHeight = kButtonHeight;
        const auto told = [state = std::make_shared<State<bool>>(pressed)](bool now) {
            if (**state != now) *state = now;
        };
        Element row = Text(button.title).Font(Font::Body()).FontWeight(FontWeight::Medium).ForegroundStyle(color).MultilineTextAlignment(TextAlignment::Center)
                          .Padding(EdgeInsets{kButtonMargin, kButtonMargin, kButtonMargin, kButtonMargin}).Frame(wide)
                          .Background(Shape(ShapeKind::Capsule, PhoneSystemColor(PhoneColor::TertiarySystemFill, appearance)));
        if (!button.disabled)
            row = std::move(row).Opacity(*pressed ? 0.5 : 1.0).Overlay(TapArea([act = button.action, ended = ended] {
                if (act) act();
                ended();
            }, told));
        return std::move(row).Accessibility({.label = button.title, .role = AccessibilityRole::Button, .children = AccessibilityChildren::Ignore, .enabled = !button.disabled});
    }
};

struct DialogView {
    AlertContent content;
    bool menu = false;
    std::function<void()> ended;

    //@re D UIKitCore -[UIAlertControllerVisualStyleAlert marginAboveTitleLabelFirstBaseline]
    Runtime::Element body() const {
        using namespace Runtime;
        const double width = menu ? kMenuWidth : kAlertWidth, column = width - 2.0 * kTextSide;
        const auto measure = Env<LabelMeasureKey>();
        const double scale = Env<DisplayScaleKey>();
        // A title without a message under it is the body's.
        const TextStyle titled = content.informative.empty() ? TextStyle::Body : TextStyle::Headline, said = content.message.empty() ? TextStyle::Body : TextStyle::Subheadline;
        const auto lines = [&](const std::string& text, TextStyle style, FontWeight weight) -> std::size_t {
            if (text.empty() || !measure) return 0;
            const double wide = measure->MeasureIn(text, TextStyleSize(style, InterfaceIdiom::Phone, Env<DynamicTypeSizeKey>()), {.weight = weight}, scale).width;
            return wide <= column ? 1 : 2;
        };
        // _updateTextAlignmentAfterLayout (18543c81c): one text of one line is in the middle.
        const bool both = !content.message.empty() && !content.informative.empty();
        const bool centred = !both && lines(content.message, titled, FontWeight::Semibold) <= 1 && lines(content.informative, said, FontWeight::Regular) <= 1;
        const TextAlignment alignment = centred ? TextAlignment::Center : TextAlignment::Leading;
        FlexFrameOptions wide;
        wide.minWidth = wide.maxWidth = column, wide.alignment = centred ? Alignment::Center() : Alignment::Leading();
        std::vector<Element> rows;
        if (!content.message.empty()) rows.push_back(Text(content.message).Font(titled == TextStyle::Body ? Font::Body() : Font::Headline()).MultilineTextAlignment(alignment).Frame(wide).AccessibilityAddTraits(AccessibilityTraits::IsHeader).Id("title"));
        if (!content.informative.empty())
            rows.push_back(Text(content.informative).Font(said == TextStyle::Body ? Font::Body() : Font::Subheadline())
                               .ForegroundStyle(content.message.empty() ? HierarchicalLevel::Primary : HierarchicalLevel::Secondary).MultilineTextAlignment(alignment).Frame(wide).Id("message"));
        // The margins are to baselines: a first one is its line's height and the margin under what is over it, and the last has the margin under it.
        const auto under = [&](TextStyle style) { return kDescent * TextStyleSize(style, InterfaceIdiom::Phone, Env<DynamicTypeSizeKey>()); };
        const bool texts = !rows.empty();
        const TextStyle first = content.message.empty() ? said : titled, last = content.informative.empty() ? titled : said;
        Element words = VStack({.alignment = HorizontalAlignment::Leading, .spacing = kTextGap + under(said) - under(titled)}, std::move(rows))
                            .Padding(texts ? EdgeInsets{kAboveTitle + under(first), kTextSide, kTextGap - under(last), kTextSide} : EdgeInsets{});
        std::vector<AlertButton> buttons;
        for (const AlertButton& button : content.buttons)
            if (!menu || button.role != AlertButtonRole::Cancel) buttons.push_back(button);
        // Side by side the one that cancels is first, one over the other it is last.
        const double half = (width - 2.0 * kButtonsInset - kButtonGap) * 0.5;
        const bool across = !menu && buttons.size() == 2 && measure && std::ranges::all_of(buttons, [&](const AlertButton& button) {
            return measure->MeasureIn(button.title, TextStyleSize(TextStyle::Body, InterfaceIdiom::Phone, Env<DynamicTypeSizeKey>()), {.weight = FontWeight::Medium}, scale).width + 2.0 * kButtonMargin <= half;
        });
        std::ranges::stable_partition(buttons, [&](const AlertButton& button) { return (button.role == AlertButtonRole::Cancel) == across; });
        std::vector<Element> shown;
        for (AlertButton& button : buttons) {
            const std::string id = button.title;
            shown.push_back(Element(ActionRow{std::move(button), ended}).Id(id));
        }
        Element group = across ? HStack({.spacing = kButtonGap}, std::move(shown)) : VStack({.spacing = kButtonGap}, std::move(shown));
        return VStack(HorizontalAlignment::Center, 0.0, std::move(words), std::move(group).Padding(kButtonsInset)).Frame(width, std::nullopt)
            .GlassEffect(Glass::Regular(), ButtonBorderShape::RoundedRectangle(kCorner));
    }
};

} // namespace

// The first place where the spring's envelope is a thousandth: with a ratio of 1, where (1 + wt)e^-wt is.
//@re D UIKitCore _parametersOfSpringAnimation
Runtime::Animation SpringOver(double duration, double damping) {
    constexpr double kEpsilon = 0.001;
    const double ratio = std::clamp(damping, 1e-7, 1.0), seconds = std::clamp(duration, 0.01, 10.0);
    double frequency = 0.0;
    if (ratio < 1.0) frequency = std::log(ratio / std::sqrt(1.0 - ratio * ratio) / kEpsilon) / (ratio * seconds);
    else {
        double x = 9.0;
        for (int i = 0; i < 20; ++i) x = std::log((1.0 + x) / kEpsilon);
        frequency = x / seconds;
    }
    return Runtime::Animation::Spring(2.0 * std::numbers::pi / frequency, ratio);
}

//@own: see the header
Runtime::Element PhoneDialog(const AlertContent& content, bool menu, std::function<void()> ended) { return DialogView{content, menu, std::move(ended)}; }

// In the middle of what it is over, its top there, or its foot where that leaves the screen.
//@re D UIKitCore -[_UIPopoverLayoutInfo _updateOutputs]
Rect PlaceActionMenu(Size menu, const Rect& source, Size screen, const Runtime::EdgeInsets& margins) {
    const auto within = [](double v, double size, double least, double most) { return std::max(std::min(v, most - size), least); };
    const double foot = screen.height - margins.bottom;
    const double y = source.y + menu.height <= foot ? source.y : source.y + source.height - menu.height;
    return {within(source.x + (source.width - menu.width) * 0.5, menu.width, margins.leading, screen.width - margins.trailing), within(y, menu.height, margins.top, foot), menu.width, menu.height};
}

} // namespace Glassier::Components
