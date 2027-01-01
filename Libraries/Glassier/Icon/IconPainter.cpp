// An icon drawn as IconRendering draws one: its plate, then each group of layers from the back, whose glass bends what is behind it, casts a
// shadow, lets light through and is lit along its edges, then the plate's own lights.
#include "Icon/IconYear.h"
#include "Icon/PaintSteps.h"
#include "Icon/VectorArt.h"
#include "Material/ImageOps.h"

#include <Glassier/Icon/IconRendering.h>
#include <Glassier/Icon/IconScene.h>
#include <Glassier/Platform/ImageIo.h>
#include <Glassier/Render/GpuDevice.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <map>
#include <numbers>

namespace Glassier::Icon {

// A bitmap is a drawing of one picture.
struct IconArt::Impl {
    std::unique_ptr<VectorArt> art;
    bool bitmap{};
};

//@own: of what was read
IconArt::IconArt(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}

//@own: defined where Impl is complete
IconArt::~IconArt() = default;

//@own: an SVG drawing
std::shared_ptr<const IconArt> IconArt::Svg(std::string_view text, bool displayP3, std::string* error) {
    std::unique_ptr<VectorArt> art = ReadSvg(text, displayP3, error);
    return art ? std::make_shared<const IconArt>(std::make_unique<Impl>(std::move(art), false)) : nullptr;
}

//@own: a bitmap, a pixel to a point
std::shared_ptr<const IconArt> IconArt::Bitmap(std::span<const std::uint8_t> file, std::string* error) {
    Glassier::Image picture = LoadImageBytes(file, 0, error);
    if (picture.width <= 0 || picture.height <= 0) return nullptr;
    auto art = std::make_unique<VectorArt>();
    ArtNode node;
    node.picture = 0, node.pictureSize = {static_cast<double>(picture.width), static_cast<double>(picture.height)};
    art->box = {0, 0, node.pictureSize.width, node.pictureSize.height};
    art->nodes.push_back(std::move(node)), art->pictures.push_back(std::move(picture));
    return std::make_shared<const IconArt>(std::make_unique<Impl>(std::move(art), true));
}

//@own: the drawing's box
Size IconArt::NaturalSize() const { return {impl_->art->box.width, impl_->art->box.height}; }

//@own: what its reader left out
const std::vector<std::string>& IconArt::Notes() const { return impl_->art->notes; }

namespace {

using Sheet = PaintSteps::Sheet;
using Paint = PaintSteps::Paint;
using Stops = std::vector<ArtGradient::Stop>;

constexpr double kCanvas = 1024.0, kPlateRadius = 0.26;
constexpr double kShallow = 12.8, kDeep = 256.0;   // the glass's height at a depth of 0 and of 1
constexpr double kBlur = 64.0;                     // the standard deviation of the strongest blur behind the glass
constexpr double kVisible = 2.8;                   // standard deviations of a blur that are seen

//@own: a colour as its four numbers
Row RowOf(Color c) { return {c.r, c.g, c.b, c.a}; }

// A cubic from one stop to the next that does not go past either: the slopes at the two are the mean of those about them.
//@re D RenderBox smooth_color_coefficients
std::array<Row, 4> SmoothPiece(const Row& before, const Row& from, const Row& to, const Row& after) {
    std::array<Row, 4> out{};
    for (std::size_t i = 0; i < 4; ++i) {
        const float d0 = from[i] - before[i], d1 = to[i] - from[i], d2 = after[i] - to[i];
        const auto slope = [](float a, float b) {
            float m = (a < 0) != (b < 0) ? 0.0f : (a + b) * 0.5f;
            if (std::abs(m) > std::abs(3 * a)) m = 3 * a;
            if (std::abs(m) > std::abs(3 * b)) m = 3 * b;
            return m;
        };
        const float m1 = slope(d0, d1), m2 = slope(d1, d2), b0 = from[i] + m1 / 3, b1 = to[i] - m2 / 3;
        out[0][i] = from[i], out[1][i] = m1, out[2][i] = 3 * (from[i] - 2 * b0 + b1), out[3][i] = d1 + 3 * (b0 - b1);
    }
    return out;
}

//@own: a ramp's pieces as IconArt reads them; `smooth` only holds for stops evenly apart
void SetRamp(PaintSteps& steps, Paint& paint, const Stops& stops, bool smooth) {
    std::vector<Row> rows;
    for (std::size_t i = 0; i < stops.size() && smooth; ++i) smooth = stops.size() > 1 && std::abs(stops[i].at - static_cast<double>(i) / static_cast<double>(stops.size() - 1)) < 1e-4;
    for (std::size_t i = 0; i + 1 < stops.size(); ++i) {
        const double length = stops[i + 1].at - stops[i].at;
        if (!(length > 1e-9)) continue;
        const Row from = RowOf(stops[i].color), to = RowOf(stops[i + 1].color);
        rows.push_back({static_cast<float>(stops[i].at), static_cast<float>(1.0 / length), 0, 0});
        if (smooth) {
            const std::array<Row, 4> piece = SmoothPiece(i > 0 ? RowOf(stops[i - 1].color) : from, from, to, i + 2 < stops.size() ? RowOf(stops[i + 2].color) : to);
            rows.insert(rows.end(), piece.begin(), piece.end());
        } else {
            rows.insert(rows.end(), {from, Row{to[0] - from[0], to[1] - from[1], to[2] - from[2], to[3] - from[3]}, Row{}, Row{}});
        }
    }
    // Past the last stop its colour stays, also after a step at the very end.
    rows.insert(rows.end(), {Row{static_cast<float>(stops.back().at), 0, 0, 0}, RowOf(stops.back().color), Row{}, Row{}, Row{}});
    paint.ramp = steps.Add(rows), paint.pieces = static_cast<std::uint32_t>(rows.size() / 5);
}

//@own: a pixel's place along an axis
void SetAxis(Paint& paint, const Affine& toPaint, Point from, Point to) {
    const double x = to.x - from.x, y = to.y - from.y, k = 1.0 / (x * x + y * y);
    paint.kind = Paint::Linear;
    paint.across = {static_cast<float>((toPaint.a * x + toPaint.b * y) * k), static_cast<float>((toPaint.c * x + toPaint.d * y) * k), static_cast<float>(((toPaint.e - from.x) * x + (toPaint.f - from.y) * y) * k)};
}

//@own: a pixel's place by a transform
void SetPlace(Paint& paint, const Affine& t) {
    paint.across = {static_cast<float>(t.a), static_cast<float>(t.c), static_cast<float>(t.e)}, paint.down = {static_cast<float>(t.b), static_cast<float>(t.d), static_cast<float>(t.f)};
}

// The automatic gradient's two stops, in Display P3 and back: the colour itself, and one lighter or, for a light colour, darker.
//@re D IconRendering Icon.Fill.resolve
Stops AutomaticStops(Color color, const IconYear& year) {
    const Color c = DisplayP3FromSRGB(color);
    const double luma = 0.2126 * c.r + 0.7152 * c.g + 0.0722 * c.b;
    const double amount = luma <= 0.25 ? year.gradientDim : luma <= 0.5 ? year.gradientMidDim : luma <= 0.75 ? year.gradientMidBright : year.gradientBright;
    const auto moved = [&](float x) {
        const double stronger = x - 0.2 * (luma - x);
        return static_cast<float>(std::clamp(stronger + amount * (amount > 0 ? 1.0 - stronger : stronger), 0.0, 1.0));
    };
    Color other = SRGBFromDisplayP3({moved(c.r), moved(c.g), moved(c.b), 1});
    other.a = color.a;
    if (amount > 0) return {{0.0, other}, {1.0 - year.gradientBase, color}};
    return {{year.gradientBase, color}, {1.0, other}};
}

//@own: a fill's ramp; one stop of a plain colour
Stops StopsOf(const IconFill& fill, const IconYear& year) {
    const auto gray = [](double level) { return Color{static_cast<float>(level), static_cast<float>(level), static_cast<float>(level), 1}; };
    switch (fill.kind) {
        case IconFill::Kind::Solid: return {{0.0, fill.color}};
        case IconFill::Kind::AutomaticGradient: return AutomaticStops(fill.color, year);
        case IconFill::Kind::LinearGradient: return {{0.0, fill.color}, {1.0, fill.second}};
        case IconFill::Kind::SystemLight: return {{0.0, gray(year.lightTop)}, {1.0, gray(year.lightBottom)}};
        case IconFill::Kind::SystemDark: return {{0.0, gray(year.darkTop)}, {1.0, gray(year.darkBottom)}};
    }
    return {};
}

//@own: a fill over a rectangle of pixels; none when its axis is a point
std::optional<Paint> PaintOf(PaintSteps& steps, const Stops& stops, Point start, Point end, const Rect& over) {
    Paint paint;
    if (stops.size() == 1) return paint.color = stops[0].color, paint;
    const Point from{over.x + start.x * over.width, over.y + start.y * over.height}, to{over.x + end.x * over.width, over.y + end.y * over.height};
    if (from == to) return std::nullopt;
    SetAxis(paint, {}, from, to), SetRamp(steps, paint, stops, true);
    return paint;
}

// A picture's halves on the card, kept while the icons that are drawn use it.
struct KeptPicture {
    Render::BufferRange range;
    bool used = false;
};

} // namespace

struct IconPainter::Impl {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Render::Context> context;
    // By the drawing, which is held so that its address stays its own.
    std::map<std::pair<std::shared_ptr<const IconArt>, std::size_t>, KeptPicture> pictures;
    std::string failure;

    std::optional<Render::BufferRange> Picture(const std::shared_ptr<const IconArt>& art, std::size_t index);
};

//@own: the picture's pixels as the kernels read them
std::optional<Render::BufferRange> IconPainter::Impl::Picture(const std::shared_ptr<const IconArt>& art, std::size_t index) {
    const auto held = pictures.find({art, index});
    if (held != pictures.end()) return held->second.used = true, held->second.range;
    const Glassier::Image& picture = art->Read().art->pictures[index];
    const std::vector<std::uint16_t> halves = ToHalfFloatRgba(picture);
    const std::optional<Render::BufferRange> range = context->CreateConstant(std::as_bytes(std::span(halves)), &failure);
    if (range) pictures[{art, index}] = {*range, true};
    return range;
}

namespace {

// A drawing's shapes over an image.
struct ArtDrawer {
    enum class As { Itself, Silhouette };   // its own paints, or black wherever it is, as if nothing of it were translucent

    PaintSteps& steps;
    IconPainter::Impl& painter;
    std::shared_ptr<const IconArt> art;
    Affine toPixels;
    As as = As::Itself;
    const Paint* fill = nullptr;    // in place of the shapes' own
    bool paintsHidden = false;      // also over a shape that has none

    const VectorArt& Art() const { return *art->Read().art; }
    void Nodes(const Sheet& to, const std::vector<ArtNode>& nodes) const {
        for (const ArtNode& node : nodes) Node(to, node);
    }
    bool Fills(const ArtNode& node) const {
        const bool shows = node.fill.kind != ArtPaint::Kind::None && (node.fill.kind != ArtPaint::Kind::Solid || node.fill.color.a > 0);
        return fill ? shows || paintsHidden : shows;
    }
    bool Strokes(const ArtNode& node) const {
        const bool shows = node.strokeFill.kind != ArtPaint::Kind::None;
        return fill ? shows && (node.strokeFill.kind != ArtPaint::Kind::Solid || node.strokeFill.color.a > 0) : shows;
    }
    void Node(const Sheet& to, const ArtNode& node) const;
    void Bare(const Sheet& to, const ArtNode& node, double opacity) const;
    void Picture(const Sheet& to, const ArtNode& node, double opacity) const;
    std::optional<Paint> Resolved(const ArtPaint& paint, const Affine& place) const;
    bool Within(const ArtMask& clip, const ArtNode& node) const;
    std::array<Point, 2> InPixels(const std::array<Point, 2>& region) const;
    void Filtered(Sheet& drawn, const ArtFilter& filter) const;
};

//@own: a paint of the drawing's in pixels
std::optional<Paint> ArtDrawer::Resolved(const ArtPaint& paint, const Affine& place) const {
    Paint out;
    if (as == As::Silhouette) return out;
    if (paint.kind == ArtPaint::Kind::Solid) return out.color = paint.color, out;
    const std::optional<Affine> back = Inverse(place);
    if (!back) return std::nullopt;
    if (paint.kind == ArtPaint::Kind::Pattern) {
        const ArtPattern& pattern = *paint.pattern;
        const std::optional<Render::BufferRange> held = painter.Picture(art, pattern.picture);
        if (!held) return std::nullopt;
        const Glassier::Image& picture = Art().pictures[pattern.picture];
        const Affine toCell = pattern.toCell * *back, all = pattern.toPicture * toCell;
        const double taps = std::clamp(std::ceil(std::max(std::hypot(all.a, all.b), std::hypot(all.c, all.d)) - 0.01), 1.0, 8.0);
        const Affine& t = pattern.toPicture;
        const std::array rows{Row{static_cast<float>(picture.width), static_cast<float>(picture.height), static_cast<float>(taps), 1},
                              Row{static_cast<float>(t.a), static_cast<float>(t.c), static_cast<float>(t.e)}, Row{static_cast<float>(t.b), static_cast<float>(t.d), static_cast<float>(t.f)}};
        out.kind = Paint::Picture, out.picture = *held, out.ramp = steps.Add(rows), SetPlace(out, toCell);
        out.color.a = paint.color.a;   // how much of it shows
        return out;
    }
    const ArtGradient& gradient = *paint.gradient;
    const std::optional<Affine> toPaint = Inverse(gradient.toUser);
    if (!toPaint) return std::nullopt;
    const Affine all = *toPaint * *back;
    if (gradient.radial) {
        out.kind = Paint::Radial;
        SetPlace(out, Affine{1 / gradient.radius, 0, 0, 1 / gradient.radius, -gradient.middle.x / gradient.radius, -gradient.middle.y / gradient.radius} * all);
        double x = (gradient.focus.x - gradient.middle.x) / gradient.radius, y = (gradient.focus.y - gradient.middle.y) / gradient.radius;
        if (const double far = std::hypot(x, y); far > 0.999) x *= 0.999 / far, y *= 0.999 / far;
        out.color = {static_cast<float>(x), static_cast<float>(y), 0, 0};
    } else {
        SetAxis(out, all, gradient.from, gradient.to);
    }
    out.spread = static_cast<std::uint32_t>(gradient.spread);
    SetRamp(steps, out, gradient.stops, false);
    return out;
}

//@own: a picture where the node says, a pixel of room about it for its edge
void ArtDrawer::Picture(const Sheet& to, const ArtNode& node, double opacity) const {
    const Affine place = toPixels * node.place;
    const std::optional<Affine> back = Inverse(place);
    const std::optional<Render::BufferRange> held = back ? painter.Picture(art, *node.picture) : std::nullopt;
    if (!held) return;
    const double taps = std::clamp(std::ceil(std::max(std::hypot(back->a, back->b), std::hypot(back->c, back->d)) - 0.01), 1.0, 8.0);
    const std::array rows{Row{static_cast<float>(node.pictureSize.width), static_cast<float>(node.pictureSize.height), static_cast<float>(taps), 0}, Row{1, 0, 0}, Row{0, 1, 0}};
    Paint paint;
    paint.kind = Paint::Picture, paint.picture = *held, paint.ramp = steps.Add(rows), SetPlace(paint, *back);
    Extent box;
    for (const Point corner : {Point{0, 0}, Point{node.pictureSize.width, 0}, Point{0, node.pictureSize.height}, Point{node.pictureSize.width, node.pictureSize.height}}) box.Add(place(corner));
    const auto left = static_cast<float>(std::floor(box.left) - 1), right = static_cast<float>(std::ceil(box.right) + 1), top = static_cast<float>(std::floor(box.top) - 1), bottom = static_cast<float>(std::ceil(box.bottom) + 1);
    const std::array lines{Row{right, top, right, bottom}, Row{left, bottom, left, top}};
    steps.Shape(to, lines, false, paint, opacity);
}

//@own: what a node itself draws, without what it is cut by
void ArtDrawer::Bare(const Sheet& to, const ArtNode& node, double opacity) const {
    Nodes(to, node.children);
    if (node.picture) Picture(to, node, opacity);
    if (node.path.empty()) return;
    const Affine place = toPixels * node.place;
    const auto shape = [&](const std::vector<Row>& lines, bool evenOdd, const std::optional<Paint>& paint) {
        if (paint) steps.Shape(to, lines, evenOdd, *paint, paint->kind == Paint::Picture ? opacity * paint->color.a : opacity);
    };
    const bool filled = fill && as == As::Itself;
    if (Fills(node)) shape(FilledOutline(node.path, place), node.evenOdd, filled ? std::optional(*fill) : Resolved(node.fill, place));
    if (Strokes(node)) shape(StrokedOutline(node.path, node.stroke, place), false, filled ? std::optional(*fill) : Resolved(node.strokeFill, place));
}

//@own: whether a clip is one upright rectangle about all the node draws, and so cuts nothing
bool ArtDrawer::Within(const ArtMask& clip, const ArtNode& node) const {
    if (clip.nodes.size() != 1 || clip.nodes[0].clip || clip.nodes[0].path.size() != 1) return false;
    Extent box, own;
    for (const Material::PathSegment& s : clip.nodes[0].path[0].segments) {
        if (s.kind == Material::PathSegment::Kind::Cubic) return false;
        box.Add(clip.nodes[0].place(s.p[0]));
    }
    std::size_t corners = 0;
    for (const Material::PathSegment& s : clip.nodes[0].path[0].segments) {
        const Point p = clip.nodes[0].place(s.p[0]);
        if ((p.x != box.left && p.x != box.right) || (p.y != box.top && p.y != box.bottom)) return false;
        ++corners;
    }
    const auto strokes = [](const auto& self, const ArtNode& of) -> bool { return of.strokeFill.kind != ArtPaint::Kind::None || of.filter || std::ranges::any_of(of.children, [&](const ArtNode& child) { return self(self, child); }); };
    if (corners < 4 || strokes(strokes, node)) return false;
    AddExtent(own, node, {}, true);
    return own.Empty() || (own.left >= box.left - 1e-6 && own.top >= box.top - 1e-6 && own.right <= box.right + 1e-6 && own.bottom <= box.bottom + 1e-6);
}

//@own: a rectangle of the drawing's in pixels
std::array<Point, 2> ArtDrawer::InPixels(const std::array<Point, 2>& region) const { return {toPixels(region[0]), toPixels(region[1])}; }

//@own: the filter's last result in place of what was drawn
void ArtDrawer::Filtered(Sheet& drawn, const ArtFilter& filter) const {
    using Kind = ArtFilter::Step::Kind;
    std::vector<Sheet> results;
    Sheet alpha;
    const auto input = [&](int at) -> const Sheet* {
        if (at < 0) return nullptr;
        if (at == 0) return &drawn;
        if (at > 1) return &results[static_cast<std::size_t>(at - 2)];
        if (!alpha) alpha = steps.Clear(), steps.Blend(alpha, drawn, IconBlend::Normal, 1.0, true);
        return &alpha;
    };
    const double scale = std::sqrt(std::abs(toPixels.Determinant()));
    for (const ArtFilter::Step& step : filter.steps) {
        const Sheet *in = input(step.in), *under = input(step.under);
        Sheet out = steps.Clear();
        if (step.kind == Kind::Flood) {
            steps.Fill(out, {step.color.r * step.color.a, step.color.g * step.color.a, step.color.b * step.color.a, step.color.a});
        } else if (step.kind == Kind::Over) {
            if (under) steps.Blend(out, *under, IconBlend::Normal, 1.0);
            if (in) steps.Blend(out, *in, IconBlend::Normal, 1.0);
        } else if (in) {
            const double sigma = step.deviation * scale;
            if (sigma > 0.05) steps.Blur(out, *in, sigma, static_cast<int>(std::ceil(3.0 * sigma)), true);
            else steps.Blend(out, *in, IconBlend::Normal, 1.0);
        }
        results.push_back(std::move(out));
    }
    if (results.empty()) return;
    drawn = std::move(results.back());
    if (filter.region) {
        const std::array<Point, 2> region = InPixels(*filter.region);
        steps.Mask(drawn, nullptr, false, &region);
    }
}

//@own: a node over an image: by itself when nothing cuts it, else on an image of its own first
void ArtDrawer::Node(const Sheet& to, const ArtNode& node) const {
    const bool silhouette = as == As::Silhouette;
    if (!(node.opacity > 0) && !(fill && paintsHidden)) return;
    const double opacity = silhouette || fill ? 1.0 : std::min(node.opacity, 1.0);   // a layer's fill is all the colour its drawing has
    const bool several = !node.children.empty() || (Fills(node) && Strokes(node));
    const bool clips = node.clip && !Within(*node.clip, node), filters = node.filter && !silhouette;
    if (!clips && !node.mask && !filters && (opacity == 1.0 || !several)) return Bare(to, node, opacity);
    Sheet own = steps.Clear();
    Bare(own, node, 1.0);
    if (filters) Filtered(own, *node.filter);
    ArtDrawer cutter{.steps = steps, .painter = painter, .art = art, .toPixels = toPixels};
    if (clips) {
        const Sheet cut = steps.Clear();
        cutter.Nodes(cut, node.clip->nodes), steps.Mask(own, &cut, false, nullptr);
    }
    if (node.mask) {
        const Sheet cut = steps.Clear();
        cutter.Nodes(cut, node.mask->nodes);
        const std::optional<std::array<Point, 2>> region = node.mask->region ? std::optional(InPixels(*node.mask->region)) : std::nullopt;
        steps.Mask(own, &cut, node.mask->luminance, region ? &*region : nullptr);
    }
    steps.Blend(to, own, IconBlend::Normal, opacity);
}

// Elements over one another; one alone keeps its opacity apart, as the image's.
struct Gathered {
    Sheet image;
    double opacity = 1.0;
    int count = 0;

    void Add(PaintSteps& steps, Sheet element, double with, IconBlend mode) {
        if (count++ == 0) return image = std::move(element), opacity = with, void();
        if (count == 2) {
            Sheet both = steps.Clear();
            steps.Blend(both, image, IconBlend::Normal, opacity);
            image = std::move(both), opacity = 1.0;
        }
        steps.Blend(image, element, mode, with);
    }
};

// One icon on its way.
struct SceneDrawer {
    const IconScene& scene;
    const IconRequest& request;
    IconPainter::Impl& painter;
    const IconYear& year = IconYearOf(request.year26);
    PaintSteps steps{request.side};
    double k = request.side / kCanvas;
    bool colors = request.look == IconLook::Light || request.look == IconLook::Dark;
    bool tintedDark = request.look == IconLook::TintedDark;
    bool clear = !colors && !tintedDark && year.clearLooks;
    LightSet brightness = LightSet::Default;
    Sheet icon{};

    std::vector<Row> Lights(std::span<const EdgeLight> lights, bool plate, bool outside, double opacity) const;
    double Reach(const EdgeLight& light) const { return std::max(light.distance * k, light.leastDistance); }
    LightSet Lit() const { return colors ? brightness : clear ? LightSet::Clear : LightSet::Screened; }
    std::vector<Row> PlateOutline() const;
    bool Background(const std::vector<Row>& outline);
    void Group(const IconGroup& group);
    void Translucent(Gathered& image, const Sheet& field, double translucency, const Extent& frame);
    bool Draw(std::vector<std::uint8_t>& rgba, std::string* error);
};

//@re D IconRendering _glassHighlight
std::vector<Row> SceneDrawer::Lights(std::span<const EdgeLight> lights, bool plate, bool outside, double opacity) const {
    std::vector<Row> out;
    for (const EdgeLight& light : lights) {
        const double height = Reach(light);
        double inset = plate ? 0.0 : std::max(light.inset * k, light.leastInset), curvature = light.curvature, shown = light.opacity;
        if (outside && light.Dark() && light.outside >= 0) inset -= height, curvature = 0, shown = light.outside;
        shown *= opacity;
        if (clear && plate && light.Dark()) continue;
        if (!(shown > 0) || !(height > 0)) continue;
        const double angle = light.angle + year.lightFrom, cosine = std::cos(light.spread);
        const bool around = plate ? std::abs(light.spread / (2 * std::numbers::pi) - 0.5) < 1e-6 : light.spread > std::numbers::pi || (static_cast<float>(cosine) == -1.0f && light.bias == 1.0);
        Row color{static_cast<float>(light.brightness), static_cast<float>(light.brightness), static_cast<float>(light.brightness), 0};
        IconBlend mode = plate && year.year26 ? IconBlend::Normal : light.Dark() ? IconBlend::PlusDarker : IconBlend::PlusLighter;
        // A clear icon's channels are how much of what is behind it is lit, darkened and lit at the edges.
        if (clear && plate) color = {0.7f, 0, 0, 0};
        else if (clear) color = {1, 0, light.Dark() ? 1.0f : 0.0f, 0}, mode = light.Dark() ? IconBlend::Multiply : IconBlend::Screen;
        color[3] = static_cast<float>(mode);
        const Vibrancy moves = light.Dark() ? Vibrancy{-0.15, 0.7, 1.25} : Vibrancy{0.2, 1.2, 1.25};
        out.push_back({static_cast<float>(inset), static_cast<float>(height), static_cast<float>(inset < 0 ? 0.0 : curvature), static_cast<float>(cosine)});
        out.push_back({static_cast<float>(std::sin(angle)), static_cast<float>(std::cos(angle)), static_cast<float>(1.0 / light.bias - 2.0), static_cast<float>(shown)});
        out.push_back(color);
        out.push_back({static_cast<float>(moves.low), static_cast<float>(moves.high), static_cast<float>(moves.chroma), around ? 1.0f : 0.0f});
    }
    return out;
}

//@re D RenderBox RB::Path::Mapper::add_rounded_rect
std::vector<Material::PathSegment> RoundedPlate(const Rect& rect, double radius) {
    const double x0 = rect.x, y0 = rect.y, x1 = x0 + rect.width, y1 = y0 + rect.height;
    const double r = std::min({radius, rect.width / 2, rect.height / 2});
    // How far along each edge a corner's curve begins: less of it where the edge has no room.
    struct Way {
        double extent, control, shoulder;
    };
    const auto way = [&](double edge) {
        const double room = std::clamp((edge - 2 * r) / (2 * r * 0.528664947), 0.0, 1.0);
        return Way{1 + 0.528664947 * room, 0.959999979 + 0.128490031 * room, 0.819999993 + 0.0484070182 * room};
    };
    const Way across = way(rect.width), down = way(rect.height);
    using Kind = Material::PathSegment::Kind;
    std::vector<Material::PathSegment> out{{Kind::Move, {{x1, (y0 + y1) / 2}}}};
    // From the corner `c`, along `e` where the outline comes in and along `f` where it leaves.
    const auto corner = [&](Point c, Point e, const Way& in, Point f, const Way& away) {
        const auto at = [&](double i, double o) { return Point{c.x + (e.x * i + f.x * o) * r, c.y + (e.y * i + f.y * o) * r}; };
        constexpr double kFar = 0.631493985652924, kNear = 0.0749114006757736, kOut = 0.372824013233185, kIn = 0.169060006737709;
        out.push_back({Kind::Line, {at(in.extent, 0)}});
        out.push_back({Kind::Cubic, {at(in.control, 0), at(in.shoulder, 0), at(kFar, kNear)}});
        out.push_back({Kind::Cubic, {at(kOut, kIn), at(kIn, kOut), at(kNear, kFar)}});
        out.push_back({Kind::Cubic, {at(0, away.shoulder), at(0, away.control), at(0, away.extent)}});
    };
    corner({x1, y1}, {0, -1}, down, {-1, 0}, across);
    corner({x0, y1}, {1, 0}, across, {0, -1}, down);
    corner({x0, y0}, {0, 1}, down, {1, 0}, across);
    corner({x1, y0}, {-1, 0}, across, {0, 1}, down);
    return out;
}

//@own: the plate's outline in pixels: a continuous square, or watchOS's round one half a pixel in
std::vector<Row> SceneDrawer::PlateOutline() const {
    const double side = request.side;
    const Rect rect = scene.circle ? Rect{0.5, 0.5, side - 1, side - 1} : Rect{0, 0, side, side};
    const double radius = std::min(scene.circle ? side / 2 : kPlateRadius * side, rect.width / 2);
    ArtPath path;
    path.push_back({RoundedPlate(rect, radius), true});
    return FilledOutline(path, {});
}

//@own: the plate's fill, and how bright it is; whether there is anything of it
bool SceneDrawer::Background(const std::vector<Row>& outline) {
    if (!scene.background) return false;
    Stops stops = clear ? Stops{{0.0, {0, 1, 0, 1}}} : StopsOf(*scene.background, year);
    const double side = request.side;
    const std::optional<Paint> paint = PaintOf(steps, stops, {0, 0}, {0, 1}, {0, 0, side, side});
    if (!paint) return false;
    steps.Shape(icon, outline, false, *paint, 1.0);
    double darkest = 1e9, lightest = -1e9;
    for (const ArtGradient::Stop& stop : stops) {
        const double light = (std::max({stop.color.r, stop.color.g, stop.color.b}) + std::min({stop.color.r, stop.color.g, stop.color.b})) / 2.0;
        darkest = std::min(darkest, light), lightest = std::max(lightest, light);
    }
    if (colors) brightness = lightest > year.bright ? LightSet::Bright : (year.dimByLightest ? lightest : darkest) < year.dim ? LightSet::Dim : LightSet::Default;
    return std::ranges::any_of(stops, [](const ArtGradient::Stop& stop) { return stop.color.a > 0; });
}

//@re D IconRendering TranslucencyEffect
void SceneDrawer::Translucent(Gathered& image, const Sheet& field, double translucency, const Extent& frame) {
    const double lower = 1.0 - translucency;
    if (year.simpleTranslucency) {
        constexpr std::size_t kPieces = 16;
        const auto at = [&](std::size_t i) {
            const double a = 1.0 - translucency * static_cast<double>(std::min(i, kPieces)) / kPieces;
            return Row{static_cast<float>(a * a * (3.0 - 2.0 * a))};
        };
        std::vector<Row> rows{{static_cast<float>(frame.top), static_cast<float>(frame.bottom - frame.top), 0, 0}};
        for (std::size_t i = 0; i < kPieces; ++i) {
            const std::array<Row, 4> piece = SmoothPiece(at(i > 0 ? i - 1 : 0), at(i), at(i + 1), at(i + 2));
            rows.push_back({piece[0][0], piece[1][0], piece[2][0], piece[3][0]});
        }
        return steps.Translucency(image.image, field, rows, kPieces);
    }
    const double grow = (request.side + 2.0) / request.side;
    const std::array rows{Row{static_cast<float>(frame.top * grow - 1), static_cast<float>((frame.bottom - frame.top) * grow), static_cast<float>(25.8 * k), 0},
                          Row{static_cast<float>(lower), 1, 0.61f, static_cast<float>(1.0 - 0.8 * translucency)}};
    steps.Translucency(image.image, field, rows, 0);
}

//@own: a group over the icon, in the order FinalizedIcon's is drawn in
void SceneDrawer::Group(const IconGroup& group) {
    const double side = request.side, strength = year.refraction * std::clamp(group.refraction, -1.0, 1.0);
    const bool lit = group.specular != IconGroup::Specular::Off, translucent = group.translucency > 0, refracts = strength != 0, blurs = group.blur > 0;
    const std::span<const EdgeLight> lights = year.Glyph(Lit());
    double reach = 0;
    for (const EdgeLight& light : lights) reach = lit ? std::max(reach, Reach(light)) : 0;
    std::size_t glass = 0;
    for (const IconLayer& layer : group.layers) glass += layer.glass && layer.art ? 1 : 0;
    const bool plain = glass < group.layers.size(), combined = group.combined && glass > 1;

    const IconGroup::Shadow style = group.shadow != IconGroup::Shadow::None && !colors ? IconGroup::Shadow::Neutral : group.shadow;
    const bool neutral = style == IconGroup::Shadow::Neutral;
    const double shadow = style == IconGroup::Shadow::None ? 0.0 : group.shadowOpacity * (neutral ? year.shadowNeutral : year.shadowVibrant) * group.opacity;
    const auto translucentFill = [&](const IconLayer& layer) { return layer.fill && !layer.art->Read().bitmap && std::ranges::any_of(StopsOf(*layer.fill, year), [](const ArtGradient::Stop& stop) { return stop.color.a < 1; }); };
    const bool ofGlass = year.shadowRing > 0;
    const bool apart = shadow > 0 && ((ofGlass && plain) || (year.shadowOfOpaqueFill && std::ranges::any_of(group.layers, [&](const IconLayer& layer) { return layer.art && (layer.glass || !ofGlass) && translucentFill(layer); })));

    Gathered image, source;
    int casts = 0;
    Sheet field, together;
    bool joined = true;   // nothing joins the glass of a combined group after a bitmap
    Extent frame;
    for (auto layer = group.layers.rbegin(); layer != group.layers.rend(); ++layer) {
        if (!layer->art) continue;
        const IconArt::Impl& read = layer->art->Read();
        const Rect& box = read.art->box;
        const double scale = group.place.scale * layer->place.scale, s = scale * k;
        const double x = ((kCanvas - box.width * scale) / 2 + group.place.scale * layer->place.x + group.place.x) * k, y = ((kCanvas - box.height * scale) / 2 + group.place.scale * layer->place.y + group.place.y) * k;
        ArtDrawer drawer{.steps = steps, .painter = painter, .art = layer->art, .toPixels = {s, 0, 0, s, x - s * box.x, y - s * box.y}, .paintsHidden = year.paintsHiddenFills};
        Extent drawn;
        if (layer->glass || layer->fill)
            for (const ArtNode& node : read.art->nodes) AddExtent(drawn, node, drawer.toPixels, true);
        if (drawn.Empty()) drawn.Add({x, y}), drawn.Add({x + s * box.width, y + s * box.height});
        if (layer->glass) {
            const auto within = [&](Point p) { return read.bitmap ? p : Point{std::clamp(p.x, 0.0, side), std::clamp(p.y, 0.0, side)}; };
            const Point first = within({drawn.left, drawn.top}), last = within({drawn.right, drawn.bottom});
            if (last.x > first.x && last.y > first.y) frame.Add(first), frame.Add(last);
        }
        if (!(layer->opacity > 0)) continue;
        std::optional<Paint> paint;
        Stops stops;
        Rect over{};
        if (layer->fill && !read.bitmap) {
            stops = StopsOf(*layer->fill, year);
            const bool system = layer->fill->kind == IconFill::Kind::SystemLight || layer->fill->kind == IconFill::Kind::SystemDark, placed = layer->fill->kind == IconFill::Kind::LinearGradient;
            // A gradient goes over what is drawn, not over the canvas of the drawing.
            over = system && year.systemFillsWholeCanvas ? Rect{0, 0, side, side} : Rect{drawn.left, drawn.top, drawn.right - drawn.left, drawn.bottom - drawn.top};
            const auto made = [&](const Stops& of) { return PaintOf(steps, of, placed ? layer->fill->start : Point{0, 0}, placed ? layer->fill->end : Point{0, 1}, over); };
            paint = made(stops);
            if (!paint) continue;
            drawer.fill = &*paint;
        }
        Sheet element = steps.Clear();
        if (drawer.fill && translucentFill(*layer)) {
            // The drawing cuts its fill as one shape: where its parts overlap the fill is there once.
            const Paint whole;
            const Sheet cut = steps.Clear();
            ArtDrawer shape = drawer;
            shape.fill = &whole, shape.Nodes(cut, read.art->nodes);
            const auto end = static_cast<float>(side);
            const std::array lines{Row{end, 0, end, end}, Row{0, end, 0, 0}};
            steps.Shape(element, lines, false, *paint, 1.0);
            steps.Mask(element, &cut, false, nullptr);
        } else {
            drawer.Nodes(element, read.art->nodes);
        }
        if (shadow > 0 && (layer->glass || !ofGlass)) {
            if (apart) {
                Sheet cast = steps.Clear();
                if (year.shadowOfOpaqueFill && translucentFill(*layer)) {
                    for (ArtGradient::Stop& stop : stops) stop.color.a = 1;
                    const bool placed = layer->fill->kind == IconFill::Kind::LinearGradient;
                    const std::optional<Paint> opaque = PaintOf(steps, stops, placed ? layer->fill->start : Point{0, 0}, placed ? layer->fill->end : Point{0, 1}, over);
                    ArtDrawer again = drawer;
                    again.fill = &*opaque, again.Nodes(cast, read.art->nodes);
                } else {
                    steps.Blend(cast, element, IconBlend::Normal, 1.0);
                }
                source.Add(steps, std::move(cast), layer->opacity, casts == 0 ? IconBlend::Normal : layer->blend);
            }
            ++casts;
        }
        image.Add(steps, std::move(element), layer->opacity, image.count == 0 ? IconBlend::Normal : layer->blend);
        if (!layer->glass || !(lit || translucent || refracts || blurs)) continue;
        drawer.as = ArtDrawer::As::Silhouette;
        if (combined) {
            if (!joined) continue;
            if (!together) together = steps.Clear();
            drawer.Nodes(together, read.art->nodes), joined = !read.bitmap;
            continue;
        }
        const Sheet silhouette = steps.Clear();
        drawer.Nodes(silhouette, read.art->nodes);
        Sheet own = steps.Field(silhouette);
        if (field) steps.Stack(field, own, reach, year.nearestField);
        else field = std::move(own);
    }
    if (image.count == 0) return;
    if (together) field = steps.Field(together), together = {};
    const bool framed = !frame.Empty();
    if (!framed) frame.Add({0, 0}), frame.Add({side, side});

    if (field && refracts) steps.Refract(icon, field, (kShallow + (kDeep - kShallow) * std::clamp(group.depth, 0.0, 1.0)) * k, -strength * k);

    Sheet cast;
    const double castOpacity = shadow * (apart ? source.opacity : image.opacity);
    const Point away{year.shadowX * k, year.shadowY * k};
    if (castOpacity > 0 && casts > 0) {
        const Sheet& of = apart ? source.image : image.image;
        Sheet sharp = steps.Take();
        {
            const Sheet ring = ofGlass ? steps.Ring(of, year.shadowRing * k) : Sheet{};
            steps.Shadow(sharp, of, ofGlass ? &ring : nullptr, neutral, year.shadowBrightness);
        }
        cast = steps.Take();
        const double sigma = year.shadowBlur * k;
        steps.Blur(cast, sharp, sigma, static_cast<int>(std::ceil(kVisible * sigma)), false);
        steps.BlendMoved(icon, cast, !neutral && brightness == LightSet::Dim ? year.shadowOnDim : year.shadowBlend, castOpacity, away, nullptr);
    }
    if (field && framed && blurs) {
        // The glass blurs the group's own shadow with what is beneath it.
        const double sigma = std::min(group.blur, 1.0) * kBlur * k;
        const Sheet seen = steps.Take();
        steps.Blur(seen, icon, sigma, static_cast<int>(std::ceil(kVisible * sigma)), false);
        steps.Behind(icon, seen, field);
    }
    if (field && translucent) Translucent(image, field, std::min(group.translucency, 1.0), frame);
    const double opacity = image.opacity * group.opacity;
    if (clear) steps.BlendClear(icon, image.image, group.blend, opacity);
    else steps.Blend(icon, image.image, group.blend, opacity);
    if (cast && year.shadowOverContent && group.blend == IconBlend::Normal) {
        const double over = std::clamp(group.translucency / 0.3, 0.0, 1.0) * (neutral ? 0.2 : 0.5) * opacity;
        if (over > 0) steps.BlendMoved(icon, cast, IconBlend::Multiply, castOpacity * over, away, &image.image);
    }
    if (!field || !lit) return;
    if (year.glowOpacity > 0 && framed && group.opacity > 0)
        steps.Glow(icon, field, {static_cast<float>(year.glowRadius * k), 0, static_cast<float>(year.glowOpacity * group.opacity), static_cast<float>(reach)},
                   {static_cast<float>(frame.left - 1), static_cast<float>(frame.top - 1), static_cast<float>(frame.right + 1), static_cast<float>(frame.bottom + 1)});
    steps.Light(icon, field, Lights(lights, false, group.specular == IconGroup::Specular::Outside, group.opacity), false, year.lightsMoveColor && !clear);
}

//@own: the whole icon
bool SceneDrawer::Draw(std::vector<std::uint8_t>& rgba, std::string* error) {
    icon = steps.Clear();
    const std::vector<Row> outline = PlateOutline();
    const bool plate = Background(outline);
    const Sheet shape = steps.Clear(), ground = steps.Clear();
    steps.Shape(shape, outline, false, {}, 1.0), steps.Blend(ground, icon, IconBlend::Normal, 1.0);
    for (auto group = scene.groups.rbegin(); group != scene.groups.rend(); ++group) Group(*group);
    // No group shows outside the icon's own shape.
    if (!request.whole) steps.Outside(icon, ground, shape);
    if (tintedDark && !year.tintsPlateLights) steps.Tint(icon, request.tint);
    if (plate) {
        const LightSet set = !year.plateByAppearance ? Lit() : request.look == IconLook::Dark || tintedDark ? LightSet::Dim : LightSet::Default;
        const Sheet field = steps.Field(shape);
        steps.Light(icon, field, Lights(year.Plate(set), true, false, 1.0), true, false);
    }
    if (tintedDark && year.tintsPlateLights) steps.Tint(icon, request.tint);
    // The glass under an icon without its colours: what is behind it, lighter and stronger, or darker and weaker.
    const bool dark = tintedDark || request.look == IconLook::ClearDark;
    const Vibrancy through = dark ? Vibrancy{0.05, 0.3, 0.8} : Vibrancy{0.12, 1.0, 1.2};
    const Color& b = request.behind;
    const double luma = 0.2126 * b.r + 0.7152 * b.g + 0.0722 * b.b, level = (through.high - through.low) * luma + through.low;
    const double blue = through.chroma * (-0.1146 * b.r - 0.3854 * b.g + 0.5 * b.b), red = through.chroma * (0.5 * b.r - 0.4542 * b.g - 0.0458 * b.b);
    const auto held = [](double value) { return static_cast<float>(std::clamp(value, 0.0, 1.0)); };
    steps.Finish(icon, plate || !colors ? &shape : nullptr, colors ? PaintSteps::Over::Nothing : clear ? PaintSteps::Over::ClearGlass : PaintSteps::Over::Glass, b,
                 {held(level + 1.5748 * red), held(level - 0.1873 * blue - 0.4681 * red), held(level + 1.8556 * blue), 1});
    return painter.failure.empty() && steps.Run(*painter.context, rgba, error);
}

} // namespace

//@own: of what Create made
IconPainter::IconPainter(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}

//@own: defined where Impl is complete
IconPainter::~IconPainter() = default;

//@own: a context of its own over the device
std::unique_ptr<IconPainter> IconPainter::Create(std::shared_ptr<Platform::GpuDevice> gpu, std::string* error) {
    auto impl = std::make_unique<Impl>();
    impl->gpu = gpu;
    impl->context = Render::Context::Create(std::move(gpu), error);
    if (!impl->context) return nullptr;
    return std::unique_ptr<IconPainter>(new IconPainter(std::move(impl)));
}

//@own: one icon; the pictures it does not use let go
bool IconPainter::Paint(const IconScene& scene, const IconRequest& request, std::vector<std::uint8_t>& rgba, std::string* error) {
    if (request.side < 1 || request.side > 8192) {
        if (error) *error = "An icon is from 1 to 8192 pixels wide";
        return false;
    }
    for (auto& [of, picture] : impl_->pictures) picture.used = false;
    impl_->failure.clear();
    const bool drawn = SceneDrawer{.scene = scene, .request = request, .painter = *impl_}.Draw(rgba, error);
    if (!drawn && error && error->empty()) *error = impl_->failure;
    std::erase_if(impl_->pictures, [&](const auto& held) {
        if (!held.second.used) impl_->context->ReleaseConstant(held.second.range);
        return !held.second.used;
    });
    return drawn;
}

} // namespace Glassier::Icon
