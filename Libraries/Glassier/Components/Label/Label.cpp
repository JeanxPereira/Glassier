#include <Glassier/Components/Label.h>

#include <Glassier/Components/Button.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/Text.h>

#include <utility>

namespace Glassier::Components {

namespace {

struct LabelView {
    std::string title;
    Runtime::Element icon;
    //@re D SwiftUI TitleAndIconLabelStyle.makeBody(configuration:)
    Runtime::Element body() const {
        // What a symbol and a text beside it are apart by (Spacing.defaultValue).
        constexpr double kSpacing = 8.0;
        const LabelStyle style = Runtime::Env<LabelStyleKey>();
        if (style == LabelStyle::IconOnly) return Runtime::Element(icon).AccessibilityElement().AccessibilityLabel(title);
        if (style == LabelStyle::TitleOnly) return Text(title);
        return Runtime::HStack({Runtime::VerticalAlignment::FirstTextLineCenter, kSpacing}, Runtime::Element(icon).AccessibilityHidden(), Text(title).MultilineTextAlignment(TextAlignment::Leading));
    }
};

} // namespace

//@re D SwiftUI Label<>.init(_:systemImage:)
Runtime::Element Label(std::string title, std::string symbol) { return LabelView{std::move(title), SymbolImage(std::move(symbol))}; }

//@re D SwiftUI Label.init(title:icon:)
Runtime::Element Label(std::string title, Runtime::Element icon) { return LabelView{std::move(title), std::move(icon)}; }

} // namespace Glassier::Components

namespace Glassier::Runtime {

//@re D SwiftUI View.labelStyle(_:)
Element Element::LabelStyle(Components::LabelStyle style) && { return std::move(*this).Environment<Components::LabelStyleKey>(style); }

} // namespace Glassier::Runtime
