#include <doctest/doctest.h>

#include <Glassier/Render/GpuDevice.h>
#include <Glassier/Render/Context.h>
#include <Glassier/Render/Frame.h>
#include <Glassier/Render/Backdrop.h>
#include <Glassier/Render/Layer.h>
#include "Render/Renderer.h"
#include "Render/Tree.h"
#include "Render/Update.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <limits>
#include <memory>
#include <string>
#include <vector>
#include "../Unverified.h"

using namespace Glassier;
using namespace Glassier::Render;

namespace {

constexpr int kSide = 64;
constexpr Bounds kAll {0, 0, kSide, kSide};

// A layer of one opaque colour placed by its top-left corner.
void Place(Layer& l, double x, double y, double w, double h, float r, float g, float b) {
    l.SetBounds({0, 0, w, h});
    l.SetPosition(x + w * 0.5, y + h * 0.5);
    l.SetBackgroundColor(r, g, b, 1.0f);
}

std::vector<std::uint8_t> Pattern() {
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(kSide) * kSide * 4);
    for (std::size_t k = 0; k < bytes.size(); ++k) bytes[k] = k % 4 == 3 ? 255 : static_cast<std::uint8_t>((k * 7 + 3) % 256);
    return bytes;
}

// A context, a persistent destination, the tree's context and a renderer over them.
struct Rig {
    std::unique_ptr<Context> context;
    Surface* destination = nullptr;
    std::unique_ptr<Renderer> renderer;
    LayerContext layers;
    std::uint32_t seed = 0;

    bool Open() {
        std::string error;
        const std::shared_ptr<Platform::GpuDevice> gpu = Platform::GpuDevice::Create(nullptr, &error);
        if (!gpu) {
            Unverified() << "NOT VERIFIED: no GPU device (" << error << ")\n";
            return false;
        }
        context = Context::Create(gpu, &error);
        REQUIRE_MESSAGE(context != nullptr, error);
        SurfaceProperties properties;
        properties.format = PixelFormat::Bgra8Unorm;
        destination = context->CreateSurface(kAll, kExactSize | kPersistent | 0xF, properties, "destination", &error);
        REQUIRE_MESSAGE(destination != nullptr, error);
        renderer = Renderer::Create(*context);
        renderer->SetDestination(destination);
        return true;
    }
    // The committed tree drawn in an update of the destination's bounds.
    void Draw(bool whole = false) {
        layers.Commit();
        Update update(kAll, ++seed);
        update.AddContext(layers);
        update.AddedAllContexts();
        if (whole) update.Invalidate(kAll);
        std::string error;
        REQUIRE_MESSAGE(renderer->Render(update, &error), error);
        REQUIRE_MESSAGE(context->Wait(&error), error);
    }
    void Fill(const std::vector<std::uint8_t>& bytes) {
        std::string error;
        Frame* frame = context->BeginFrame(&error);
        REQUIRE_MESSAGE(frame != nullptr, error);
        const std::optional<BufferRange> range = frame->Allocate(Arena::Staging, bytes.size(), 4);
        REQUIRE(range.has_value());
        std::memcpy(frame->Bytes(*range).data(), bytes.data(), bytes.size());
        REQUIRE(frame->CopyToSurface(*range, destination, kAll));
        REQUIRE_MESSAGE(context->EndFrame(FrameEnd::Wait, &error), error);
    }
    std::vector<float> Pixels() {
        std::string error;
        std::vector<float> got;
        REQUIRE_MESSAGE(context->ReadBack(destination, 0, kAll, got, &error), error);
        return got;
    }
};

} // namespace

TEST_CASE("Render::Renderer: Update_NoDamageNoSubmit, a frame with nothing committed records and submits nothing") {
    Rig rig;
    if (!rig.Open()) return;
    Layer root, a;
    Place(root, 0, 0, kSide, kSide, 0.1f, 0.2f, 0.3f);
    Place(a, 10, 10, 20, 20, 1, 0, 0);
    root.AddSublayer(&a);
    rig.layers.SetRoot(&root);
    rig.Draw();
    const std::uint64_t submits = rig.context->Stats().submits;
    CHECK(submits > 0);
    rig.Draw();
    CHECK(rig.context->Stats().submits == submits);
}

TEST_CASE("Render::Renderer: a moved layer redraws inside its old and new bounds only") {
    Rig rig;
    if (!rig.Open()) return;
    Layer root, a;
    Place(root, 0, 0, kSide, kSide, 0.25f, 0.5f, 0.75f);
    Place(a, 10, 12, 20, 16, 1, 0, 0);
    root.AddSublayer(&a);
    rig.layers.SetRoot(&root);
    rig.Draw();

    // What the first frame drew is put back to the pattern: only the damage of the next frame may change it.
    const std::vector<std::uint8_t> pattern = Pattern();
    rig.Fill(pattern);
    a.SetPosition(36 + 10, 30 + 8);
    rig.Draw();
    const std::vector<float> got = rig.Pixels();

    const auto inside = [](int x, int y, int bx, int by, int bw, int bh) { return x >= bx && y >= by && x < bx + bw && y < by + bh; };
    int wrong = 0, firstX = -1, firstY = -1;
    for (int y = 0; y < kSide; ++y)
        for (int x = 0; x < kSide; ++x) {
            const std::size_t i = static_cast<std::size_t>(y * kSide + x);
            float want[4];
            if (inside(x, y, 36, 30, 20, 16)) {
                want[0] = 1, want[1] = 0, want[2] = 0, want[3] = 1;
            } else if (inside(x, y, 10, 12, 20, 16)) {
                want[0] = 0.25f, want[1] = 0.5f, want[2] = 0.75f, want[3] = 1;
            } else {
                want[0] = pattern[4 * i + 2] / 255.0f, want[1] = pattern[4 * i + 1] / 255.0f, want[2] = pattern[4 * i] / 255.0f;
                want[3] = 1;
            }
            for (int c = 0; c < 4; ++c)
                if (std::lround(got[4 * i + static_cast<std::size_t>(c)] * 255.0f) != std::lround(want[c] * 255.0f)) {
                    if (wrong++ == 0) firstX = x, firstY = y;
                    break;
                }
        }
    INFO("first wrong pixel (" << firstX << ", " << firstY << ")");
    CHECK(wrong == 0);
    CHECK(Platform::GetValidationCounts().errors == 0);
}

TEST_CASE("the swap: the shape no opaque root covers is cleared inside the damage") {
    Rig rig;
    if (!rig.Open()) return;
    rig.renderer->SetClearsUncovered(true);
    // A root with no colour of its own covers nothing opaquely; the child covers its own rectangle.
    Layer root, a;
    root.SetBounds({0, 0, kSide, kSide});
    root.SetPosition(kSide * 0.5, kSide * 0.5);
    Place(a, 10, 12, 20, 16, 1, 0, 0);
    root.AddSublayer(&a);
    rig.layers.SetRoot(&root);
    const std::vector<std::uint8_t> marker = Pattern();
    rig.Fill(marker);
    rig.Draw(true);   // a new buffer: the swap makes its damage whole
    // The first frame's damage is the whole root: the marker is gone everywhere but under the child, which is red.
    std::vector<float> got = rig.Pixels();
    const auto inside = [](int x, int y, int bx, int by, int bw, int bh) { return x >= bx && y >= by && x < bx + bw && y < by + bh; };
    int wrong = 0;
    for (int y = 0; y < kSide; ++y)
        for (int x = 0; x < kSide; ++x) {
            const std::size_t i = static_cast<std::size_t>(y * kSide + x);
            const bool red = inside(x, y, 10, 12, 20, 16);
            const float want[4] = {red ? 1.0f : 0.0f, 0.0f, 0.0f, red ? 1.0f : 0.0f};
            for (int c = 0; c < 4; ++c)
                if (std::lround(got[4 * i + static_cast<std::size_t>(c)] * 255.0f) != std::lround(want[c] * 255.0f)) {
                    ++wrong;
                    break;
                }
        }
    CHECK(wrong == 0);

    // The marker put back, the child moves: inside the old and new bounds the destination is cleared or red, outside the
    // damage it keeps the marker.
    rig.Fill(marker);
    a.SetPosition(36 + 10, 30 + 8);
    rig.Draw();
    got = rig.Pixels();
    wrong = 0;
    for (int y = 0; y < kSide; ++y)
        for (int x = 0; x < kSide; ++x) {
            const std::size_t i = static_cast<std::size_t>(y * kSide + x);
            float want[4];
            if (inside(x, y, 36, 30, 20, 16)) {
                want[0] = 1, want[1] = 0, want[2] = 0, want[3] = 1;
            } else if (inside(x, y, 10, 12, 20, 16)) {
                want[0] = want[1] = want[2] = want[3] = 0;
            } else {
                want[0] = marker[4 * i + 2] / 255.0f, want[1] = marker[4 * i + 1] / 255.0f, want[2] = marker[4 * i] / 255.0f;
                want[3] = 1;
            }
            for (int c = 0; c < 4; ++c)
                if (std::lround(got[4 * i + static_cast<std::size_t>(c)] * 255.0f) != std::lround(want[c] * 255.0f)) {
                    ++wrong;
                    break;
                }
        }
    CHECK(wrong == 0);
    // Without the feature the same frame leaves what was there (stage 3's destination is the caller's to clear).
    rig.renderer->SetClearsUncovered(false);
    rig.Fill(marker);
    a.SetPosition(10 + 10, 12 + 8);
    rig.Draw();
    got = rig.Pixels();
    const std::size_t at = static_cast<std::size_t>(40 * kSide + 40);
    CHECK(std::lround(got[4 * at] * 255.0f) == marker[4 * at + 2]);
    CHECK(Platform::GetValidationCounts().errors == 0);
}

TEST_CASE("the frame's time: NextTime of a backdrop with an updateRate is the last capture plus its interval") {
    LayerContext layers;
    Layer root, below, glass;
    Place(root, 0, 0, kSide, kSide, 0.2f, 0.2f, 0.2f);
    Place(below, 2, 2, 10, 10, 0.5f, 0.5f, 0.5f);
    Place(glass, 8, 8, 40, 40, 0.1f, 0.1f, 0.1f);
    glass.SetBackgroundColor(0.1f, 0.1f, 0.1f, 0.5f);
    BackdropRecord record;
    record.flags = BackdropRecord::kEnabled;
    record.updateRate = 0.25f;
    glass.SetBackdrop(record);
    root.AddSublayer(&below);
    root.AddSublayer(&glass);
    layers.SetRoot(&root);
    layers.Commit();
    {
        Update first(kAll, 1);
        first.SetTime(2.0);
        first.AddContext(layers);
        first.AddedAllContexts();
        CHECK(first.NextTime() == std::numeric_limits<double>::infinity());
    }
    // The capture the renderer would have made at the frame's time.
    BackdropState& state = *layers.HandleOf(glass)->node->backdrop;
    state.lastCapture = 2.0;
    // A layer under the glass moves inside the interval: the capture it asks for is missed, and the next time is the last
    // capture's plus the interval, whatever the frame's own time is.
    below.SetPosition(20 + 5, 20 + 5);
    layers.Commit();
    Update second(kAll, 2);
    second.SetTime(2.1);
    second.AddContext(layers);
    second.AddedAllContexts();
    REQUIRE(second.Backdrops().size() == 1);
    // The record's interval is the rate less the half millisecond the stamp test allows (Update.cpp).
    CHECK(second.Backdrops()[0].interval == doctest::Approx(0.2495).epsilon(1e-6));
    CHECK(second.NextTime() == doctest::Approx(2.0 + static_cast<double>(second.Backdrops()[0].interval)).epsilon(1e-9));
}
