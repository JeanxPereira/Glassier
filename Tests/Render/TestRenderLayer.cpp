#include <Glassier/Render/Layer.h>
#include "Render/Tree.h"
#include "Render/Update.h"

#include <doctest/doctest.h>

#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>

using namespace Glassier::Render;

TEST_CASE("Render::Layer: the sublayer comparison of set_object") {
    Layer root, a, b, c;
    root.AddSublayer(&a);
    root.AddSublayer(&b);
    LayerContext ctx;
    ctx.SetRoot(&root);
    ctx.Commit();
    Handle* ha = ctx.HandleOf(a);
    Handle* hb = ctx.HandleOf(b);
    ha->reached = {0, 0, 10, 10};
    hb->reached = {20, 0, 10, 10};
    ha->flags[0] = hb->flags[0] = 0;
    ctx.TakeDirty();

    SUBCASE("a removed sublayer's last bounds are invalidated at once, an added one gets bit 1") {
        b.RemoveFromSuperlayer();
        root.AddSublayer(&c);
        ctx.Commit();
        CHECK(ctx.Dirty().Contains({20, 0, 10, 10}));
        CHECK_FALSE(ctx.Dirty().Intersects({0, 0, 10, 10}));
        CHECK((ctx.HandleOf(c)->flags[0] & 2) != 0);
        CHECK((ha->flags[0] & 2) == 0);
    }
    SUBCASE("a swap: the shortest edit removes one and adds it back, a deletion first") {
        root.AddSublayer(&a);   // [b, a]
        ctx.Commit();
        CHECK(ctx.Dirty().Contains({0, 0, 10, 10}));
        CHECK_FALSE(ctx.Dirty().Intersects({20, 0, 10, 10}));
        CHECK((ha->flags[0] & 2) != 0);
        CHECK((hb->flags[0] & 2) == 0);
    }
}

TEST_CASE("Render::LayerContext: the dirty shape is dropped for its bounds past 64 rectangles") {
    LayerContext ctx;
    for (int i = 0; i < 64; ++i) ctx.Invalidate({i * 4, 0, 2, 2});
    CHECK(ctx.Dirty().Count() == 64);
    CHECK_FALSE(ctx.Collapsed());
    ctx.Invalidate({300, 0, 2, 2});
    CHECK(ctx.Collapsed());
    CHECK(ctx.Dirty().Count() == 1);
    ctx.Invalidate({0, 50, 1, 1});
    const Bounds b = ctx.Dirty().GetBounds();
    CHECK(b.x == 0);
    CHECK(b.w == 302);
    CHECK(b.h == 51);
    ctx.Invalidate({0, 0, 0, 9});   // empty: ignored
    CHECK(ctx.TakeDirty().Count() == 1);
    CHECK(ctx.Dirty().Empty());
}

TEST_CASE("Render::Layer: a value set again marks nothing") {
    Layer layer;
    layer.SetHidden(false);
    layer.SetPosition(0.0, 0.0);
    CHECK(layer.DirtyMask() == 0);   // the values a layer is made with
    layer.SetBackgroundColor(0.5f, 0.5f, 0.5f, 1.0f);
    const std::uint32_t marked = layer.DirtyMask();
    CHECK(marked != 0);
    layer.SetBackgroundColor(0.5f, 0.5f, 0.5f, 1.0f);
    CHECK(layer.DirtyMask() == marked);
}

TEST_CASE("Render::LayerContext: a layer that goes takes its handle and its tree node at the next commit") {
    Layer root, held;
    root.SetBounds({0, 0, 100, 100});
    LayerContext ctx;
    ctx.SetRoot(&root);
    ctx.Commit();
    for (int i = 0; i < 20; ++i) {
        auto group = std::make_unique<Layer>(), leaf = std::make_unique<Layer>(), mask = std::make_unique<Layer>();
        leaf->SetBounds({0, 0, 10, 10});
        group->AddSublayer(leaf.get());
        group->SetMask(mask.get());
        root.AddSublayer(group.get());
        ctx.Commit();
        CHECK(ctx.HandleCount() == 4);
        Update update({0, 0, 100, 100});
        update.AddContext(ctx);
        update.AddedAllContexts();
    }
    ctx.Commit();
    CHECK(ctx.HandleCount() == 1);

    // Its superlayer is out of the tree when it goes: the handle waits for the commit that no longer lists it.
    auto leaf = std::make_unique<Layer>();
    held.AddSublayer(leaf.get());
    root.AddSublayer(&held);
    ctx.Commit();
    held.RemoveFromSuperlayer();
    leaf.reset();
    ctx.Commit();
    CHECK(ctx.HandleCount() == 3);
    root.AddSublayer(&held);
    ctx.Commit();
    CHECK(ctx.HandleCount() == 2);
}
