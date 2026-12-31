#include <Glassier/Components/Alert.h>

#include <Glassier/Components/Button.h>
#include <Glassier/Components/ControlParts.h>
#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/Paragraph.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/ProgressIndicator.h>
#include <Glassier/Components/PushButton.h>
#include <GlassierWords/Strings.h>

#include <algorithm>
#include <cmath>
#include <span>
#include <utility>

namespace Glassier::Components {

using namespace GlassierWords;

namespace {

// The narrow layout's metrics (the dictionary at 0x1e2a2f558) by their names there.
constexpr double kImageMargin = 20.0, kImageSide = 64.0, kImageBottomSpacing = 16.0, kTextSideMargin = 22.0, kInterTextSpacing = 10.0, kInterTextSpacingWithParagraphs = 16.0,
                 kBelowTextSpacing = 16.0, kButtonSideMargin = 16.0, kBottomMargin = 16.0, kInterButtonX = 8.0, kInterButtonY = 6.0;
// _NSAlertLocalizedIdealWidthForNarrowLayout, and the widest texts that widen the panel (0x18a77ff50, 0x18a77ff84).
constexpr double kIdealWidth = 260.0, kWidestText = 269.0, kWidestOfTexts = 265.0;
// Both texts are 13 points, and __NSDrawTextCell draws them 2 inside their fields.
constexpr double kPointSize = 13.0, kCellInset = 2.0;

//@own: whether a button is the one that cancels, by its role or by the title AppKit knows it by
bool Cancels(const AlertButton& button) { return button.role == AlertButtonRole::Cancel || button.title == "Cancel" || button.title == std::string("Cancel"_localized); }

// The first one has Return from the nib; one that cancels or destroys loses it.
//@re D AppKit sub_18B4E2464
bool IsDefault(const AlertContent& content, std::size_t button) {
    return button == 0 && !content.buttons.empty() && !Cancels(content.buttons[0]) && content.buttons[0].role != AlertButtonRole::Destructive;
}

//@own: a text's look
ControlOverlay TextLook(const std::string& text, bool bold) {
    ControlOverlay look;
    look.text = text, look.pointSize = kPointSize, look.bold = bold;
    return look;
}

//@own: a text's width on one line
double WidthOf(const LabelMeasure& measure, const std::string& text, bool bold, double scale) {
    if (text.empty()) return 0.0;
    const std::vector<double> carets = bold ? measure.BoldOffsets(text, kPointSize, scale) : measure.CaretOffsets(text, kPointSize, scale);
    return carets.empty() ? 0.0 : carets.back();
}

//@own: whether a text is one line at the most in a panel of a width
bool OneLine(const LabelMeasure& measure, const std::string& text, bool bold, double scale, double panel) {
    const double room = panel - 2.0 * (kTextSideMargin + kCellInset);
    return LimitedLines(measure, text, kPointSize, bold ? TextWeight::Bold : TextWeight::Regular, scale, room, 0).size() <= 1;
}

struct AlertView {
    AlertContent content;

    // The constraints from the top down.
    //@re D AppKit sub_18A77E998
    Runtime::Element body() const {
        const std::shared_ptr<const LabelMeasure> measure = Runtime::Env<LabelMeasureKey>();
        const AlertLayout layout = measure ? LayOutAlert(content, *measure, Runtime::Env<DisplayScaleKey>()) : AlertLayout{kIdealWidth, false, false, kInterTextSpacing};
        const double width = layout.width, column = width - 2.0 * (kTextSideMargin + kCellInset);
        const Runtime::Alignment across = layout.centred ? Runtime::Alignment::Center() : Runtime::Alignment::Leading();
        std::vector<Runtime::Element> rows;
        // A row as wide as the panel, `above` under the one before it.
        const auto add = [&](Runtime::Element row, double above, double side, Runtime::Alignment alignment) {
            rows.push_back(std::move(row).Frame(width - 2.0 * side, std::nullopt, alignment).Padding(Runtime::EdgeInsets{above, side, 0.0, side}));
        };
        ControlOverlay icon;
        icon.picture = content.icon, icon.pictureKey = content.iconKey, icon.lanczos = true;
        add((content.icon ? Picture(std::move(icon)) : Runtime::Spacer(0.0)).Frame(kImageSide, kImageSide), kImageMargin, kImageMargin, across);
        TextBlockStyle style;
        style.centered = layout.centred;
        const auto say = [&](const std::string& text, bool bold, double above) {
            if (!text.empty()) add(LevelBlock(TextLook(text, bold), HierarchicalLevel::Primary, style).Frame(column, std::nullopt, across), above, kTextSideMargin + kCellInset, across);
        };
        say(content.message, true, kImageBottomSpacing);
        say(content.informative, false, content.message.empty() ? kImageBottomSpacing : layout.textSpacing);
        // The accessory's width is its program's: ours is the texts' fields'.
        if (content.progress) add(ProgressBar(*content.progress).Id("progress"), kBelowTextSpacing, kTextSideMargin, Runtime::Alignment::Center());
        const auto button = [&](std::size_t i) {
            const AlertButton& one = content.buttons[i];
            return Runtime::Element(PushButtonView{.title = one.title, .action = one.action, .prominent = IsDefault(content, i), .fills = true, .cautions = one.role == AlertButtonRole::Destructive})
                .Disabled(one.disabled).Id(one.title);
        };
        if (layout.sideBySide) {
            const double half = (width - 2.0 * kButtonSideMargin - kInterButtonX) * 0.5;
            add(Runtime::HStack(Runtime::VerticalAlignment::Center, kInterButtonX, button(1).Frame(half, std::nullopt), button(0).Frame(half, std::nullopt)), kBelowTextSpacing, kButtonSideMargin,
                Runtime::Alignment::Center());
        } else {
            double above = kBelowTextSpacing;
            for (const std::size_t i : StackedAlertButtons(content)) add(button(i), std::exchange(above, kInterButtonY), kButtonSideMargin, Runtime::Alignment::Center());
        }
        return Runtime::VStack({Runtime::HorizontalAlignment::Leading, 0.0}, std::move(rows)).Environment<ControlSizeKey>(ControlSize::Large).Padding(Runtime::EdgeInsets{0.0, 0.0, kBottomMargin, 0.0});
    }
};

} // namespace

// The width is the texts' where they are a little wider than the ideal one, the alignment _layoutPrefersCenterAlignment's (0x18a7827e8).
//@re D AppKit sub_18A77E998
AlertLayout LayOutAlert(const AlertContent& content, const LabelMeasure& measure, double scale) {
    AlertLayout layout;
    const auto field = [&](const std::string& text, bool bold) { return text.empty() ? 0.0 : std::ceil(WidthOf(measure, text, bold, scale) + 2.0 * kCellInset) + 2.0 * kTextSideMargin; };
    const double message = field(content.message, true), informative = field(content.informative, false);
    const double widest = message <= kWidestText && informative <= kWidestText ? kWidestText : kWidestOfTexts;
    layout.width = kIdealWidth;
    for (const double wanted : {message, informative})
        if (wanted <= widest) layout.width = std::max(layout.width, wanted);
    layout.centred = !content.progress && OneLine(measure, content.message, true, scale, layout.width) && OneLine(measure, content.informative, false, scale, layout.width);
    const bool paragraphs = content.message.find("\n\n") != std::string::npos || content.informative.find("\n\n") != std::string::npos;
    layout.textSpacing = paragraphs ? kInterTextSpacingWithParagraphs : kInterTextSpacing;
    // A button's own width: its label in the large size's padding.
    double button = 0.0;
    for (const AlertButton& one : content.buttons)
        button = std::max(button, WidthOf(measure, one.title, false, scale) + 2.0 * GlassButtonIdealLength(MacSizeClassOf(ControlSize::Large), GlassButtonBorderShape(ControlSize::Large)));
    layout.sideBySide = content.buttons.size() == 2 && button <= (layout.width - 2.0 * kButtonSideMargin - kInterButtonX) * 0.5;
    if (!layout.sideBySide) layout.width = std::max(layout.width, std::ceil(button) + 2.0 * kButtonSideMargin);
    return layout;
}

//@re D AppKit sub_18A77E998
std::vector<std::size_t> StackedAlertButtons(const AlertContent& content) {
    std::vector<std::size_t> order;
    for (std::size_t i = 0; i < content.buttons.size(); ++i) order.push_back(i);
    for (std::size_t i = order.size(); i-- > 1;)
        if (Cancels(content.buttons[i])) {
            std::rotate(order.begin() + static_cast<std::ptrdiff_t>(i), order.begin() + static_cast<std::ptrdiff_t>(i) + 1, order.end());
            break;
        }
    return order;
}

// Only a role counts here, not a title. The swap is adjustedActionItems' (0x19adf0438); a button added to three is titled OK and still cancels.
//@re D SwiftUI AppKitDialogBridge.showNewNSAlert
std::vector<AlertButton> AlertButtonsOf(std::vector<AlertButton> actions, bool dialog) {
    constexpr std::size_t kSlots = 3;
    const auto cancels = [](const AlertButton& button) { return button.role == AlertButtonRole::Cancel; };
    if (actions.size() == 2 && cancels(actions[0]) && !cancels(actions[1])) std::swap(actions[0], actions[1]);
    if (actions.size() > kSlots) actions.resize(kSlots);
    const bool cancel = std::ranges::any_of(actions, cancels), enabled = std::ranges::any_of(actions, [](const AlertButton& button) { return !button.disabled; }),
               destroys = std::ranges::any_of(actions, [](const AlertButton& button) { return button.role == AlertButtonRole::Destructive; });
    if (!cancel && enabled && (destroys || dialog)) actions.push_back({actions.size() == kSlots ? std::string("OK") : std::string("Cancel"_localized), {}, AlertButtonRole::Cancel});
    else if (!enabled) actions.push_back({"OK", {}});
    return actions;
}

// The first button's key is Return, from the nib; one titled Cancel gets Escape in place of what it had.
//@re D AppKit sub_18B4E2464
std::optional<std::size_t> AlertButtonFor(const AlertContent& content, Runtime::Key key, Runtime::KeyModifiers modifiers) {
    if (modifiers.shift || modifiers.control || modifiers.option) return std::nullopt;
    if (key == Runtime::Key::Return && IsDefault(content, 0) && !content.buttons[0].disabled) return 0;
    if (key == Runtime::Key::Escape)
        for (std::size_t i = 0; i < content.buttons.size(); ++i)
            if (Cancels(content.buttons[i]) && !content.buttons[i].disabled) return i;
    return std::nullopt;
}

//@own: the panel's content as a Runtime element
Runtime::Element Alert(AlertContent content) { return AlertView{std::move(content)}; }

} // namespace Glassier::Components
