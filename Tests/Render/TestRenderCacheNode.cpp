#include <doctest/doctest.h>

#include <Glassier/Render/GpuDevice.h>
#include <Glassier/Render/Context.h>
#include <Glassier/Render/Frame.h>
#include "Render/Graph.h"
#include <Glassier/Render/Layer.h>
#include "Render/Renderer.h"
#include "Render/Update.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <memory>
#include <string>
#include <vector>
#include "../Unverified.h"

// CacheNode (cache_node 0x18dfc4d30, retain_surface 0x18dfbe07c, compute_dod 0x18dfbda18, grow_roi 0x18dfbdc24,
// propagate_roi 0x18dfbde8c) and the rasterized group's QuadNode (0x18dd88274): RU "Cached surfaces", LG step 7, QN R2.

using namespace Glassier;
using namespace Glassier::Render;

namespace {

void Place(Layer& l, double x, double y, double w, double h, float r, float g, float b, float a = 1.0f) {
    l.SetBounds({0, 0, w, h});
    l.SetPosition(x + w * 0.5, y + h * 0.5);
    l.SetBackgroundColor(r, g, b, a);
}

// A destination of `side` pixels, its context and renderer; a frame is a commit, an update of the next seed, a render.
struct Rig {
    int side = 64;
    std::string error;
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context;
    Surface* destination = nullptr;
    std::unique_ptr<Renderer> renderer;
    LayerContext layers;
    std::uint32_t seed = 0;
    std::uint32_t lastSeed = 0;
    std::vector<DrawRecord> draws;

    Bounds All() const { return {0, 0, side, side}; }

    bool Open(int size = 64) {
        side = size;
        gpu = Platform::GpuDevice::Create(nullptr, &error);
        if (!gpu) {
            Unverified() << "NOT VERIFIED: no GPU device (" << error << ")\n";
            return false;
        }
        context = Context::Create(gpu, &error);
        REQUIRE_MESSAGE(context != nullptr, error);
        SurfaceProperties properties;
        properties.format = PixelFormat::Bgra8Unorm;
        destination = context->CreateSurface(All(), kExactSize | kPersistent | 0xF, properties, "destination", &error);
        REQUIRE_MESSAGE(destination != nullptr, error);
        renderer = Renderer::Create(*context);
        renderer->SetDestination(destination);
        return true;
    }
    std::vector<float> Draw() {
        layers.Commit();
        lastSeed = ++seed;
        Update update(All(), lastSeed);
        update.AddContext(layers);
        update.AddedAllContexts();
        REQUIRE_MESSAGE(renderer->Render(update, &error), error);
        REQUIRE_MESSAGE(context->Wait(&error), error);
        draws = context->Draws();
        std::vector<float> got;
        REQUIRE_MESSAGE(context->ReadBack(destination, 0, All(), got, &error), error);
        return got;
    }
    // The draws of the last frame that went into the destination, and those that went into another surface.
    std::pair<int, int> DrawsIntoDestinationAndElsewhere() const {
        int into = 0, elsewhere = 0;
        for (const DrawRecord& d : draws) {
            if (d.surfaceWidth == static_cast<std::int32_t>(side) && d.surfaceHeight == static_cast<std::int32_t>(side) && d.surfaceX == 0 &&
                d.surfaceY == 0)
                ++into;
            else
                ++elsewhere;
        }
        return {into, elsewhere};
    }
};

// root < group (rasterized or not) < { solid, translucent }; every rectangle at integer coordinates.
struct Scene {
    Layer root, group, solid, glass;
    explicit Scene(LayerContext& layers, bool rasterize) {
        Place(root, 0, 0, 64, 64, 0.2f, 0.4f, 0.6f);
        Place(group, 10, 12, 30, 24, 0.7f, 0.1f, 0.1f);
        Place(solid, 3, 4, 12, 10, 0.1f, 0.8f, 0.2f);
        Place(glass, 8, 9, 14, 10, 0.25f, 0.25f, 0.0f, 0.5f);
        group.SetShouldRasterize(rasterize);
        group.AddSublayer(&solid);
        group.AddSublayer(&glass);
        root.AddSublayer(&group);
        layers.SetRoot(&root);
    }
};

struct Prepared {
    Update update;
    Graph graph;
    explicit Prepared(Rig& rig) : update(rig.All(), 1), graph(rig.All()) {
        rig.layers.Commit();
        update.AddContext(rig.layers);
        update.AddedAllContexts();
        graph.SetContext(rig.context.get());
        graph.Prepare(update.Roots(), Region(rig.All()));
    }
    GraphLayer& Group() { return *graph.SublayersOf(*graph.Roots()[0]->layerNode)[0]; }
};

} // namespace

TEST_CASE("Render::CacheNode: the second frame draws the item and none of the subtree") {
    Rig rig;
    if (!rig.Open()) return;
    Scene scene(rig.layers, true);
    rig.Draw();
    const auto [firstInto, firstElsewhere] = rig.DrawsIntoDestinationAndElsewhere();
    // The root's colour and the item's quad into the destination; the group's colour and its two sublayers into the item.
    CHECK(firstInto == 2);
    CHECK(firstElsewhere == 3);
    // A position alone is not in the seed's groups: the group is drawn at its new place, from the item.
    const std::uint32_t seedBefore = rig.layers.HandleOf(scene.group)->cacheSeed;
    scene.group.SetPosition(scene.group.Fields().position[0] + 5.0, scene.group.Fields().position[1] + 3.0);
    const std::vector<float> moved = rig.Draw();
    CHECK(rig.layers.HandleOf(scene.group)->cacheSeed == seedBefore);
    const auto [secondInto, secondElsewhere] = rig.DrawsIntoDestinationAndElsewhere();
    // The damage is the old place and the new: the root's colour and the item's quad once per rectangle of it.
    CHECK(secondInto > 0);
    CHECK(secondElsewhere == 0);
    for (const DrawRecord& d : rig.draws) CHECK((d.textureFunction == 0 || d.textureFunction == 1));
    // And the pixels are the subtree at the new place.
    Rig direct;
    REQUIRE(direct.Open());
    Scene reference(direct.layers, false);
    reference.group.SetPosition(reference.group.Fields().position[0] + 5.0, reference.group.Fields().position[1] + 3.0);
    CHECK(moved == direct.Draw());
}

TEST_CASE("Render::CacheNode: a change inside the subtree changes the seed and redraws") {
    Rig rig;
    if (!rig.Open()) return;
    Scene scene(rig.layers, true);
    rig.Draw();
    Handle* handle = rig.layers.HandleOf(scene.group);
    const std::uint32_t before = handle->cacheSeed;
    CHECK(before == rig.lastSeed);   // prepare_layer0 (0x18dec8d40) stored the update's seed at the first frame
    // A descendant committed: its report gives the group walk bit 4, which stamps handle+84 with this update's seed.
    scene.solid.SetBackgroundColor(0.9f, 0.9f, 0.1f, 1.0f);
    const std::vector<float> after = rig.Draw();
    CHECK(handle->cacheSeed == rig.lastSeed);
    CHECK(handle->cacheSeed != before);
    const auto [into, elsewhere] = rig.DrawsIntoDestinationAndElsewhere();
    CHECK(into == 2);
    CHECK(elsewhere == 3);
    const float* p = after.data() + (static_cast<std::size_t>(12 + 4 + 2) * 64 + (10 + 3 + 2)) * 4;
    CHECK(std::fabs(p[0] - 0.9f) <= 1.0f / 255.0f);
    CHECK(std::fabs(p[1] - 0.9f) <= 1.0f / 255.0f);
    CHECK(std::fabs(p[2] - 0.1f) <= 1.0f / 255.0f);
}

TEST_CASE("Render::CacheNode: grow_roi rounds to tiles of 256, and of 1024 when the item's surface does not contain the ROI") {
    Rig rig;
    if (!rig.Open(512)) return;
    Layer root, big;
    Place(root, 0, 0, 512, 512, 0.2f, 0.4f, 0.6f);
    big.SetBounds({0, 0, 1400, 1400});
    big.SetBackgroundColor(0.7f, 0.1f, 0.1f, 1.0f);
    big.SetShouldRasterize(true);
    // A translation of (-300, -300): layer space [300, 812) is what shows.
    big.SetPosition(700.0 - 300.0, 700.0 - 300.0);
    root.AddSublayer(&big);
    rig.layers.SetRoot(&root);
    rig.Draw();
    Handle* handle = rig.layers.HandleOf(big);
    CacheItem* item = rig.context->CacheFetch({handle->cacheNumber, handle->cacheSeed});
    REQUIRE(item != nullptr);
    Surface* held = rig.context->CacheGetSurface(item, {300, 300, 10, 10});
    REQUIRE(held != nullptr);
    // The ROI [300, 812) to tiles of 256: [256, 1024); a pixel each for the CacheNode and the LayerNode: [254, 1026).
    CHECK((held->bounds.x == 254 && held->bounds.y == 254 && held->bounds.w == 772 && held->bounds.h == 772));
    // Scrolled to [900, 1400), outside the surface: tiles of 1024, and the axis whose domain is at most a tile longer than
    // the ROI (1400 - 500) takes the whole domain [0, 1400): a pixel more for each node.
    big.SetPosition(700.0 - 900.0, 700.0 - 900.0);
    rig.Draw();
    item = rig.context->CacheFetch({handle->cacheNumber, handle->cacheSeed});
    held = rig.context->CacheGetSurface(item, {900, 900, 10, 10});
    REQUIRE(held != nullptr);
    CHECK((held->bounds.x == -1 && held->bounds.y == -1 && held->bounds.w == 1402 && held->bounds.h == 1402));
}

TEST_CASE("Render::CacheNode: a CacheNode's item leaves after 29 frames unused") {
    Rig rig;
    if (!rig.Open()) return;
    Scene scene(rig.layers, true);
    rig.Draw();
    CHECK(rig.context->Stats().cacheBytes > 0);
    scene.group.RemoveFromSuperlayer();
    // Not fetched again: Context::collect (0x18dd4e6c8) frees an item not fetched for more than 29 frames.
    for (int frame = 2; frame <= 29; ++frame) {
        scene.root.SetBackgroundColor(0.2f + 0.01f * static_cast<float>(frame), 0.4f, 0.6f, 1.0f);
        rig.Draw();
        REQUIRE(rig.context->Stats().cacheBytes > 0);
    }
    CHECK(rig.context->Stats().cacheBytes > 0);   // 29 frames: seed - item seed == 29, not above 29
    scene.root.SetBackgroundColor(0.1f, 0.4f, 0.6f, 1.0f);
    rig.Draw();
    CHECK(rig.context->Stats().cacheBytes == 0);
}

TEST_CASE("Render::CacheNode: a rasterized subtree equals the same subtree drawn directly") {
    Rig cached, direct;
    if (!cached.Open() || !direct.Open()) return;
    Scene a(cached.layers, true), b(direct.layers, false);
    const std::vector<float> got = cached.Draw();
    const std::vector<float> want = direct.Draw();
    REQUIRE(got.size() == want.size());
    std::size_t differing = 0;
    for (std::size_t i = 0; i < got.size(); ++i) differing += got[i] != want[i] ? 1 : 0;
    CHECK(differing == 0);
    // Not a trivial equality: the group's pixels are not the root's.
    const float* inside = got.data() + (static_cast<std::size_t>(12 + 20) * 64 + (10 + 25)) * 4;
    CHECK(std::lround(inside[0] * 255.0f) == std::lround(0.7f * 255.0f));
}

TEST_CASE("Render::CacheNode: the seams: rasterizeInParentSpace, preloadsCache, a rasterizationScale other than 1, prefers display compositing") {
    const auto prepare = [](auto&& configure) {
        LayerContext layers;
        Layer root, group;
        Place(root, 0, 0, 64, 64, 0.2f, 0.4f, 0.6f);
        Place(group, 10, 12, 30, 24, 0.7f, 0.1f, 0.1f);
        group.SetShouldRasterize(true);
        configure(group);
        root.AddSublayer(&group);
        layers.SetRoot(&root);
        layers.Commit();
        const Bounds all {0, 0, 64, 64};
        Update update(all, 1);
        update.AddContext(layers);
        update.AddedAllContexts();
        Graph graph(all);
        graph.Prepare(update.Roots(), Region(all));
    };
    CHECK_THROWS_WITH_AS(prepare([](Layer& l) { l.SetRasterizeInParentSpace(true); }), doctest::Contains("NOT VERIFIED: rasterizeInParentSpace"),
                         std::logic_error);
    CHECK_THROWS_WITH_AS(prepare([](Layer& l) { l.SetPreloadsCache(true); }), doctest::Contains("NOT VERIFIED: preloadsCache"),
                         std::logic_error);
    CHECK_THROWS_WITH_AS(prepare([](Layer& l) { l.SetRasterizationScale(2.0f); }), doctest::Contains("R7"), std::logic_error);
    CHECK_THROWS_WITH_AS(prepare([](Layer& l) { l.SetRasterizationPrefersDisplayCompositing(true); }),
                         doctest::Contains("NOT VERIFIED: rasterizationPrefersDisplayCompositing"), std::logic_error);
}
