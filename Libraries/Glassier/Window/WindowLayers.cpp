#include <Glassier/Window/WindowLayers.h>

#include <Glassier/Components/LayerParts.h>

#include <Glassier/Render/Context.h>
#include <Glassier/Render/Filter.h>
#include <Glassier/Window/Metrics.h>
#include <Glassier/Window/TitleBarMaterial.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <tuple>

namespace Glassier::Window {

namespace {

//@own: a layer's frame in its parent's points (the parent's bounds origin is 0): bounds (0, 0, w, h) and the position of its centre, set only where they differ
void SetFrame(Render::Layer& layer, double x, double y, double w, double h) {
    const Render::LayerFields& f = layer.Fields();
    if (f.bounds.x != 0.0 || f.bounds.y != 0.0 || f.bounds.w != w || f.bounds.h != h) layer.SetBounds({0.0, 0.0, w, h});
    const double px = x + w * 0.5, py = y + h * 0.5;
    if (f.position[0] != px || f.position[1] != py) layer.SetPosition(px, py);
}

//@own: a layer's background colour (premultiplied), set only where it differs
void SetFill(Render::Layer& layer, const Color& color) {
    const float r = color.r * color.a, g = color.g * color.a, b = color.b * color.a;
    const Render::LayerFields& f = layer.Fields();
    if (f.backgroundColor[0] != r || f.backgroundColor[1] != g || f.backgroundColor[2] != b || f.backgroundColor[3] != color.a)
        layer.SetBackgroundColor(r, g, b, color.a);
}

//@own: a layer's opacity as the byte the render layer keeps, set only where it differs
void SetOpacityOf(Render::Layer& layer, float opacity) {
    const auto byte = static_cast<std::uint8_t>(std::lround(std::clamp(opacity, 0.0f, 1.0f) * 255.0f));
    if (layer.Fields().opacity != byte) layer.SetOpacity(opacity);
}

//@own: a layer hidden or shown, set only where it differs
void SetHiddenOf(Render::Layer& layer, bool hidden) {
    if (layer.Fields().hidden != hidden) layer.SetHidden(hidden);
}

//@own: what a traffic light's contents are made from, to upload them when and only when one of these changes
struct LightKey {
    const TrafficLightAssets* assets = nullptr;
    double scale = 0.0;
    bool dark = false, active = false, wholeDrawing = false, edited = false;
    ZoomVariant zoom = ZoomVariant::Expand;
    TrafficLightStyle style {};
    std::array<TrafficLightVisual, 3> buttons {};
    bool operator==(const LightKey&) const = default;
};

} // namespace

struct WindowLayers::Impl {
    explicit Impl(Render::Context& c) : context(c) {}

    Render::Context& context;
    Render::Layer root, bar, material, separator, title, content;
    bool contentIsUnder = false;
    std::array<Render::Layer, 3> lights;
    std::unique_ptr<Render::Contents> separatorContents, titleContents;
    std::array<std::unique_ptr<Render::Contents>, 3> lightContents;
    bool built = false;
    int uploads = 0;
    std::optional<std::pair<double, bool>> separatorKey;   // scale, dark
    std::optional<std::tuple<std::string, double, bool, bool, const TitleRenderer*>> titleKey;
    std::optional<LightKey> lightKey;

    //@own: the layers made once and linked: the root over the bar (the material, the separator over it), the lights, the title and the content
    void Build() {
        for (std::unique_ptr<Render::Contents>* c : {&separatorContents, &titleContents}) *c = Render::Contents::Create(context);
        for (std::unique_ptr<Render::Contents>& c : lightContents) c = Render::Contents::Create(context);
        bar.SetMasksToBounds(true);
        bar.AddSublayer(&material);
        bar.AddSublayer(&separator);
        root.AddSublayer(&bar);
        for (Render::Layer& light : lights) root.AddSublayer(&light);
        root.AddSublayer(&title);
        root.AddSublayer(&content);
        built = true;
    }

    //@own: the content over everything, or under the lights and the title (a full size content view)
    void Order(bool contentUnder) {
        if (contentIsUnder == contentUnder) return;
        contentIsUnder = contentUnder;
        std::vector<Render::Layer*> order{&bar};
        for (Render::Layer& light : lights) order.push_back(&light);
        order.push_back(&title);
        order.insert(contentUnder ? order.begin() + 1 : order.end(), &content);
        Components::ArrangeSublayers(root, order);
    }

    //@own: an image given to a layer's contents, whole, counted; its contentsScale the backing scale (NS_setDefaultContentsScale, R15)
    void Upload(Render::Contents& contents, Render::Layer& layer, const Image& image, double scale) {
        if (layer.Fields().contentsScale != scale) layer.SetContentsScale(scale);
        std::string error;
        Render::Texture* texture = contents.Set(image, &error);
        if (texture == nullptr) throw std::runtime_error("WindowLayers: contents of " + std::to_string(image.width) + " x " + std::to_string(image.height) + ": " + error);
        layer.SetContents(texture, image.width, image.height);
        ++uploads;
    }
};

//@own: the layers of a window over the context its contents live in
WindowLayers::WindowLayers(Render::Context& context) : impl_(std::make_unique<Impl>(context)) {}

//@own: the layers leave their contents textures to the context
WindowLayers::~WindowLayers() = default;

//@own: accessors
Render::Layer& WindowLayers::Root() { return impl_->root; }

//@own: accessors
Render::Layer& WindowLayers::Content() { return impl_->content; }

//@own: accessors
int WindowLayers::UploadCount() const { return impl_->uploads; }

//@own: the lights' and the title's opacity, which a video window's owner moves with its controls
void WindowLayers::SetReveal(double amount) {
    for (Render::Layer& light : impl_->lights) SetOpacityOf(light, static_cast<float>(amount));
    SetOpacityOf(impl_->title, static_cast<float>(amount));
}

// The frame as the layers of CoreUI's template window (WindowFrameLayer.md) and the title bar's section (TitleBarMaterial.md), in points
// (the contents images in device pixels). The root is the window's background colour (the Solarium remap's controlBackgroundColor: 255 in Aqua, 30 in DarkAqua); the bar
// holds the section's fill at its opacity over it and the separator, a layer at (-1.0, 31.0, w + 1.0, 1.0) points whose facet image is a
// 3-slice stretch with the facet's blend (plusDarker in Aqua), the bar clipping what lies left of x 0; the lights and the title are contents
// of their own layers, rasterized again only when their state changes (F10 for the title), the content's layer the last.
//@own: the layers brought to the state, each field set only where it differs
void WindowLayers::Update(Render::LayerContext& context, const WindowLayerState& state) {
    Impl& s = *impl_;
    if (state.titleBarBacksContent)
        throw std::logic_error("NOT VERIFIED: the title bar's backdrop over anything but the flat window colour (capture_backdrop at a scale other than 1, "
                               "the draw of SDRNormalize and of the section's Gaussian), R8 Open");
    if (!s.built) s.Build();
    s.Order(state.fullSizeContent);
    context.SetRoot(&s.root);

    const Appearance appearance = state.dark ? Appearance::Dark : Appearance::Light;
    const ActiveState active = state.active ? ActiveState::Active : ActiveState::Inactive;
    const double scale = state.scale;
    const int widthPx = static_cast<int>(state.sizePt.width * scale + 0.5);
    const int heightPx = static_cast<int>(state.sizePt.height * scale + 0.5);
    const int barPx = std::min(TitleBarPixels(scale, state.toolbar), heightPx);
    // In full screen the title bar is in its companion window, over the window only when shown (AppKit\FullScreen.md), without the separator.
    const bool noBar = state.fullScreen && !state.titleBarShown;
    // The layers are in points: the renderer's device scale takes them to pixels (R15). Each frame is worked out in device pixels as the
    // contents images are, then divided by the scale.
    const auto Place = [scale](Render::Layer& layer, double x, double y, double w, double h) { SetFrame(layer, x / scale, y / scale, w / scale, h / scale); };

    Place(s.root, 0.0, 0.0, widthPx, heightPx);
    SetFill(s.root, WindowBackground(appearance));
    Place(s.content, 0.0, 0.0, widthPx, heightPx);

    Place(s.bar, 0.0, 0.0, widthPx, barPx);
    SetHiddenOf(s.bar, noBar || state.fullSizeContent);
    Place(s.material, 0.0, 0.0, widthPx, barPx);
    SetFill(s.material, TitleBarFillColor(appearance, active));
    SetOpacityOf(s.material, TitleBarFillOpacity(active));

    // The separator: the key's rows (one device row per image row at scales 1 and 2), the layer's frame in points (-1, 31, w + 1, 1).
    const int rows = std::min(std::max(static_cast<int>(std::lround(scale)), 1), barPx);
    // Its left end, which the bar clips, on a whole pixel at a fractional scale too.
    const double overhang = std::ceil(scale);
    Place(s.separator, -overhang, barPx - rows, widthPx + overhang, rows);
    SetHiddenOf(s.separator, state.fullScreen);
    if (!state.fullScreen && (!s.separatorKey || *s.separatorKey != std::pair{scale, state.dark})) {
        const TitleSeparatorImage made = MakeTitleSeparatorImage(scale, appearance);
        s.Upload(*s.separatorContents, s.separator, made.image, scale);
        s.separator.SetContentsCenter({made.center.x, made.center.y, made.center.width, made.center.height});
        // The facet's blend mode: plusDarker in Aqua, normal in DarkAqua.
        s.separator.SetCompositingFilter(state.dark ? nullptr : Render::Filter::Make(Render::Filter::kPlusD));
        s.separatorKey = std::pair{scale, state.dark};
    }

    // The traffic lights: one layer per button over its body bitmap's rectangle.
    const bool lightsShown = state.lightAssets != nullptr && !noBar;
    const std::array<Rect, 3> rects = TrafficLightBitmapRectsPx(scale, state.toolbar);
    for (std::size_t i = 0; i < 3; ++i) SetHiddenOf(s.lights[i], !lightsShown);
    if (lightsShown) {
        LightKey key;
        key.assets = state.lightAssets;
        key.style = state.lightAssets->style;
        key.scale = scale;
        key.dark = state.dark;
        key.active = state.active;
        key.wholeDrawing = state.lights.has_value();
        if (state.lights) {
            key.edited = state.lights->first.edited;
            key.zoom = state.lights->first.zoom;
            key.buttons = state.lights->second;
            for (TrafficLightVisual& button : key.buttons) button.transform = {};   // the layer's transform, not its pixels
        }
        const bool changed = !s.lightKey || !(*s.lightKey == key);
        for (std::size_t i = 0; i < 3; ++i) {
            const Image* image = nullptr;
            Image composed;
            if (state.lights) {
                if (changed) {
                    TrafficLightWindowState window = state.lights->first;
                    window.active = active;
                    window.appearance = appearance;
                    composed = PaintTrafficLightButton(*state.lightAssets, window, state.lights->second[i], static_cast<int>(i), scale);
                    image = &composed;
                }
            } else if (changed) {
                image = active == ActiveState::Active ? &state.lightAssets->active[i] : &state.lightAssets->inactive;
            }
            const int w = changed ? image->width : static_cast<int>(std::lround(s.lights[i].Fields().bounds.w * scale));
            const int h = changed ? image->height : static_cast<int>(std::lround(s.lights[i].Fields().bounds.h * scale));
            // Integer at scales 1 and 2; rounded to the nearest pixel elsewhere (O20).
            Place(s.lights[i], std::lround(rects[i].x), std::lround(rects[i].y), w, h);
            if (changed) s.Upload(*s.lightContents[i], s.lights[i], *image, scale);
            // The flex matrix over body, glyph and press together: scaled about the button's centre and moved, here about the layer's own.
            std::array<double, 16> matrix {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
            if (state.lights) {
                const TrafficLightTransform& t = state.lights->second[i].transform;
                const Rect frame = TrafficLightFrames(state.toolbar)[i];
                const Render::LayerFields& f = s.lights[i].Fields();
                matrix[0] = t.scaleX, matrix[5] = t.scaleY;
                matrix[12] = (f.position[0] - frame.x - frame.width * 0.5) * (t.scaleX - 1.0) + t.translateX;
                matrix[13] = (f.position[1] - frame.y - frame.height * 0.5) * (t.scaleY - 1.0) + t.translateY;
            }
            if (s.lights[i].Fields().transform != matrix) s.lights[i].SetTransform(matrix);
        }
        s.lightKey = key;
    }

    // The title: the rasterized line as contents, its visible columns by contentsRect (a resize re-clips and uploads nothing).
    const bool titleShown = state.titleRenderer != nullptr && !state.title.empty() && !noBar;
    bool titleVisible = false;
    if (titleShown) {
        state.titleRenderer->SetMirrored(state.toolbar.mirroredIn);
        const TitleRenderer::Line line = state.titleRenderer->LineOf(widthPx, heightPx, scale, state.title, appearance, active);
        titleVisible = line.visibleWidth > 0 && line.visibleHeight > 0;
        if (titleVisible) {
            const auto key = std::tuple{state.title, scale, state.dark, state.active, static_cast<const TitleRenderer*>(state.titleRenderer)};
            if (!s.titleKey || *s.titleKey != key) {
                s.Upload(*s.titleContents, s.title, *line.image, scale);
                s.titleKey = key;
            }
            const double rect[4] = {0.0, 0.0, static_cast<double>(line.visibleWidth) / line.image->width,
                                    static_cast<double>(line.visibleHeight) / line.image->height};
            if (s.title.Fields().contentsRect[2] != rect[2] || s.title.Fields().contentsRect[3] != rect[3]) s.title.SetContentsRect(rect);
            Place(s.title, line.x, line.y, line.visibleWidth, line.visibleHeight);
        }
    }
    SetHiddenOf(s.title, !titleVisible);
}

} // namespace Glassier::Window
