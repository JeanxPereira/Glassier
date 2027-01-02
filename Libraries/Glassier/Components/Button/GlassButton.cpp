#include <Glassier/Components/Button.h>

#include "Components/Control/Baseline.h"
#include "Components/Phone/PhoneControl.h"

#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/Idiom.h>
#include <Glassier/Components/PlainButton.h>
#include <Glassier/Components/SymbolReplace.h>

#include <algorithm>
#include <memory>

namespace Glassier::Components {

namespace {

// The label as the flexible padding's child: its measured size for a width proposal.
//@own: the title is cut at the tail (lineLimit 1, truncationMode .tail) but the ellipsis is not laid out (seam LabelTruncation)
Size LabelFits(const GlassButtonDrawing& drawing, std::optional<double> width, std::vector<std::string>* seams) {
    Size size = drawing.label;
    if (width && *width < size.width) {
        size.width = std::max(*width, 0.0);
        if (seams) seams->emplace_back("LabelTruncation: the title is cut at the tail; its ellipsis is not laid out");
    }
    return size;
}

struct FlexibleFit {
    Size size;
    double leading = 0.0;
};

// FlexiblePaddingLayout's core for the button's edges (Edge.Set.horizontal, preferIdealInsetsWhenTruncated false): the size
// and the leading inset for a proposal; the vertical insets are 0, the edge set holding no vertical edge.
//@re D DesignLibrary sub_195F84E94
FlexibleFit FlexiblePadding(const GlassButtonDrawing& drawing, const Runtime::ProposedSize& proposal, std::vector<std::string>* seams) {
    const double ideal = drawing.IdealLength();
    const double minimum = drawing.MinLength();
    // The probe: the child's size for a nil width.
    const Size probe = LabelFits(drawing, std::nullopt, nullptr);
    if (!proposal.width || ideal + ideal + probe.width <= *proposal.width) {
        const std::optional<double> inner =
            proposal.width ? std::optional<double>(std::max(*proposal.width - ideal - ideal, 0.0)) : std::nullopt;
        const Size child = LabelFits(drawing, inner, seams);
        return {{std::max(child.width + ideal + ideal, 0.0), std::max(child.height, 0.0)}, ideal};
    }
    if (minimum + minimum + probe.width <= *proposal.width) {
        // The insets are half the room the ideal child leaves (* 0.5); the child is not measured again.
        const double inset = (*proposal.width - probe.width) * 0.5;
        return {{probe.width + inset + inset, probe.height}, inset};
    }
    const Size child = LabelFits(drawing, std::max(*proposal.width - (minimum + minimum), 0.0), seams);
    return {{child.width + minimum + minimum, child.height}, minimum};
}

//@own: the vertical padding proposes its content the height less both paddings (SwiftUI's _PaddingLayout is not re-read here)
Runtime::ProposedSize InsideVerticalPadding(const GlassButtonDrawing& drawing, const Runtime::ProposedSize& proposal) {
    Runtime::ProposedSize inner = proposal;
    const double padding = drawing.VerticalPadding();
    if (inner.height) inner.height = std::max(*inner.height - padding - padding, 0.0);
    return inner;
}

//@own: whether MacGlassButton's IsTinted holds, the window taken as active (seam AppearsActive)
bool Tinted(const GlassButtonDrawing& drawing) {
    return drawing.tintProminence != TintProminence::None && drawing.interaction != InteractionState::Disabled;
}

} // namespace

//@re D DesignLibrary sub_195F7CCE8
BorderShape GlassButtonBorderShape(ControlSize controlSize, bool inBar, DesignLibraryBorderShape shape) {
    // __Key_buttonBorderShape's Kind: capsule 1, circular 2, roundedRectangle 3 (anything above 2) as set; automatic 0 is the
    // capsule for .large, .extraLarge or ControlContext.bar, else roundedRectangle(controlSize).
    if (shape == DesignLibraryBorderShape::Capsule) return BorderShape::Capsule;
    if (shape == DesignLibraryBorderShape::Circular) return BorderShape::Circle;
    if (shape != DesignLibraryBorderShape::Automatic) return BorderShape::RoundedRectangle;
    if (controlSize == ControlSize::Large || controlSize == ControlSize::ExtraLarge || inBar) return BorderShape::Capsule;
    return BorderShape::RoundedRectangle;
}

//@re D SwiftUI DesignLibraryBorderedButtonStyle.makeBody(configuration:)
TintProminence GlassButtonTintProminence(const ButtonStyle& style) {
    // isProminent (`.glassProminent`, through BorderedButton_Mac.body) gives .increased; otherwise .standard when an optional
    // environment value (key path 0x19BADCD50, unnamed) is set, else .none. That value is not set here: .none.
    return style.kind == ButtonStyle::Kind::GlassProminent ? TintProminence::Increased : TintProminence::None;
}

//@re D DesignLibrary DesignLibrary.MacGlassButton.body_getter
Size GlassButtonSize(const GlassButtonDrawing& drawing, const Runtime::ProposedSize& proposal) {
    // .padding(.vertical, VerticalPadding) around the flexible padding.
    const double padding = drawing.VerticalPadding();
    const FlexibleFit fit = FlexiblePadding(drawing, InsideVerticalPadding(drawing, proposal), nullptr);
    return {fit.size.width, fit.size.height + padding + padding};
}

//@re D DesignLibrary sub_195E050F4
std::optional<Color> GlassButtonLabelColor(const GlassButtonDrawing& drawing, std::vector<std::string>&) {
    // MacButtonGlassForegroundStyle.resolve: the primary style for a tinted button, else the tertiary style; the toggle is off.
    if (Tinted(drawing)) {
        // MacGlassButtonPrimaryStyle: AutomaticContrastForegroundStyle over the tint.
        return AutomaticContrast(AccentColor(drawing.appearance));
    }
    // MacGlassButtonTertiaryStyle (0x195e04fec) in an active window: .primary, .tertiary when disabled (HierarchicalColors.h).
    if (drawing.interaction == InteractionState::Disabled) return HierarchicalColor(HierarchicalLevel::Tertiary, drawing.appearance);
    return HierarchicalColor(HierarchicalLevel::Primary, drawing.appearance);
}

//@re D DesignLibrary sub_195E04A70
std::vector<GlassButtonPart> GlassButtonParts(const GlassButtonDrawing& drawing, Size size, std::vector<std::string>* seamsOut) {
    std::vector<std::string> seams;
    std::vector<GlassButtonPart> parts;
    // Every shaped part is drawn in the border shape's path: its frame (the circle's centred square), radius and corner style.
    const Rect bounds = BorderShapeFrame(drawing.shape, Rect{0.0, 0.0, size.width, size.height});
    const double radius = BorderShapeCornerRadius(drawing.shape, drawing.controlSize, bounds, drawing.cornerRadius);
    const CornerStyle corners = BorderShapeCornerStyle(drawing.shape);
    if (drawing.shape == BorderShape::Circle)
        seams.emplace_back("CircleGlass: the circle's path is an ellipse; its SDF element is not read, and the glass is drawn as the "
                           "capsule of its square");

    // ._glassEffect(MacGlassButtonGlass, in: borderShape): regular, clear by the variant; tinted by the tint colour, else
    // Color.accentColor (controlAccentBlueColor with no accent set) when IsTinted holds.
    Material::Recipe::GlassConfiguration configuration;
    const Glass chosen = drawing.style.glass.value_or(Glass::Regular());
    configuration.Variant = chosen.variant == Glass::Variant::Clear ? Material::Recipe::GlassVariant::Clear
                                                                     : Material::Recipe::GlassVariant::Regular;
    // The regular glass's role defaults hold adaptive (DesignLibrary sub_195E6E3BC, role 0); the clear one's do not.
    if (configuration.Variant == Material::Recipe::GlassVariant::Regular) configuration.Options |= Material::Recipe::GlassOptionAdaptive;
    configuration.Appearance =
        drawing.appearance == Appearance::Dark ? Material::Recipe::GlassAppearance::Dark : Material::Recipe::GlassAppearance::Light;
    configuration.Width = bounds.width;
    configuration.Height = bounds.height;
    // EnvironmentValues.glassDiffusion as resolveLayers resolves it into the recipe's Environment (field 24).
    const ResolvedDiffusion diffusion = ResolveGlassDiffusion(drawing.diffusion);
    configuration.Diffusion = Material::Recipe::GlassDiffusionValue{diffusion.amount, diffusion.isCase};
    // The glass's SDF element takes the path's FixedRoundedRect through setRoundedCorners(from:) (SDFLayer.update(shape:)) and
    // the render layer's commit: the radius and the continuous curve.
    if (drawing.shape != BorderShape::Circle) {
        const Material::SdfEffect::RenderLayerCorners corners = Material::SdfEffect::CopyRenderLayerCorners(
            Material::SdfEffect::SetRoundedCorners(BorderShapeRoundedRect(drawing.shape, drawing.controlSize, bounds, drawing.cornerRadius)));
        configuration.CornerRadius = corners.cornerRadius;
        configuration.CornerCurve = corners.cornerCurve;
    }
    if (Tinted(drawing)) {
        const Color accent = chosen.tint.value_or(AccentColor(drawing.appearance));
        configuration.Tint = Material::Recipe::ResolvedSRGB(accent.r, accent.g, accent.b, accent.a);
    } else if (chosen.tint) {
        configuration.Tint = Material::Recipe::ResolvedSRGB(chosen.tint->r, chosen.tint->g, chosen.tint->b, chosen.tint->a);
    }
    // .interactive(state != .disabled): the flex of an interactive glass, variant .automatic for the shape's size (GlassFlex.h).
    std::optional<GlassFlexSettings> flex;
    if (drawing.effect ? chosen.isInteractive : drawing.interaction != InteractionState::Disabled)
        flex = GlassFlexSettingsOf(GlassFlexVariant::Automatic, {bounds.width, bounds.height});
    parts.push_back({GlassButtonPart::Kind::Glass, bounds, radius, drawing.shape, corners, std::nullopt, configuration, flex});
    if (drawing.effect) {
        // glassEffect(_:in:): the glass alone, the view it is on over it.
        if (seamsOut) seamsOut->insert(seamsOut->end(), seams.begin(), seams.end());
        return parts;
    }
    if (drawing.platter) {
        // ToolbarPlatterView.body: one glassEffect(glassConfiguration, in: Capsule(style: .continuous)) behind the items; the
        // configuration is Glass.regular.interactive(true).tint(ToolbarItemTint), which is none without a tinted item (seam
        // ToolbarItemTint: what writes the preference is not read). No fill, stroke or label.
        seams.emplace_back("ToolbarItemTint: the platter's tint follows a preference no item here writes; none");
        if (seamsOut) seamsOut->insert(seamsOut->end(), seams.begin(), seams.end());
        return parts;
    }

    // The background: the base fill (Color.clear, the toggle off), MacButtonGlassInteractionFill over it (clear idle,
    // quinary on rollover, quaternary pressed), the 1 pt stroke of ControlBorderShapeStyle built at opacity 0.
    const Color clear{0.0f, 0.0f, 0.0f, 0.0f};
    parts.push_back({GlassButtonPart::Kind::Fill, bounds, radius, drawing.shape, corners, clear, std::nullopt, std::nullopt});
    GlassButtonPart interaction{GlassButtonPart::Kind::Fill, bounds, radius, drawing.shape, corners, clear, std::nullopt, std::nullopt};
    // A fill resolves a hierarchical level as a foreground does: quinaryLabelColor, quaternaryLabelColor.
    if (drawing.interaction == InteractionState::Rollover) {
        interaction.color = HierarchicalColor(HierarchicalLevel::Quinary, drawing.appearance);
    } else if (drawing.interaction == InteractionState::Pressed || drawing.interaction == InteractionState::DeeplyPressed) {
        interaction.color = HierarchicalColor(HierarchicalLevel::Quaternary, drawing.appearance);
    }
    parts.push_back(interaction);
    parts.push_back({GlassButtonPart::Kind::Stroke, bounds, radius, drawing.shape, corners, clear, std::nullopt, std::nullopt});

    // The label, placed from the top-leading corner at the flexible padding's inset inside the vertical padding.
    const double padding = drawing.VerticalPadding();
    const FlexibleFit fit = FlexiblePadding(drawing, InsideVerticalPadding(drawing, {size.width, size.height}), &seams);
    const Size label = LabelFits(drawing, std::max(size.width - fit.leading - fit.leading, 0.0), nullptr);
    const std::optional<Color> color = GlassButtonLabelColor(drawing, seams);
    // TitleAndIconLabelStyle: HStack(alignment: .firstTextLineCenter) of the symbol and the title; with lineLimit(1) the title is
    // one line, so both are centred on the label's middle. The foreground style is the label's for both.
    Rect title{fit.leading, padding, label.width, label.height};
    if (drawing.icon) {
        const double middle = padding + label.height / 2.0;
        parts.push_back({GlassButtonPart::Kind::Symbol,
                         Rect{fit.leading, middle - drawing.icon->height / 2.0, drawing.icon->width, drawing.icon->height}, 0.0,
                         drawing.shape, corners, color, std::nullopt, std::nullopt});
        const double before = drawing.icon->width + (drawing.title.empty() ? 0.0 : GlassButtonLabelIconSpacing);
        if (label.width < drawing.label.width)
            seams.emplace_back("LabelIconPriority: the HStack's share between the symbol and a truncated title is not re-read; the "
                               "symbol keeps its size");
        title = Rect{fit.leading + before, middle - drawing.titleSize.height / 2.0, std::max(label.width - before, 0.0),
                     drawing.titleSize.height};
    }
    if (!drawing.title.empty())
        parts.push_back({GlassButtonPart::Kind::Label, title, 0.0, drawing.shape, corners, color, std::nullopt, std::nullopt});
    if (seamsOut) seamsOut->insert(seamsOut->end(), seams.begin(), seams.end());
    return parts;
}

//@re D DesignLibrary DesignLibrary.MacGlassButton.body_getter
Runtime::LeafOptions GlassButtonView::Leaf() const {
    auto drawing = std::make_shared<GlassButtonDrawing>();
    drawing->title = title;
    drawing->systemImage = systemImage;
    if (Runtime::Env<ContentTransitionKey>() == ContentTransition::SymbolReplace) drawing->replace = SymbolReplaceLongest;
    const std::optional<ButtonStyle> style = Runtime::Env<ButtonStyleKey>();
    if (style) {
        drawing->style = *style;
    } else {
        drawing->seams.emplace_back("AutomaticStyle: no glass button style is set; the automatic style is not ported");
    }
    drawing->controlSize = Runtime::Env<ControlSizeKey>();
    drawing->sizeClass = MacSizeClassOf(drawing->controlSize);
    // DesignLibraryBorderedButtonStyle hands SwiftUI's buttonBorderShape to DesignLibrary, which resolves it (sub_195F7CCE8);
    // the bar context is not set here.
    // sub_195F7CCE8 takes the bar branch when ControlContext contains .bar (ToolbarView.body writes [.bar, .glass]).
    drawing->inBar = (Runtime::Env<ControlContextKey>() & ControlContextBar) != 0;
    drawing->toolbarGroup = Runtime::Env<ToolbarGroupKey>();
    drawing->shape =
        GlassButtonBorderShape(drawing->controlSize, drawing->inBar, DesignLibraryBorderShapeOf(Runtime::Env<ButtonBorderShapeKey>()));
    // A button of glass is as large as one of the same size without it; its colours are the Mac's (seam PhoneGlassButtonColors).
    if (Runtime::Env<InterfaceIdiomKey>() == InterfaceIdiom::Phone) {
        const PhoneButtonMetrics m = PhoneButtonMetricsOf(drawing->controlSize, !title.empty(), Runtime::Env<DynamicTypeSizeKey>());
        drawing->phone = PhoneGlassButton{m.pointSize, m.symbolSize, m.horizontal, m.vertical};
        if (drawing->shape == BorderShape::RoundedRectangle) drawing->shape = BorderShape::Capsule;
    }
    drawing->interaction = interaction;
    drawing->tintProminence = GlassButtonTintProminence(drawing->style);
    drawing->appearance = Runtime::Env<AppearanceKey>();
    drawing->container = Runtime::Env<GlassContainerKey>();
    drawing->diffusion = Runtime::Env<GlassDiffusionKey>();
    const std::shared_ptr<const LabelMeasure> measure = Runtime::Env<LabelMeasureKey>();
    if (measure) {
        // Outside a toolbar the label closure's Font._system(controlSize:) is the font of the title and of the symbol.
        const double point = drawing->PointSize();
        const double scale = Runtime::Env<DisplayScaleKey>();
        // An empty title keeps its line's height (the 16 that makes the extraLarge button 36 tall with 10 points of padding) but no
        // width and no spacing (seam EmptyTitle).
        drawing->titleSize = measure->Measure(title, point, scale, drawing->seams);
        drawing->label = drawing->titleSize;
        if (systemImage) {
            drawing->symbolScalars = ImageScaleScalars(Runtime::Env<ImageScaleKey>());
            drawing->icon = Runtime::Env<ImageScaleKey>() == ImageScale::Medium ? measure->MeasureSymbol(*systemImage, drawing->SymbolSize(), scale, drawing->seams)
                                                                                 : measure->MeasureSymbolAt(*systemImage, drawing->SymbolSize(), scale, drawing->symbolScalars);
            if (drawing->icon) {
                const double spacing = title.empty() ? 0.0 : GlassButtonLabelIconSpacing;
                drawing->label.width = drawing->icon->width + spacing + drawing->titleSize.width;
                drawing->label.height = std::max(drawing->icon->height, drawing->titleSize.height);
                if (title.empty())
                    drawing->seams.emplace_back("EmptyTitle: Label(\"\", systemImage:) goes through TitleAndIconLabelStyle, which spaces the "
                                                "symbol and the title by Spacing.defaultValue (8) whatever the title; no spacing for an "
                                                "empty title follows Apple's 36 point toolbar circle, whose rule is not read");
            } else {
                drawing->seams.emplace_back("LabelSymbol: the measure holds no symbols; the label is the title alone");
            }
        }
    } else {
        drawing->seams.emplace_back("LabelMeasure: no measure in the environment; the label measures zero");
    }
    std::shared_ptr<const GlassButtonDrawing> shared = drawing;
    Runtime::LeafOptions leaf{GlassButtonKind, [shared](const Runtime::ProposedSize& proposal) { return GlassButtonSize(*shared, proposal); }, {}, shared, {}};
    leaf.explicitAlignment = MiddleLine(measure.get(), shared->PointSize(), shared->titleSize.height);
    leaf.cuts = [shared](Size given) { return given.width < shared->label.width + 2.0 * shared->MinLength() - 0.5; };
    return leaf;
}

//@own: the button's leaf alone, its interaction the caller's; in the plain style its label
Runtime::Element GlassButtonView::body() const {
    if (HasPlainButtonStyle())
        return PlainButtonLabel(title, systemImage).Opacity(PlainButtonOpacity(interaction != InteractionState::Disabled, interaction == InteractionState::Pressed));
    return Runtime::Leaf(Leaf());
}

} // namespace Glassier::Components
