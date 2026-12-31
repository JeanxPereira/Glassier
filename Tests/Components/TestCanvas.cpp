// A Canvas and its paths: what a path is after its steps, when the function is called again, and what is drawn where.
#include "Components/Canvas/CanvasScene.h"

#include <Glassier/Render/GpuDevice.h>
#include <Glassier/Window/WindowRenderer.h>

#include <doctest/doctest.h>

#include <iostream>
#include <memory>
#include <string>
#include "../Unverified.h"

using namespace Glassier;
using namespace Glassier::Components;

TEST_CASE("Path: a plain shape stays one while it is only moved") {
    const Path box = Path::RoundedRectangle({10.0, 20.0, 40.0, 30.0}, 100.0, false);
    REQUIRE(box.Plain());
    CHECK(box.Plain()->cornerRadius == 15.0);
    const Path moved = box.MovedBy(5.0, -5.0);
    REQUIRE(moved.Plain());
    CHECK(moved.Plain()->frame == Rect{15.0, 15.0, 40.0, 30.0});
    CHECK_FALSE(box.Rotated(90.0, {}).Plain());
    CHECK_FALSE(Path(box).LineTo({0.0, 0.0}).Plain());
    CHECK_FALSE(Path(box).Add(box).Plain());
}

TEST_CASE("Path: an arc goes clockwise from the right, in degrees, and a closed outline ends where it began") {
    Path arc;
    arc.MoveTo({0.0, 0.0}).Arc({0.0, 0.0}, 10.0, 0.0, 90.0);
    const Point end = arc.Segments().back().p[2];
    CHECK(end.x == doctest::Approx(0.0));
    CHECK(end.y == doctest::Approx(10.0));
    arc.Close();
    CHECK(arc.Segments().back().p[0] == Point{0.0, 0.0});
    const Point turned = Path().MoveTo({10.0, 0.0}).Rotated(90.0, {}).Segments().front().p[0];
    CHECK(turned.y == doctest::Approx(10.0));
}

TEST_CASE("Canvas: the function is called again for another description, size or appearance, and on each frame only while it animates") {
    std::string error;
    const std::shared_ptr<Platform::GpuDevice> device = Platform::GpuDevice::Create(nullptr, &error);
    const std::unique_ptr<Platform::WindowRenderer> window = device ? Platform::WindowRenderer::Create(device, &error) : nullptr;
    if (!window) {
        Unverified() << "NOT VERIFIED: no GPU device or window renderer (" << error << ")\n";
        return;
    }
    int calls = 0;
    double time = -1.0, interval = 0.0;
    const auto described = [&](bool animates) {
        return std::make_shared<const CanvasDrawing>(CanvasDrawing{[&](GraphicsContext& context, Size) { ++calls, time = context.Time(); }, nullptr, animates, interval});
    };
    const std::shared_ptr<ControlFonts> fonts;
    LayerFrame frame{window->Context(), window->Layers(), fonts, {}, {20.0, 20.0}, 1.0, 5.0, 5.0, Appearance::Light};
    CanvasLayers layers;
    const auto still = described(false);
    CHECK_FALSE(layers.Update(still, frame).moving);
    CHECK_FALSE(layers.Update(still, frame).moving);
    CHECK(calls == 1);
    frame.size.width = 30.0, layers.Update(still, frame);
    frame.appearance = Appearance::Dark, layers.Update(still, frame);
    CHECK(calls == 3);
    layers.Update(described(false), frame);
    CHECK(calls == 4);
    const auto moving = described(true);
    CHECK(layers.Update(moving, frame).moving);
    CHECK(time == 0.0);
    frame.time = 7.5;
    CHECK(layers.Update(moving, frame).moving);
    CHECK(time == 2.5);
    CHECK(calls == 6);
    frame.time.reset();
    CHECK_FALSE(layers.Update(moving, frame).moving);

    // With an interval, on the frames its steps fall in, one a little early among them, and it says when the next step is.
    interval = 0.1, calls = 0, frame.time = 10.0;
    CanvasLayers paced;
    const auto slow = described(true);
    const NextFrame first = paced.Update(slow, frame);
    CHECK_FALSE(first.moving);
    CHECK(first.at.value_or(0.0) == doctest::Approx(10.1));
    frame.time = 10.05;
    CHECK(paced.Update(slow, frame).at.value_or(0.0) == doctest::Approx(10.1));
    CHECK(calls == 1);
    frame.time = 10.098;
    CHECK(paced.Update(slow, frame).at.value_or(0.0) == doctest::Approx(10.2));
    CHECK(calls == 2);
    frame.time = 10.47;
    CHECK(paced.Update(slow, frame).at.value_or(0.0) == doctest::Approx(10.5));
    CHECK(calls == 3);
}

TEST_CASE("DashLines: each outline begins the pattern again, a dash goes round a corner, and the last one of a closed outline joins the first") {
    using Lines = std::vector<std::array<float, 4>>;
    const Lines line{{0, 0, 10, 0}}, corner{{0, 0, 4, 0}, {4, 0, 4, 4}}, square{{0, 0, 8, 0}, {8, 0, 8, 8}, {8, 8, 0, 8}, {0, 8, 0, 0}};
    const auto dashed = [](const Lines& lines, std::vector<double> dash, double phase = 0.0) { return Render::DashLines(lines, dash, phase); };
    CHECK(dashed(line, {3, 2}) == Lines{{0, 0, 3, 0}, {5, 0, 8, 0}});
    CHECK(dashed(line, {3, 2}, 4) == Lines{{1, 0, 4, 0}, {6, 0, 9, 0}});
    CHECK(dashed(line, {3, 2}, -1) == Lines{{1, 0, 4, 0}, {6, 0, 9, 0}});
    CHECK(dashed(line, {4}) == Lines{{0, 0, 4, 0}, {8, 0, 10, 0}});
    CHECK(dashed(corner, {6, 2}) == Lines{{0, 0, 4, 0}, {4, 0, 4, 2}});
    CHECK(dashed({{0, 0, 4, 0}, {0, 5, 4, 5}}, {3, 3}) == Lines{{0, 0, 3, 0}, {0, 5, 3, 5}});
    CHECK(dashed(line, {0, 0}) == line);
    CHECK(dashed(line, {0, 4}).size() == 3);
    const Lines joined = dashed(square, {12, 4}, 6);
    CHECK(joined.front() == std::array<float, 4>{0, 6, 0, 0});
    CHECK(joined[1] == std::array<float, 4>{0, 0, 6, 0});
}

TEST_CASE("Canvas: fills, strokes with square ends and clips cover what they say") {
    std::string error;
    const std::shared_ptr<Platform::GpuDevice> device = Platform::GpuDevice::Create(nullptr, &error);
    const std::unique_ptr<Platform::WindowRenderer> window = device ? Platform::WindowRenderer::Create(device, &error) : nullptr;
    if (!window) {
        Unverified() << "NOT VERIFIED: no GPU device or window renderer (" << error << ")\n";
        return;
    }
    const auto drawing = std::make_shared<const CanvasDrawing>(CanvasDrawing{[](GraphicsContext& context, Size) {
        const Color white{1.0f, 1.0f, 1.0f, 1.0f};
        // A star: its middle is inside by the non-zero rule, and its lines cross there.
        Path star;
        for (const Point p : {Point{20, 2}, Point{31, 36}, Point{3, 15}, Point{37, 15}, Point{9, 36}}) star.LineTo(p);
        context.Fill(star.Close(), white);
        // Two lines in one path, each with ends of its own, and a closed outline that has none.
        context.Stroke(Path().MoveTo({50, 10}).LineTo({80, 10}).MoveTo({50, 30}).LineTo({80, 30}), white, {.width = 8.0});
        context.Stroke(Path().MoveTo({100, 10}).LineTo({130, 10}).LineTo({130, 30}).Close(), white, {.width = 6.0});
        GraphicsContext inside = context;
        inside.Clip({150, 0, 10, 40});
        inside.Fill(Path::Rectangle({140, 0, 40, 40}), white);
        context.Fill(Path::Rectangle({185, 0, 10, 40}), white);
        // Dashes of ten, and a gradient that stops being red halfway and goes out from there.
        context.Stroke(Path().MoveTo({205, 20}).LineTo({245, 20}), white, {.width = 8.0, .dash = {10.0, 10.0}});
        const Color red{1.0f, 0.0f, 0.0f, 1.0f}, blue{0.0f, 0.0f, 1.0f, 1.0f}, clear{0.0f, 0.0f, 1.0f, 0.0f};
        context.TranslateBy(250, 0);
        context.Fill(Path::Rectangle({0, 0, 100, 40}), Gradient::Linear({red, red, blue, clear}, {0, 0}, {100, 0}, {0.0, 0.5, 0.5, 1.0}));
        context.Fill(Path::Ellipse({100, 0, 40, 40}), Gradient::Radial({red, blue}, {120, 20}, 0.0, 10.0));
    }, nullptr, false});
    const std::shared_ptr<ControlFonts> fonts;
    CanvasLayers layers;
    REQUIRE_MESSAGE(window->Resize(400, 40, &error), error);
    layers.Update(drawing, {window->Context(), window->Layers(), fonts, {}, {400.0, 40.0}, 1.0, std::nullopt, 0.0, Appearance::Light});
    window->Layers().SetRoot(&layers.Root());
    REQUIRE_MESSAGE(window->Draw(1.0, nullptr, &error), error);
    Image out;
    REQUIRE_MESSAGE(window->ReadBack(out, &error), error);
    const auto alpha = [&](int x, int y) { return out.Pixel(x, y)[3]; };
    CHECK(alpha(20, 20) == doctest::Approx(1.0));
    CHECK(alpha(20, 15) == doctest::Approx(1.0));   // on a line inside the star
    CHECK(alpha(5, 30) == doctest::Approx(0.0));
    for (const int y : {10, 30}) {
        CHECK(alpha(50, y) == doctest::Approx(1.0));
        CHECK(alpha(79, y) == doctest::Approx(1.0));
        CHECK(alpha(47, y) == doctest::Approx(0.0));
        CHECK(alpha(82, y) == doctest::Approx(0.0));
    }
    CHECK(alpha(99, 9) == doctest::Approx(1.0));    // where the outline closes
    CHECK(alpha(145, 20) == doctest::Approx(0.0));
    CHECK(alpha(155, 20) == doctest::Approx(1.0));
    CHECK(alpha(165, 20) == doctest::Approx(0.0));
    CHECK(alpha(190, 20) == doctest::Approx(1.0));
    for (const int x : {206, 213, 226, 233}) CHECK(alpha(x, 20) == doctest::Approx(1.0));
    for (const int x : {217, 222, 237, 243}) CHECK(alpha(x, 20) == doctest::Approx(0.0));
    CHECK(out.Pixel(290, 20)[0] == doctest::Approx(1.0));
    CHECK(out.Pixel(302, 20)[0] == doctest::Approx(0.0));
    CHECK(out.Pixel(325, 20)[2] == doctest::Approx(0.49).epsilon(0.02));   // premultiplied
    CHECK(alpha(325, 20) == doctest::Approx(0.49).epsilon(0.02));
    CHECK(out.Pixel(370, 20)[0] > 0.9);
    CHECK(out.Pixel(375, 20)[2] == doctest::Approx(0.55).epsilon(0.05));
    CHECK(out.Pixel(385, 20)[2] == doctest::Approx(1.0));
}
