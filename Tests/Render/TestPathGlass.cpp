// A glass whose shape is a path (the contents route of an SDF element) against the same shape as an analytic rounded rectangle.
#include <Glassier/Components/LayerParts.h>
#include <Glassier/Render/GpuDevice.h>
#include <Glassier/Window/WindowRenderer.h>
#include <Glassier/Render/PathField.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <iostream>
#include <memory>
#include <string>
#include <vector>
#include "../Unverified.h"

using namespace Glassier;

namespace {

// A rounded rectangle of circular corners as a path, each quarter one cubic.
std::vector<Material::PathSegment> RoundedPath(double w, double h, double r) {
    using K = Material::PathSegment::Kind;
    const double k = r * 0.5522847498307936;
    std::vector<Material::PathSegment> p;
    p.push_back({K::Move, {{r, 0}, {}, {}}});
    p.push_back({K::Line, {{w - r, 0}, {}, {}}});
    p.push_back({K::Cubic, {{w - r + k, 0}, {w, r - k}, {w, r}}});
    p.push_back({K::Line, {{w, h - r}, {}, {}}});
    p.push_back({K::Cubic, {{w, h - r + k}, {w - r + k, h}, {w - r, h}}});
    p.push_back({K::Line, {{r, h}, {}, {}}});
    p.push_back({K::Cubic, {{r - k, h}, {0, h - r + k}, {0, h - r}}});
    p.push_back({K::Line, {{0, r}, {}, {}}});
    p.push_back({K::Cubic, {{0, r - k}, {r - k, 0}, {r, 0}}});
    return p;
}

struct Stage {
    std::shared_ptr<Platform::GpuDevice> device;
    std::unique_ptr<Platform::WindowRenderer> window;
    Render::Layer root;
    std::vector<std::unique_ptr<Render::Layer>> stripes;
    Components::GlassGroupLayer glass;

    bool Open() {
        std::string error;
        device = Platform::GpuDevice::Create(nullptr, &error);
        if (device) window = Platform::WindowRenderer::Create(device, &error);
        if (!window) {
            Unverified() << "NOT VERIFIED: no GPU device or window renderer (" << error << ")\n";
            return false;
        }
        REQUIRE_MESSAGE(window->Resize(200, 120, &error), error);
        root.SetBounds({0, 0, 200, 120});
        root.SetPosition(100, 60);
        root.SetBackgroundColor(0.9f, 0.9f, 0.9f, 1.0f);
        // Stripes behind the glass, so its refraction and blur have something to bend.
        for (int i = 0; i < 10; ++i) {
            auto stripe = std::make_unique<Render::Layer>();
            stripe->SetBounds({0, 0, 12, 120});
            stripe->SetPosition(10.0 + 20.0 * i, 60);
            stripe->SetBackgroundColor(i % 2 ? 0.1f : 0.8f, 0.3f, i % 3 ? 0.7f : 0.2f, 1.0f);
            root.AddSublayer(stripe.get());
            stripes.push_back(std::move(stripe));
        }
        root.AddSublayer(&glass.Root());
        window->Layers().SetRoot(&root);
        return true;
    }
    Image Draw(const Components::GlassShape& shape) {
        std::string error;
        glass.Update(window->Layers(), {{shape}, std::nullopt, {}}, {200.0, 120.0});
        REQUIRE_MESSAGE(window->Draw(1.0, nullptr, &error), error);
        Image out;
        REQUIRE_MESSAGE(window->ReadBack(out, &error), error);
        return out;
    }
};

} // namespace

TEST_CASE("PathField: the winding and the frame of a path") {
    const std::vector<Material::PathSegment> path = RoundedPath(96.0, 40.0, 12.0);
    const std::vector<std::array<float, 4>> segments = Render::FlattenPath(path, 2.0);
    CHECK(Render::PathWinding(segments, {48.0, 20.0}) != 0);
    CHECK(Render::PathWinding(segments, {1.0, 1.0}) == 0);
    CHECK(Render::PathWinding(segments, {120.0, 20.0}) == 0);
    const Rect frame = Render::PathFieldFrame(path, 7.5);
    CHECK(frame.x == -8.0);
    CHECK(frame.y == -8.0);
    CHECK(frame.width == 112.0);
    CHECK(frame.height == 56.0);
}

TEST_CASE("a glass drawn from a path's field equals the analytic rounded rectangle of the same shape") {
    Stage analytic, drawn;
    if (!analytic.Open() || !drawn.Open()) return;
    Components::GlassShape shape;
    shape.configuration.Width = 96.0, shape.configuration.Height = 40.0;
    shape.configuration.CornerRadius = 12.0;
    shape.x = 52.0, shape.y = 40.0;
    const Image a = analytic.Draw(shape);

    Components::GlassShape pathed = shape;
    const Components::GlassFieldRange range = Components::GlassPathFieldRange(shape.configuration);
    Render::PathField field(drawn.window->Context());
    std::string error;
    const std::optional<Render::PathFieldImage> image = field.Set(RoundedPath(96.0, 40.0, 12.0), range.lo, range.hi, 1.0, &error);
    REQUIRE_MESSAGE(image.has_value(), error);
    pathed.field = image;
    const Image b = drawn.Draw(pathed);

    REQUIRE(a.rgba.size() == b.rgba.size());
    // The two routes differ where the analytic one stops at its raster rectangle (the texel past the right and the bottom edge) and
    // at single texels where the corners begin; everywhere else they are the same picture.
    double sum = 0.0;
    std::size_t apart = 0;
    for (std::size_t i = 0; i < a.rgba.size(); ++i) {
        const double d = std::abs(double(a.rgba[i]) - double(b.rgba[i]));
        sum += d;
        if (d > 0.03) ++apart;
    }
    const double mean = sum / static_cast<double>(a.rgba.size());
    MESSAGE("range " << range.lo << " .. " << range.hi << ", mean " << mean << ", apart " << apart << " of " << a.rgba.size());
    CHECK(mean < 0.0005);
    CHECK(apart < a.rgba.size() / 400);
}
