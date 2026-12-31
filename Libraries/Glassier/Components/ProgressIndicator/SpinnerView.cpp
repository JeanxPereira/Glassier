#include <Glassier/Components/ProgressIndicator.h>

#include <Glassier/Asset/Catalog.h>
#include <Glassier/Components/ControlArt.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <utility>

namespace Glassier::Components {

namespace {

// One sheet of the catalog cut into its frames: square, as tall as the sheet, frames = round(sheetWidth / frameWidth).
//@re D CoreUI MakeOrUpdateProgressSpinnerLayer
std::vector<std::shared_ptr<const Image>> SpinnerFrames(const Asset::Catalog& catalog, std::uint16_t size, std::uint16_t state, std::string* error) {
    const Asset::Attribute key[] = {{Asset::kElement, 28}, {Asset::kPart, 121}, {Asset::kSize, size}, {Asset::kPresentationState, state},
                                    {Asset::kScale, 2}};
    Asset::Bitmap bitmap;
    if (!catalog.Pixels(key, &bitmap, error)) return {};
    const Image sheet = Asset::BitmapImage(bitmap);
    const int side = sheet.height;
    if (side <= 0 || sheet.width < side) return {};
    const int count = static_cast<int>(std::lround(static_cast<double>(sheet.width) / side));
    std::vector<std::shared_ptr<const Image>> frames;
    for (int i = 0; i < count; ++i) {
        Image frame = Image::Make(side, side);
        for (int y = 0; y < side; ++y)
            std::copy_n(&sheet.rgba[(static_cast<std::size_t>(y) * sheet.width + static_cast<std::size_t>(i) * side) * 4], side * 4,
                        &frame.rgba[static_cast<std::size_t>(y) * side * 4]);
        frames.push_back(std::make_shared<const Image>(std::move(frame)));
    }
    return frames;
}

} // namespace

//@own: both catalogs' sheets, both sizes and presentation states
std::shared_ptr<const SpinnerArt> LoadSpinnerArt(const Asset::Catalog& aqua, const Asset::Catalog& darkAqua, std::string* error) {
    auto art = std::make_shared<SpinnerArt>();
    for (std::uint16_t size = 0; size < 2; ++size)
        for (std::uint16_t state = 0; state < 2; ++state) {
            art->light[size][state] = SpinnerFrames(aqua, size, state, error);
            art->dark[size][state] = SpinnerFrames(darkAqua, size, state, error);
        }
    return art;
}

//@re D AppKit _NSProgressIndicatorGetDesiredFrameSize
double SpinnerSide(ControlSize controlSize) {
    switch (controlSize) {
    case ControlSize::Small: return 16.0;
    case ControlSize::Mini: return 10.0;
    default: return 32.0;
    }
}

// Discrete keyframes on contentsRect, key times i / frames over frames / 30 s, repeating.
//@re D CoreUI MakeOrUpdateProgressSpinnerLayer
int SpinnerFrameAt(double elapsed, int frames) {
    if (frames <= 0) return 0;
    const auto i = static_cast<long long>(std::floor(std::max(0.0, elapsed) * 30.0));
    return static_cast<int>(i % frames);
}

//@own: the spinner as a leaf of its side
Runtime::Element SpinnerView::body() {
    auto drawing = std::make_shared<SpinnerDrawing>();
    drawing->controlSize = Runtime::Env<ControlSizeKey>();
    drawing->appearance = Runtime::Env<AppearanceKey>();
    drawing->appearsActive = Runtime::Env<AppearsActiveKey>();
    drawing->art = art;
    if (const auto shared = art ? nullptr : Runtime::Env<ControlArtKey>()) drawing->art = shared->Spinner();
    drawing->start = *start;
    const double side = SpinnerSide(drawing->controlSize);
    Runtime::LeafOptions leaf;
    leaf.kind = SpinnerKind, leaf.mirrors = false;
    leaf.describe = [](const Runtime::DrawItem&, Runtime::AccessibilityNode& node) { node.role = Runtime::AccessibilityRole::Progress; };
    leaf.sizing = [side](const Runtime::ProposedSize&) { return Size{side, side}; };
    leaf.payload = std::move(drawing);
    return Runtime::Leaf(std::move(leaf));
}

//@own: ProgressView() in the circular style
Runtime::Element Spinner(std::shared_ptr<const SpinnerArt> art) {
    SpinnerView view;
    view.art = std::move(art);
    return view;
}

// The layer path (usesThreadedAnimation YES by default): the sheet as contents with contentsGravity resizeAspect over the view's bounds,
// the frame chosen by the discrete keyframes; sheet size 0 for regular and large, 1 for small and mini; presentation state 1 when the
// window is inactive (kCUIPresentationStateInactive).
//@re D AppKit -[NSProgressIndicatorLegacyVisualProvider updateLayer]
bool AppendSpinners(Runtime::DrawSpan list, Point origin, std::optional<double> time, std::vector<ControlOverlay>& parts) {
    bool moving = false;
    for (const Runtime::DrawItem& item : list) {
        if (item.kind != SpinnerKind || item.payload == nullptr) continue;
        const ContainerCut cut(item, origin, parts);
        const auto& d = *static_cast<const SpinnerDrawing*>(item.payload.get());
        if (!d.art) continue;
        const int size = d.controlSize == ControlSize::Small || d.controlSize == ControlSize::Mini ? 1 : 0;
        const int state = d.appearsActive ? 0 : 1;
        const auto& frames = (d.appearance == Appearance::Dark ? d.art->dark : d.art->light)[size][state];
        if (frames.empty()) continue;
        if (time && d.start && !*d.start) *d.start = *time;
        const int index = SpinnerFrameAt(time && d.start ? *time - **d.start : 0.0, static_cast<int>(frames.size()));
        moving = moving || time.has_value();
        const double side = std::min(item.frame.width, item.frame.height);
        ControlOverlay frame;
        frame.frame = {origin.x + item.frame.x + (item.frame.width - side) * 0.5, origin.y + item.frame.y + (item.frame.height - side) * 0.5, side, side};
        frame.picture = frames[static_cast<std::size_t>(index)];
        frame.pictureKey = "spinner" + std::to_string(d.appearance == Appearance::Dark) + std::to_string(size) + std::to_string(state) + "|" + std::to_string(index);
        parts.push_back(std::move(frame));
    }
    return moving;
}

} // namespace Glassier::Components
