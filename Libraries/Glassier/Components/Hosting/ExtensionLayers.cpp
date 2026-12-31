#include "ExtensionLayers.h"

#include "HostedLeaf.h"

#include <Glassier/Render/Filter.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <string>

namespace Glassier::Components {

namespace {

// CABackgroundExtensionView's defaults (0x195dabbfc), the blur's image (0x195dac658) and the mesh (0x195dad1d4).
constexpr double kBlurRadius = 10.0, kRamp = 0.1, kMaskScale = 1.0 / 16.0;
constexpr int kSubdivisions = 10;

//@own: the reflection's distance from the edge, of a place that far from it in the view, in parts of the view's length
double Stretched(double at, double ratio) { return at + (ratio - 1.0) * at * at * at; }

} // namespace

// A layer's mesh is straight between its vertices, so each part of it is a turned copy with one stretch; a part ends on a pixel, where the next begins.
//@re D DesignLibrary sub_195DAD1D4
std::vector<ReflectedPart> ReflectedParts(double size, double reach, bool atEnd, double scale) {
    if (size <= 0.0) return {};
    const double ratio = reach / size;
    const int count = ratio > 1.0 ? kSubdivisions : 1;
    std::vector<ReflectedPart> parts;
    double last = 0.0;
    for (int i = 0; i < count; ++i) {
        const double from = size * i / count, to = size * (i + 1) / count;
        const double out = ratio > 1.0 ? std::round(size * Stretched(static_cast<double>(i + 1) / count, ratio) * scale) / scale : size;
        if (atEnd) parts.push_back({size - to, size - from, size + last, size + out, true});
        else parts.push_back({from, to, -out, -last, true});
        last = out;
    }
    return parts;
}

// Each side's ramp is painted over the others: black at the far end, clear at the view's own edge.
//@re D DesignLibrary sub_195DACB44
double ExtensionBlurAt(double x, double y, Size size, const Runtime::DrawEffect::Reach& beyond) {
    double left = 1.0;
    const auto side = [&](double reach, double past, double length) {
        if (reach > 0.0) left *= 1.0 - std::clamp(past / (kRamp * length), 0.0, 1.0);
    };
    side(beyond.top, -y, size.height);
    side(beyond.left, -x, size.width);
    side(beyond.bottom, y - size.height, size.height);
    side(beyond.right, x - size.width, size.width);
    return 1.0 - left;
}

//@re D DesignLibrary CABackgroundExtensionView.body
Render::Layer& ExtensionLayers::Update(const LeafFrame& frame, const Runtime::DrawEffect& effect, std::span<Render::Layer* const> inside) {
    const Rect body{0.0, 0.0, frame.body.width, frame.body.height};
    const Rect at{frame.origin.x + effect.frame.x, frame.origin.y + effect.frame.y, effect.frame.width, effect.frame.height};
    const double pixel = 1.0 / frame.scale;
    // A side is extended by a pixel at least (0x195dac234).
    Runtime::DrawEffect::Reach reach = effect.beyond;
    for (double* each : {&reach.top, &reach.left, &reach.bottom, &reach.right})
        if (*each < pixel) *each = 0.0;
    SetLayerFrame(root_, body);
    if (!view_.Fields().masksToBounds) view_.SetMasksToBounds(true);
    ArrangeSublayers(content_, inside);
    SetLayerFrame(content_, {-at.x, -at.y, body.width, body.height});
    Render::Layer* const content[] = {&content_};
    ArrangeSublayers(view_, content);
    SetLayerFrame(view_, at);
    std::vector<Render::Layer*> order{&view_};

    const std::vector<ReflectedPart> middle{{0.0, at.width, 0.0, at.width, false}}, centre{{0.0, at.height, 0.0, at.height, false}};
    const std::vector<ReflectedPart> none;
    const auto parts = [&](double size, double by, bool atEnd) { return by > 0.0 ? ReflectedParts(size, by, atEnd, frame.scale) : none; };
    const std::array<std::vector<ReflectedPart>, 3> across{parts(at.width, reach.left, false), middle, parts(at.width, reach.right, true)};
    const std::array<std::vector<ReflectedPart>, 3> down{parts(at.height, reach.top, false), centre, parts(at.height, reach.bottom, true)};
    std::size_t used = 0;
    for (std::size_t v = 0; v < 3; ++v)
        for (std::size_t u = 0; u < 3; ++u) {
            if (u == 1 && v == 1) continue;
            for (const ReflectedPart& y : down[v])
                for (const ReflectedPart& x : across[u]) {
                    if (used == tiles_.size()) tiles_.push_back(std::make_unique<Tile>());
                    Tile& tile = *tiles_[used++];
                    tile.mirror.Show(view_);
                    const Rect to{at.x + x.start, at.y + y.start, x.end - x.start, y.end - y.start};
                    if (!tile.cut.Fields().masksToBounds) tile.cut.SetMasksToBounds(true);
                    SetLayerFrame(tile.cut, to);
                    SetLayerFrame(tile.turned, {-to.x, -to.y, body.width, body.height});
                    // A point p of the window goes to start + (p - from) * stretch, or from the other end where it is turned; a layer's transform is about its middle.
                    const auto map = [](const ReflectedPart& part, double origin, double centre) {
                        const double stretch = (part.end - part.start) / (part.to - part.from), by = part.turned ? -stretch : stretch;
                        const double fixed = origin + (part.turned ? part.to : part.from), goes = origin + part.start;
                        return std::pair{by, goes + (centre - fixed) * by - centre};
                    };
                    const auto [sx, tx] = map(x, at.x, body.width * 0.5);
                    const auto [sy, ty] = map(y, at.y, body.height * 0.5);
                    const std::array<double, 16> m{sx, 0, 0, 0, 0, sy, 0, 0, 0, 0, 1, 0, tx, ty, 0, 1};
                    if (tile.turned.Fields().transform != m) tile.turned.SetTransform(m);
                    Render::Layer* const mirrored[] = {tile.mirror.Root()};
                    ArrangeSublayers(tile.turned, mirrored);
                    Render::Layer* const turned[] = {&tile.turned};
                    ArrangeSublayers(tile.cut, turned);
                    order.push_back(&tile.cut);
                }
        }
    tiles_.resize(used);

    if (used != 0) {
        const Rect whole{at.x - reach.left, at.y - reach.top, reach.left + at.width + reach.right, reach.top + at.height + reach.bottom};
        if (blur_.Fields().filters.empty()) {
            auto blur = Render::Filter::Make(Render::Filter::kVariableBlur);
            blur->values.set_numbers("inputRadius", {kBlurRadius});
            blur->values.set_numbers("inputNormalizeEdges", {1.0});
            blur->SetSourceSublayerName("mask");
            Render::BackdropRecord record;
            record.flags = Render::BackdropRecord::kEnabled;
            blur_.SetBackdrop(record), blur_.SetFilters({blur}), mask_.Root().SetName("mask");
        }
        const int width = std::max(static_cast<int>(std::ceil(whole.width * kMaskScale * frame.scale)), 1), height = std::max(static_cast<int>(std::ceil(whole.height * kMaskScale * frame.scale)), 1);
        std::string key;
        for (const double each : {at.width, at.height, reach.top, reach.left, reach.bottom, reach.right, frame.scale}) key += std::to_string(each) + ",";
        Image image;
        if (mask_.Key() != key) {
            image = Image::Make(width, height);
            for (int y = 0; y < height; ++y)
                for (int x = 0; x < width; ++x) {
                    const double part = ExtensionBlurAt((x + 0.5) * whole.width / width - reach.left, (y + 0.5) * whole.height / height - reach.top, {at.width, at.height}, reach);
                    std::fill_n(image.rgba.data() + (static_cast<std::size_t>(y) * width + x) * 4, 4, static_cast<float>(part));
                }
        }
        mask_.Stretch(key, image, {0.0, 0.0, whole.width, whole.height}, frame.scale);
        SetLayerFrame(blur_, whole);
        Render::Layer* const mask[] = {&mask_.Root()};
        ArrangeSublayers(blur_, mask);
        order.push_back(&blur_);
    }
    ArrangeSublayers(root_, order);
    return root_;
}

} // namespace Glassier::Components
