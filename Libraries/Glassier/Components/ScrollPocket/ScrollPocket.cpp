// Addresses are AppKit's.
#include <Glassier/Components/ScrollPocket.h>
#include <Glassier/Components/ProgressIndicator.h>

#include <Glassier/Render/Filter.h>

#include <Glassier/Material/ColorMatrix.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace Glassier::Components {

namespace {

// setState:animated: (0x18b47e704), seconds.
constexpr double kShow = 0.25, kHide = 0.4;
// ThinFilmBackgroundReplay's opacity (0x18b45e6d8).
constexpr double kReplayLight = 0.5, kReplayDark = 0.6;
// ThinFilmContentBlurFill (0x18b45e6d8).
constexpr double kSaturation = 1.25, kBrightness = 0.03, kRadius = 2.0, kRadiusGrowth = 0.5, kFillRadius = 16.0;
constexpr double kInnerPart = 0.25, kInnerPartToolbar = 0.4, kRampLength = 64.0;
// The separator (0x18b462d2c, 0x18b462aec).
constexpr double kSeparatorLight = 0.1, kSeparatorDark = 0.07;
// The soft pocket (0x18b45f254): what being on adds to its height, the blur's radius and where it begins and ends from the inner edge, the
// replay's part and its own places under window buttons.
constexpr double kSoftGrowth = 10.0, kSoftRadius = 1.0, kSoftBlurStart = 10.0, kSoftBlurEnd = 40.0, kSoftReplay = 0.85, kSoftReplayStart = 0.5, kSoftReplayEnd = 30.5;
// The hard one (0x18b45f850).
constexpr double kHardSaturation = 1.25, kHardBias = 0.03, kHardReplay = 0.85, kHardRadius = 6.0;
constexpr float kHardScale = 0.25f;
// Reduced transparency's replay over no background (0x18b46198c), and its capture's scale.
constexpr double kReducedRadius = 16.0;
constexpr float kReducedScale = 0.25f;
// The palette's (0x18b45fe78): how much of the pocket is past it for a blur without other elements, the blur's radius (0x18b7d7770) and the replay's part.
constexpr double kPaletteRest = 21.0, kPaletteRadius = 3.5992801439712059, kPaletteReplay = 0.85;
// The palette's rectangle (0x18b490cc0): what each glass is widened by, what the pocket is narrowed by after that, how close to the furthest edge.
constexpr double kPaletteReach = 8.0, kPaletteInset = 20.0, kPaletteLevel = 4.0;
// The glass's (0x18b4610d8).
constexpr double kGlassGrowth = 20.0, kGlassEnd = 0.8, kGlassRadius = 2.0;
constexpr float kGlassScale = 0.125f;

//@re D QuartzCore +[CAMediaTimingFunction functionWithName:]
double Timed(ScrollPocketTiming timing, double part) {
    switch (timing) {
    case ScrollPocketTiming::EaseOut: return TimingFunctionAt(EaseOutPoints, part, 1.0);
    case ScrollPocketTiming::EaseInEaseOut: return Runtime::EaseInOutFraction(part, 1.0);
    default: return part;
    }
}

//@own: a column of a mask, `part` of each place from the outer edge (0) to the inner (1), in alpha and red
template <typename Part>
Image MaskColumn(double scale, Part part) {
    const int length = std::max(static_cast<int>(scale), 1) * 128;
    Image image = Image::Make(1, length);
    for (int i = 0; i < length; ++i) {
        float* const texel = image.rgba.data() + static_cast<std::size_t>(i) * 4;
        texel[0] = texel[1] = texel[2] = texel[3] = static_cast<float>(part(static_cast<double>(i) / (length - 1)));
    }
    return image;
}

//@re D AppKit sub_18B464224
std::shared_ptr<Render::Filter> ToneFilter(double saturation, double bias) {
    Material::Filter::ColorMatrix tone;
    const float none[4] = {};
    tone.set_ycc_composite(static_cast<float>(1.0 + bias), static_cast<float>(bias), static_cast<float>(saturation), none);
    auto matrix = Render::Filter::Make(Render::Filter::kColorMatrix);
    matrix->values.set_numbers("inputColorMatrix", std::vector<double>(std::begin(tone.m), std::end(tone.m)));
    return matrix;
}

//@re D AppKit sub_18B463B64
std::shared_ptr<Render::Filter> GaussianBlur(double radius) {
    auto blur = Render::Filter::Make(Render::Filter::kGaussianBlur);
    blur->values.set_numbers("inputRadius", {radius});
    blur->values.set_numbers("inputNormalizeEdges", {1.0});
    return blur;
}

// A plain colour through the same matrix (rows of five: r, g, b, a, 1).
//@own: the colour matrix of a flat layer, on its colour
Color Toned(const Color& c, double saturation, double bias) {
    Material::Filter::ColorMatrix tone;
    const float none[4] = {};
    tone.set_ycc_composite(static_cast<float>(1.0 + bias), static_cast<float>(bias), static_cast<float>(saturation), none);
    const auto row = [&](int r) {
        const float* const m = std::begin(tone.m) + r * 5;
        return std::clamp(m[0] * c.r + m[1] * c.g + m[2] * c.b + m[3] * c.a + m[4], 0.0f, 1.0f);
    };
    return {row(0), row(1), row(2), c.a};
}

} // namespace

// 1 from the outer edge to the ramp, which eases in and out to the inner part; the fill whole.
//@re D AppKit sub_18B495384
Image ScrollPocketMask(double height, bool toolbar, double scale) {
    const int length = std::max(static_cast<int>(scale), 1) * 128;
    const double ramp = std::min(1.0, kRampLength / height), inner = toolbar ? kInnerPartToolbar : kInnerPart;
    Image image = Image::Make(1, length);
    for (int i = 0; i < length; ++i) {
        const double at = static_cast<double>(i) / (length - 1);
        const double part = at <= 1.0 - ramp ? 1.0 : 1.0 + (inner - 1.0) * Runtime::EaseInOutFraction((at - (1.0 - ramp)) / ramp, 1.0);
        float* const texel = image.rgba.data() + static_cast<std::size_t>(i) * 4;
        texel[0] = static_cast<float>(std::floor(part * 255.0) / 255.0), texel[1] = 1.0f, texel[2] = 0.0f, texel[3] = 1.0f;
    }
    return image;
}

//@re D AppKit -[NSScrollPocket setState:animated:]
void ScrollPocket::SetShown(bool shown, bool animated) {
    const double target = shown ? 1.0 : 0.0;
    if (shown_.Target() == target) return;
    shown_.SetTarget(target, Runtime::ValueAnimation::EaseInOut(animated ? (shown ? kShow : kHide) : 0.0));
}

//@own: the switch on the host's clock
void ScrollPocket::Advance(double now) {
    if (now_) shown_.Advance(std::max(now - *now_, 0.0)), uncovered_.Advance(std::max(now - *now_, 0.0));
    now_ = now;
}

// The matrix (0x18b464224): the luma lifted by the brightness, the chroma by the saturation; then the blur and its fill.
// Over no opaque background there is no matrix: the saturation is 1 and the brightness 0.
//@re D AppKit sub_18B45E6D8
void ScrollPocket::SetFilters(double height, Appearance appearance, bool toned) {
    if (filtered_ == std::tuple(height, appearance, toned)) return;
    filtered_ = {height, appearance, toned};
    const bool dark = appearance == Appearance::Dark;
    auto blur = Render::Filter::Make(Render::Filter::kVariableBlur);
    blur->values.set_numbers("inputRadius", {kRadius + kRadiusGrowth * std::clamp((height - 52.0) / 38.0, 0.0, 1.0)});
    blur->values.set_numbers("inputNormalizeEdges", {1.0});
    blur->values.set_numbers("inputBlurFillBlurRadius", {kFillRadius});
    blur->values.set_numbers("inputBlurFillDarkenOpacity", {dark ? 0.6 : 0.4});
    blur->values.set_numbers("inputBlurFillLightenOpacity", {dark ? 0.4 : 0.6});
    blur->values.set_numbers("inputBlurFillNormalOpacity", {dark ? 0.0 : 0.25});
    blur->SetSourceSublayerName("mask");
    if (toned) backdrop_.SetFilters({ToneFilter(kSaturation, kBrightness), blur});
    else backdrop_.SetFilters({blur});
}

// sub_18B45AA9C's branches in their order.
//@re D AppKit sub_18B45AA9C
ScrollPocketRecipe ScrollPocketRecipeOf(ScrollPocketStyle style, const ScrollPocketElements& elements, bool opaque, bool reduceTransparency, bool gap, bool palette) {
    using enum ScrollPocketRecipe;
    if (style == ScrollPocketStyle::Opaque) return Opaque;
    if (reduceTransparency) return ReducedTransparency;
    if (style == ScrollPocketStyle::Hard) return Hard;
    if (palette) return Palette;
    if (!elements.controls && !elements.title && !elements.widgets) return gap ? Glass : None;
    if (elements.controls || elements.title) return ThinFilm;
    if (!opaque) return Soft;
    if (elements.widgets) return ThinFilm;
    if (elements.sticky) return Conditional;
    return style == ScrollPocketStyle::Soft ? Soft : None;
}

//@re D AppKit sub_18B490CC0
std::optional<ScrollPocketPalette> ScrollPocketPaletteOf(std::span<const Rect> glass, const std::optional<Rect>& title, Size pocket) {
    std::vector<Rect> over;
    double furthest = 0.0;
    for (const Rect& g : glass) {
        if (g.width <= 0.0 || g.height <= 0.0 || g.x >= pocket.width || g.x + g.width <= 0.0 || g.y >= pocket.height || g.y + g.height <= 0.0) continue;
        furthest = over.empty() ? g.y + g.height : std::max(furthest, g.y + g.height);
        over.push_back(g);
    }
    if (title && title->y + title->height > furthest) return std::nullopt;
    std::erase_if(over, [&](const Rect& g) { return std::fabs(g.y + g.height - furthest) >= kPaletteLevel; });
    if (over.empty()) return std::nullopt;
    // The widened glasses, joined where they meet: one run of them has to hold the pocket's width less its ends.
    std::sort(over.begin(), over.end(), [](const Rect& a, const Rect& b) { return a.x < b.x; });
    const double from = kPaletteInset - kPaletteReach, to = pocket.width + kPaletteReach - kPaletteInset;
    double begin = 0.0, end = 0.0, nearest = furthest;
    bool holds = false;
    for (std::size_t i = 0; i < over.size(); ++i) {
        const double left = over[i].x - kPaletteReach, right = over[i].x + over[i].width + kPaletteReach;
        if (i == 0 || left > end) begin = left, end = right;
        else end = std::max(end, right);
        holds = holds || (begin <= from && to <= end);
        nearest = std::min(nearest, over[i].y);
    }
    const ScrollPocketPalette palette{std::clamp(nearest, 0.0, pocket.height), std::clamp(furthest, 0.0, pocket.height)};
    // Only one whole over the title (0x18b45aa9c).
    if (!holds || palette.from == palette.to || (title && palette.to > title->y)) return std::nullopt;
    return palette;
}

//@re D AppKit sub_18B463194
Image SoftPocketBlurMask(double start, double end, double scale, ScrollPocketTiming timing) {
    return MaskColumn(scale, [=](double at) { return end <= start ? 0.0 : Timed(timing, std::clamp((1.0 - start - at) / (end - start), 0.0, 1.0)); });
}

//@re D AppKit sub_18B465EAC
Image SoftPocketReplayMask(double start, double end, double alpha, ScrollPocketTiming timing, double scale) {
    return MaskColumn(scale, [=](double at) {
        const double part = end <= start ? 0.0 : std::clamp((1.0 - at - start) / (end - start), 0.0, 1.0);
        return alpha * Timed(timing, part);
    });
}

//@own: the recipe's layers, bottom first
void ScrollPocket::Arrange(std::initializer_list<Render::Layer*> order) { ArrangeSublayers(root_, std::span(order.begin(), order.size())); }

//@re D AppKit sub_18B462D2C
void ScrollPocket::Separator(const Rect& whole, Appearance appearance, double scale) {
    const bool dark = appearance == Appearance::Dark;
    const double line = std::round(scale * 2.0 / 3.0) / scale;
    SetLayerFrame(separator_, {0.0, whole.height - line, whole.width, line});
    SetLayerFill(separator_, dark ? Color{1.0f, 1.0f, 1.0f, 1.0f} : Color{0.0f, 0.0f, 0.0f, 1.0f}, (dark ? kSeparatorDark : kSeparatorLight) * Part(), 0.0);
}

// The switch's part is on each layer and not on the whole: a group's own surface is not captured, and the blur has to see the background.
//@own: a flat replay
void ScrollPocket::Flat(const Rect& whole, const Color& color, double alpha) {
    SetLayerFrame(replay_, whole);
    SetLayerFill(replay_, color, alpha * Part(), 0.0);
}

// A replay without an opaque colour is a backdrop of the pocket's group, whose capture is made behind the content; `blur` is both's
// (0x18b464604 sets it on the group's main backdrop too).
//@re D AppKit sub_18B465EAC
void ScrollPocket::Replay(const Rect& whole, double alpha, double blur) {
    if (group_.empty() || replayBlur_ != blur) {
        if (group_.empty()) group_ = "NSScrollPocket." + std::to_string(reinterpret_cast<std::uintptr_t>(this));
        replayBlur_ = blur;
        Render::BackdropRecord record;
        record.groupName = group_;
        record.flags = Render::BackdropRecord::kEnabled;
        if (blur > 0.0) record.scale = kReducedScale;
        std::vector<std::shared_ptr<const Render::Filter>> filters;
        if (blur > 0.0) filters.push_back(GaussianBlur(blur));
        behind_.SetBackdrop(record), behind_.SetFilters(filters);
        record.flags |= Render::BackdropRecord::kCaptureOnly;
        capture_.SetBackdrop(record), capture_.SetFilters(filters);
    }
    SetLayerFrame(behind_, whole);
    SetLayerFrame(capture_, whole);
    const float part = static_cast<float>(alpha * Part());
    if (part != behind_.Fields().opacity) behind_.SetOpacity(part);
    Render::Layer* const behind[] = {&capture_};
    ArrangeSublayers(captureRoot_, behind);
}

// The blur of a recipe over the content under the pocket, its radius by the mask.
//@re D AppKit sub_18B463B64
void ScrollPocket::VariableBlur(double radius) {
    if (backdrop_.Fields().filters.empty()) {
        auto blur = Render::Filter::Make(Render::Filter::kVariableBlur);
        blur->values.set_numbers("inputRadius", {radius});
        blur->values.set_numbers("inputNormalizeEdges", {1.0});
        blur->SetSourceSublayerName("mask");
        backdrop_.SetFilters({blur});
    }
    Render::Layer* const mask[] = {&mask_.Root()};
    ArrangeSublayers(backdrop_, mask);
}

//@re D AppKit sub_18B45E6D8
void ScrollPocket::ThinFilm(const Rect& whole, const ScrollPocketOptions& options, Appearance appearance, double scale) {
    const double part = appearance == Appearance::Dark ? kReplayDark : kReplayLight;
    if (options.background) Flat(whole, *options.background, part);
    else Replay(whole, part);
    const bool toolbar = options.elements.controls;
    const std::string key = std::to_string(whole.height) + (toolbar ? "t" : "w") + std::to_string(scale);
    mask_.Stretch(key, ScrollPocketMask(whole.height, toolbar, scale), whole, scale);
    SetFilters(whole.height, appearance, options.background.has_value());
    Render::Layer* const mask[] = {&mask_.Root()};
    ArrangeSublayers(backdrop_, mask);
    Separator(whole, appearance, scale);
    Arrange({options.background ? &replay_ : &behind_, &film_, &separator_});
}

//@re D AppKit sub_18B45F254
void ScrollPocket::Soft(const Rect& whole, const ScrollPocketOptions& options, double scale) {
    const double height = whole.height;
    const bool widgets = options.elements.widgets, borderless = !options.background && !widgets;
    const double start = widgets ? kSoftReplayStart / height : 0.0, end = widgets ? std::min(kSoftReplayEnd / height, 1.0) : 1.0;
    const std::string key = std::to_string(height) + (widgets ? "s" : borderless ? "b" : "o") + std::to_string(scale);
    replayMask_.Stretch(key, SoftPocketReplayMask(start, end, borderless ? 1.0 : kSoftReplay, borderless ? ScrollPocketTiming::EaseOut : ScrollPocketTiming::Linear, scale), whole, scale);
    Render::Layer& replay = options.background ? replay_ : behind_;
    if (options.background) Flat(whole, *options.background, 1.0);
    else Replay(whole, 1.0);
    if (replay.Mask() != &replayMask_.Root()) replay.SetMask(&replayMask_.Root());
    if (!widgets) return Arrange({&replay});
    mask_.Stretch(key, SoftPocketBlurMask(kSoftBlurStart / height, kSoftBlurEnd / height, scale), whole, scale);
    VariableBlur(kSoftRadius);
    Arrange({&film_, &replay});
}

// The replay is toned as the content under it is: its own saturation is what is left of the boost under its part.
//@re D AppKit sub_18B45F850
void ScrollPocket::Hard(const Rect& whole, const ScrollPocketOptions& options) {
    const double saturation = options.keyWindow ? kHardSaturation : 1.0, bias = options.elements.sticky && options.background ? kHardBias : 0.0;
    const double part = (1.0 - bias) * kHardReplay, left = std::max(saturation - (saturation - 1.0) / part, 0.0);
    if (options.background) {
        Flat(whole, Toned(*options.background, left, bias), part);
    } else {
        Replay(whole, part);
        SetLayerFrame(toned_, whole);
        if (toned_.Fields().filters.empty() != (left == 1.0)) toned_.SetFilters(left == 1.0 ? std::vector<std::shared_ptr<const Render::Filter>>{} : std::vector<std::shared_ptr<const Render::Filter>>{ToneFilter(left, 0.0)});
        Render::Layer* const behind[] = {&behind_};
        ArrangeSublayers(toned_, behind);
    }
    std::vector<std::shared_ptr<const Render::Filter>> filters;
    if (saturation != 1.0 || bias != 0.0) filters.push_back(ToneFilter(saturation, bias));
    filters.push_back(GaussianBlur(kHardRadius));
    if (backdrop_.Fields().filters.size() != filters.size()) backdrop_.SetFilters(filters);
    ArrangeSublayers(backdrop_, {});
    Arrange({&film_, options.background ? &replay_ : &toned_, &separator_});
}

// With other elements under the glass, or room past it, the content is blurred as far as the glass goes; else only the background comes back.
//@re D AppKit sub_18B45FE78
void ScrollPocket::Palette(const Rect& whole, const ScrollPocketOptions& options, double scale) {
    const double depth = options.palette->to - options.palette->from;
    const bool others = options.elements.controls || options.elements.title || options.elements.widgets, plain = !options.elements.sticky;
    const bool blurs = others || whole.height - depth >= kPaletteRest;
    const double end = blurs ? depth / whole.height : 1.0;
    const ScrollPocketTiming timing = blurs || plain ? ScrollPocketTiming::EaseInEaseOut : ScrollPocketTiming::Linear;
    const std::string key = "p" + std::to_string(whole.height) + "," + std::to_string(end) + (plain ? "b" : "s") + (timing == ScrollPocketTiming::Linear ? "l" : "e") + std::to_string(scale);
    replayMask_.Stretch(key, SoftPocketReplayMask(0.0, end, plain ? 1.0 : kPaletteReplay, timing, scale), whole, scale);
    Render::Layer& replay = options.background ? replay_ : behind_;
    if (options.background) Flat(whole, *options.background, 1.0);
    else Replay(whole, 1.0);
    if (replay.Mask() != &replayMask_.Root()) replay.SetMask(&replayMask_.Root());
    if (!blurs) return Arrange({&replay});
    mask_.Stretch(key, SoftPocketBlurMask(0.0, end, scale, timing), whole, scale);
    VariableBlur(kPaletteRadius);
    Arrange({&film_, &replay});
}

// The capture at an eighth of its size has only the content's broad light: held over it, what is lighter (dark) or darker (light) than that goes.
//@re D AppKit sub_18B4610D8
void ScrollPocket::Glass(const Rect& whole, Appearance appearance, double scale) {
    const std::uint32_t blend = appearance == Appearance::Dark ? Render::Filter::kDarkenBlendMode : Render::Filter::kLightenBlendMode;
    if (const auto& now = extreme_.Fields().compositingFilter; !now || now->type != blend) {
        extreme_.SetCompositingFilter(Render::Filter::Make(blend));
        Render::BackdropRecord record;
        record.flags = Render::BackdropRecord::kEnabled, record.scale = kGlassScale;
        extreme_.SetBackdrop(record);
    }
    SetLayerFrame(extreme_, whole);
    const float part = static_cast<float>(Part());
    if (part != extreme_.Fields().opacity) extreme_.SetOpacity(part);
    const std::string key = "g" + std::to_string(whole.height) + "," + std::to_string(scale);
    replayMask_.Stretch(key, SoftPocketReplayMask(0.0, kGlassEnd, 1.0, ScrollPocketTiming::Linear, scale), whole, scale);
    if (extreme_.Mask() != &replayMask_.Root()) extreme_.SetMask(&replayMask_.Root());
    mask_.Stretch(key, SoftPocketBlurMask(0.0, kGlassEnd, scale), whole, scale);
    VariableBlur(kGlassRadius);
    Arrange({&extreme_, &film_});
}

//@re D AppKit sub_18B466DD4
void ScrollPocket::Update(const Rect& frame, const ScrollPocketOptions& options, Appearance appearance, double scale) {
    using enum ScrollPocketRecipe;
    const ScrollPocketRecipe recipe = ScrollPocketRecipeOf(options.style, options.elements, options.background.has_value(), options.reduceTransparency, true, options.palette.has_value());
    // The conditional film comes and goes with the pointer as the pocket itself does (0x18b4735e0), and at once with the window's key state.
    const bool uncovered = recipe != Conditional || options.hovered || !options.keyWindow;
    if (const double target = uncovered ? 1.0 : 0.0; uncovered_.Target() != target) {
        const bool pointer = recipe == Conditional && recipe_ == recipe && options.keyWindow == key_;
        uncovered_.SetTarget(target, Runtime::ValueAnimation::EaseInOut(pointer ? (uncovered ? kShow : kHide) : 0.0));
    }
    key_ = options.keyWindow;
    Rect strip = frame;
    if (recipe == Soft) strip.height += kSoftGrowth * shown_.Value();
    if (recipe == Glass) strip.height += kGlassGrowth;
    if (recipe == Palette) strip.height -= options.palette->from;
    SetLayerFrame(root_, strip);
    SetLayerFrame(captureRoot_, strip);
    if (recipe_ != recipe) {
        recipe_ = recipe, filtered_.reset();
        for (Render::Layer* layer : {&replay_, &behind_, &extreme_}) layer->SetMask(nullptr);
        backdrop_.SetFilters({});
        Render::BackdropRecord record;
        record.flags = Render::BackdropRecord::kEnabled;
        if (recipe == Hard) record.scale = kHardScale;
        backdrop_.SetBackdrop(record);
        mask_.Root().SetName("mask");
    }
    if (recipe == None || Part() <= 0.0 || frame.width <= 0.0 || strip.height <= 0.0) {
        ArrangeSublayers(root_, {});
        ArrangeSublayers(captureRoot_, {});
        return;
    }
    const Rect whole{0.0, 0.0, strip.width, strip.height};
    SetLayerFrame(backdrop_, whole);
    SetLayerFrame(film_, whole);
    const float part = static_cast<float>(Part());
    if (part != film_.Fields().opacity) film_.SetOpacity(part);
    Render::Layer* const film[] = {&backdrop_};
    ArrangeSublayers(film_, film);
    if (options.background || recipe == Glass) ArrangeSublayers(captureRoot_, {});
    switch (recipe) {
    case ThinFilm: case Conditional: return this->ThinFilm(whole, options, appearance, scale);
    case Soft: return this->Soft(whole, options, scale);
    case Hard: Separator(whole, appearance, scale); return this->Hard(whole, options);
    case Palette: return this->Palette(whole, options, scale);
    case Glass: return this->Glass(whole, appearance, scale);
    default: break;
    }
    if (options.background) Flat(whole, *options.background, 1.0);
    else Replay(whole, 1.0, recipe == ReducedTransparency ? kReducedRadius : 0.0);
    Separator(whole, appearance, scale);
    Arrange({options.background ? &replay_ : &behind_, &separator_});
}

} // namespace Glassier::Components
