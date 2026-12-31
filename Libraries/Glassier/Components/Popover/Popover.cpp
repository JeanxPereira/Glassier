#include <Glassier/Components/Popover.h>

#include <Glassier/Material/WindowShadow.h>
#include <Glassier/Window/WindowTransform.h>

#include <algorithm>
#include <cmath>
#include <array>
#include <utility>
#include <vector>

namespace Glassier::Components {

namespace {

using Material::PopoverEdge;

// _NSWindowTransformAnimation's springs and durations for the types 18 and 19, and the duration under Reduce Motion.
constexpr double kShowStiffness = 385.53142, kShowDamping = 31.41593, kShowDuration = 0.4937;
constexpr double kCloseStiffness = 322.2728, kCloseDamping = 30.51833, kCloseDuration = 0.51566;
constexpr double kReducedDuration = 0.25;

// A value snapped as the frame's origin is: to the nearest whole when within an eighth of it, else down.
double Snap(double v) { return std::fabs(v - std::round(v)) < 0.125 ? std::round(v) : std::floor(v); }

} // namespace

//@own: the content's rectangle inside the frame's margin
Rect PopoverPlacement::Content() const {
    const double m = std::ceil(Material::kPopoverArrowHeight);
    return {frame.x + m, frame.y + m, frame.width - 2.0 * m, frame.height - 2.0 * m};
}

// AppKit's screen has y up: the rectangles are turned over about the visible frame's bottom, placed, and turned back. The margin from
// the region's edge is 0, the gap to the rectangle 0.
//@re D AppKit _NSPopoverGetPositionOnScreen
PopoverPlacement PlacePopover(Rect positioning, Size content, PopoverEdge preferred, Rect confined, Rect visible) {
    const double floorY = visible.y + visible.height;
    const auto up = [&](Rect r) { return Rect{r.x, floorY - r.y - r.height, r.width, r.height}; };
    const Rect rect = up(positioning), inside = up(confined), whole = up(visible);
    const Rect framed = Material::PopoverFrameForContent({0.0, 0.0, content.width, content.height});
    const double W = framed.width, H = framed.height;
    // _NSPopoverGetFrameForEdge: against the rectangle on the placement axis; centred on it, truncated, and slid into the regions on the other.
    const auto frameFor = [&](int edge, const Rect& region) -> std::optional<Rect> {
        Rect f{0.0, 0.0, W, H};
        const auto slide = [&](double v, double size, double lo, double extent) { return std::max(std::min(v, lo + extent - size), lo); };
        if (edge == 0 || edge == 2) {
            f.x = edge == 0 ? rect.x + rect.width : rect.x - W;
            if (edge == 0 ? f.x + W > region.x + region.width : f.x < region.x) return std::nullopt;
            f.y = std::trunc(rect.y + rect.height * 0.5 - H * 0.5);
            f.y = slide(slide(f.y, H, inside.y, inside.height), H, whole.y, whole.height);
        } else {
            f.y = edge == 1 ? rect.y + rect.height : rect.y - H;
            if (edge == 1 ? f.y + H > region.y + region.height : f.y < region.y) return std::nullopt;
            f.x = std::trunc(rect.x + rect.width * 0.5 - W * 0.5);
            f.x = slide(slide(f.x, W, inside.x, inside.width), W, whole.x, whole.width);
        }
        return f;
    };
    const int p = static_cast<int>(preferred), q = (p & 1) != 0 ? 0 : 3;
    const struct {
        int edge;
        const Rect* region;
    } order[] = {{p, &inside}, {p ^ 2, &inside}, {p, &whole}, {p ^ 2, &whole}, {q, &inside}, {q ^ 2, &inside}, {q, &whole}, {q ^ 2, &whole}};
    PopoverPlacement out{};
    std::optional<Rect> found;
    int edge = -1;
    if (preferred != PopoverEdge::None)
        for (const auto& step : order)
            if ((found = frameFor(step.edge, *step.region))) {
                edge = step.edge;
                break;
            }
    if (!found) {
        // _NSPopoverCenter: no arrow, the popover centred in the region.
        const Rect f{Snap(inside.x + (inside.width - W) * 0.5), Snap(inside.y + (inside.height - H) * 0.5), W, H};
        out.frame = {f.x, floorY - f.y - H, W, H};
        out.edge = PopoverEdge::None;
        out.pivot = {std::floor(W * 0.5), H - std::floor(H * 0.5)};
        return out;
    }
    Rect f = *found;
    f.x = Snap(f.x), f.y = Snap(f.y);
    // _NSPopoverGetAnchorPosition: the middle of what the frame and the rectangle share along the edge, from the frame's start; CoreUI is
    // handed its floor.
    const bool vertical = edge == 0 || edge == 2;
    const double fMin = vertical ? f.y : f.x, fMax = fMin + (vertical ? H : W);
    const double rMin = vertical ? rect.y : rect.x, rMax = rMin + (vertical ? rect.height : rect.width);
    const double along = std::floor((std::max(fMin, rMin) + std::min(fMax, rMax)) * 0.5 - fMin);
    out.frame = {f.x, floorY - f.y - H, W, H};
    out.edge = static_cast<PopoverEdge>(edge);
    out.position = vertical ? H - along : along;
    // The anchor point: 0, the width less one or the height less one on the placement axis.
    switch (edge) {
    case 0: out.pivot = {0.0, H - along}; break;
    case 2: out.pivot = {W - 1.0, H - along}; break;
    case 1: out.pivot = {along, H}; break;
    default: out.pivot = {along, 1.0}; break;
    }
    return out;
}

// Type 18: the scale and the alpha are the spring's solved progress, from 0 (the scale amount is 0); the transform stops when the raw
// progress reaches 1. Under Reduce Motion the duration is a quarter second and the scale is left alone.
//@re D AppKit ___55-[_NSWindowTransformAnimation _configureAnimationBlock]_block_invoke.110
PopoverMotion PopoverShowMotion(double seconds, bool reduceMotion) {
    const double duration = reduceMotion ? kReducedDuration : kShowDuration;
    const double raw = std::clamp(seconds / duration, 0.0, 1.0);
    if (raw >= 1.0) return {1.0, 1.0, true};
    const double p = Window::SpringSolveForInput(kShowStiffness, kShowDamping, duration, static_cast<float>(raw));
    return {reduceMotion ? 1.0 : p, p, false};
}

// Type 19: one less the progress.
//@re D AppKit ___55-[_NSWindowTransformAnimation _configureAnimationBlock]_block_invoke.113
PopoverMotion PopoverCloseMotion(double seconds, bool reduceMotion) {
    const double duration = reduceMotion ? kReducedDuration : kCloseDuration;
    const double raw = std::clamp(seconds / duration, 0.0, 1.0);
    if (raw >= 1.0) return {reduceMotion ? 1.0 : 0.0, 0.0, true};
    const double p = Window::SpringSolveForInput(kCloseStiffness, kCloseDamping, duration, static_cast<float>(raw));
    return {reduceMotion ? 1.0 : 1.0 - p, 1.0 - p, false};
}

// -[NSPopoverFrame _glassVariant]: 21 with an arrow, 0 without; set_adaptiveAppearance:1. The path replaces the corner shape
// (-[NSGlassEffectView _setPath:]).
//@re D AppKit -[NSPopoverFrame _commonPopoverInit]
GlassShape PopoverGlass(const PopoverPlacement& placement, Appearance appearance, double scale, const Render::PathFieldImage& field) {
    namespace R = Material::Recipe;
    GlassShape shape;
    shape.configuration.Variant = placement.edge != Material::PopoverEdge::None ? R::GlassVariant::CartouchePopover : R::GlassVariant::Regular;
    shape.configuration.Appearance = appearance == Appearance::Dark ? R::GlassAppearance::Dark : R::GlassAppearance::Light;
    shape.configuration.Options |= R::GlassOptionAdaptive;
    shape.configuration.Width = placement.frame.width, shape.configuration.Height = placement.frame.height;
    shape.x = 0.0, shape.y = 0.0, shape.scale = scale;
    shape.field = field;
    return shape;
}

// The window server's shadow of a window with a shape is the shape's alpha under the record's Gaussian (its standard deviation the
// record's radius), at the record's density, moved down by its offset.
//@own: the shape's coverage by scan lines, four a pixel, under a separable Gaussian
PopoverShadow PopoverShadowOf(const PopoverPlacement& placement, Appearance appearance, ActiveState state, double scale) {
    const Material::ShadowLayerProperties p =
        Material::ShadowProperties(Material::ShadowRecordFor(appearance, state, scale, Material::ShadowType::Panel), scale);
    const double sigma = p.shadowRadius * scale;
    const int reach = static_cast<int>(std::ceil(3.0 * sigma)), down = static_cast<int>(std::lround(p.shadowOffsetDown.y * scale));
    const int bodyW = static_cast<int>(std::lround(placement.frame.width * scale)), bodyH = static_cast<int>(std::lround(placement.frame.height * scale));
    PopoverShadow out;
    out.marginPx = {static_cast<double>(reach), static_cast<double>(reach), static_cast<double>(reach), static_cast<double>(reach + down)};
    const int width = bodyW + 2 * reach, height = bodyH + 2 * reach + down;
    const std::vector<Material::PathSegment> path =
        Material::PopoverPath({0.0, 0.0, placement.frame.width, placement.frame.height}, placement.edge, placement.position);
    const std::vector<std::array<float, 4>> segments = Render::FlattenPath(path, scale);
    // The coverage, already where the shadow falls: the frame's origin at (reach, reach + down).
    std::vector<float> coverage(static_cast<std::size_t>(width) * static_cast<std::size_t>(height), 0.0f);
    std::vector<std::pair<double, int>> crossings;
    constexpr int kLines = 4;
    for (int y = 0; y < bodyH; ++y)
        for (int k = 0; k < kLines; ++k) {
            const double at = (y + (k + 0.5) / kLines) / scale;
            crossings.clear();
            for (const std::array<float, 4>& s : segments) {
                const bool rises = s[1] <= at && s[3] > at, falls = s[3] <= at && s[1] > at;
                if (!rises && !falls) continue;
                crossings.emplace_back((s[0] + (at - s[1]) / (s[3] - s[1]) * (s[2] - s[0])) * scale, rises ? 1 : -1);
            }
            std::sort(crossings.begin(), crossings.end());
            float* row = coverage.data() + static_cast<std::size_t>(y + reach + down) * static_cast<std::size_t>(width) + reach;
            int winding = 0;
            for (std::size_t i = 0; i + 1 < crossings.size(); ++i) {
                winding += crossings[i].second;
                if (winding == 0) continue;
                const double from = std::clamp(crossings[i].first, 0.0, static_cast<double>(bodyW)), to = std::clamp(crossings[i + 1].first, 0.0, static_cast<double>(bodyW));
                for (int x = static_cast<int>(std::floor(from)); x < static_cast<int>(std::ceil(to)); ++x)
                    row[x] += static_cast<float>((std::min(to, x + 1.0) - std::max(from, static_cast<double>(x))) / kLines);
            }
        }
    std::vector<float> taps(static_cast<std::size_t>(2 * reach + 1));
    double sum = 0.0;
    for (int i = -reach; i <= reach; ++i) sum += taps[static_cast<std::size_t>(i + reach)] = static_cast<float>(std::exp(-0.5 * i * i / (sigma * sigma)));
    for (float& t : taps) t = static_cast<float>(t / sum);
    std::vector<float> across(coverage.size(), 0.0f);
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            float v = 0.0f;
            for (int i = std::max(-reach, -x); i <= std::min(reach, width - 1 - x); ++i)
                v += taps[static_cast<std::size_t>(i + reach)] * coverage[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x + i)];
            across[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)] = v;
        }
    out.image = Image::Make(width, height);
    const float opacity = static_cast<float>(p.shadowOpacityByte) / 255.0f;
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            float v = 0.0f;
            for (int i = std::max(-reach, -y); i <= std::min(reach, height - 1 - y); ++i)
                v += taps[static_cast<std::size_t>(i + reach)] * across[static_cast<std::size_t>(y + i) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)];
            out.image.Pixel(x, y)[3] = opacity * v;
        }
    return out;
}

//@own: the layers' parts made on a context
PopoverLayers::PopoverLayers(Render::Context& context)
    : behind_(context), field_(context), coverage_(context), rimField_(context), borderField_(context) {}

//@own: the layers made
std::unique_ptr<PopoverLayers> PopoverLayers::Create(Render::Context& context) { return std::unique_ptr<PopoverLayers>(new PopoverLayers(context)); }

//@own: the picture behind, the glass in the popover's path and the content, under a mask of the path's coverage
bool PopoverLayers::Update(Render::LayerContext& layers, const PopoverPlacement& placement, const Image& backdrop, const std::string& key,
                           Appearance appearance, double scale, Render::Layer* content, std::optional<double> now, std::string* error, ActiveState state) {
    const Size size{placement.frame.width, placement.frame.height};
    const std::vector<Material::PathSegment> path = Material::PopoverPath({0.0, 0.0, size.width, size.height}, placement.edge, placement.position);
    namespace R = Material::Recipe;
    GlassShape shape = PopoverGlass(placement, appearance, scale, {});
    const GlassFieldRange range = GlassPathFieldRange(shape.configuration);
    const std::optional<Render::PathFieldImage> field = field_.Set(path, range.lo, range.hi, scale, error);
    if (!field) return false;
    const std::optional<Render::PathFieldImage> coverage = coverage_.SetCoverage(path, scale, error);
    if (!coverage) return false;
    shape.field = field;
    SetLayerFrame(root_, {0.0, 0.0, size.width, size.height});
    SetLayerFrame(body_, {0.0, 0.0, size.width, size.height});
    const bool live = backdrop.width == 0;
    if (!live) behind_.Show(key, backdrop, 0, 0, scale);
    glass_.Update(layers, {{shape}, std::nullopt, {}}, size, now);
    const auto show = [](Render::Layer& layer, const Render::PathFieldImage& image) {
        SetLayerFrame(layer, image.frame);
        layer.SetContentsScale(image.scale);
        layer.SetContents(image.texture, image.width, image.height);
    };
    show(mask_, *coverage);
    body_.SetMask(live ? nullptr : &mask_);
    std::vector<Render::Layer*> inside;
    if (!live) inside.push_back(&behind_.Root());
    inside.push_back(&glass_.Root());
    if (content != nullptr) inside.push_back(content);
    ArrangeSublayers(body_, inside);
    // The window's shadow record: the rim about the shape, under the window, and the inner rim, the Shadow layer's border, over it.
    const Material::ShadowLayerProperties p =
        Material::ShadowProperties(Material::ShadowRecordFor(appearance, state, scale, Material::ShadowType::Panel), scale);
    std::vector<Render::Layer*> order;
    if (p.rimWidth > 0.0 && p.rimOpacity > 0.0) {
        const std::optional<Render::PathFieldImage> rim = rimField_.SetRim(path, p.rimWidth, p.softRim, scale, error);
        if (!rim) return false;
        show(rim_, *rim);
        const float c = static_cast<float>((p.rimWhite ? 1.0 : 0.0) * p.rimOpacity);
        rim_.SetContentsMultiplyColor(c, c, c, static_cast<float>(p.rimOpacity));
        order.push_back(&rim_);
    }
    order.push_back(&body_);
    if (p.borderWidth > 0.0 && p.borderAlpha > 0.0) {
        const std::optional<Render::PathFieldImage> border = borderField_.SetInnerStroke(path, p.borderWidth, scale, error);
        if (!border) return false;
        show(border_, *border);
        const float c = static_cast<float>((p.borderWhite ? 1.0 : 0.0) * p.borderAlpha);
        border_.SetContentsMultiplyColor(c, c, c, static_cast<float>(p.borderAlpha));
        order.push_back(&border_);
    }
    ArrangeSublayers(root_, order);
    return true;
}

} // namespace Glassier::Components
