#include <Glassier/Render/Layer.h>
#include "Render/Tree.h"
#include "Render/Update.h"

#include <doctest/doctest.h>

#include <set>
#include <utility>

using namespace Glassier::Render;

namespace {

// A layer of a solid colour placed by its top-left corner (anchor 0.5: the position is the centre).
void Place(Layer& l, double x, double y, double w, double h, float alpha = 1.0f) {
    l.SetBounds({0, 0, w, h});
    l.SetPosition(x + w * 0.5, y + h * 0.5);
    l.SetBackgroundColor(0.2f, 0.4f, 0.6f, alpha);
}

std::set<std::pair<int, int>> Pixels(const Region& r) {
    std::set<std::pair<int, int>> out;
    for (const Bounds& b : r.Rects())
        for (int y = b.y; y < b.y + b.h; ++y)
            for (int x = b.x; x < b.x + b.w; ++x) out.insert({x, y});
    return out;
}

std::set<std::pair<int, int>> Pixels(std::initializer_list<Bounds> rects) {
    Region r;
    for (const Bounds& b : rects) r.Unite(b);
    return Pixels(r);
}

Region Frame(LayerContext& ctx, std::uint32_t seed) {
    Update u({0, 0, 200, 200}, seed);
    u.AddContext(ctx);
    u.AddedAllContexts();
    Region d;
    d.Unite(u.Damage());
    return d;
}

} // namespace

TEST_CASE("Render::Update: damage is where a changed layer was and is, as bounding rectangles") {
    Layer root, a, b, c;
    Place(root, 0, 0, 200, 200, 0.0f);
    root.SetBackgroundColor(0, 0, 0, 0);
    Place(a, 10, 10, 20, 20);
    Place(b, 50, 10, 20, 20);
    Place(c, 90.5, 10, 20, 20, 0.5f);
    root.AddSublayer(&a);
    root.AddSublayer(&b);
    root.AddSublayer(&c);
    LayerContext ctx;
    ctx.SetRoot(&root);
    ctx.Commit();

    // The first frame: the root's new bounds are its subtree's (it draws nothing itself), and its invalidation stands
    // for its sublayers' (theirs are skipped while the parent's walk has bit 1).
    const Region first = Frame(ctx, 1);
    CHECK(Pixels(first) == Pixels({{10, 10, 101, 20}}));

    SUBCASE("nothing committed: no damage, and the nodes are kept") {
        TreeNode* nodeA = ctx.HandleOf(a)->node;
        CHECK(Frame(ctx, 2).Empty());
        CHECK(ctx.HandleOf(a)->node == nodeA);
    }
    SUBCASE("a move: the old bounds and the new") {
        a.SetPosition(40 + 10, 60 + 10);
        ctx.Commit();
        CHECK(Pixels(Frame(ctx, 2)) == Pixels({{10, 10, 20, 20}, {40, 60, 20, 20}}));
    }
    SUBCASE("an opacity change: the bounds once") {
        b.SetOpacity(0.5f);
        ctx.Commit();
        CHECK(Pixels(Frame(ctx, 2)) == Pixels({{50, 10, 20, 20}}));
    }
    SUBCASE("Update_RemoveAndMoveDamage: the removed layer's last bounds and the moved one's old and new") {
        b.RemoveFromSuperlayer();
        c.SetPosition(150 + 10, 150 + 10);
        ctx.Commit();
        CHECK(Pixels(Frame(ctx, 2)) == Pixels({{50, 10, 20, 20}, {90, 10, 21, 20}, {150, 150, 20, 20}}));
    }
    SUBCASE("a rectangle the driver adds") {
        Update u({0, 0, 200, 200}, 2);
        u.AddContext(ctx);
        u.Invalidate({190, 190, 30, 30});
        u.AddedAllContexts();
        CHECK(Pixels(u.Damage()) == Pixels({{190, 190, 10, 10}}));
    }
}

TEST_CASE("Render::Update: what changes in a layer with a shadow is damage as far as its shadow goes") {
    Layer root, group, a;
    Place(root, 0, 0, 200, 200, 0.0f);
    root.SetBackgroundColor(0, 0, 0, 0);
    Place(group, 0, 0, 200, 200, 0.0f);
    group.SetBackgroundColor(0, 0, 0, 0);
    group.SetShadowOpacity(1.0f), group.SetShadowRadius(5.0f), group.SetShadowOffset(0.0f, 4.0f);
    Place(a, 60, 60, 20, 20);
    root.AddSublayer(&group), group.AddSublayer(&a);
    LayerContext ctx;
    ctx.SetRoot(&root), ctx.Commit();
    Frame(ctx, 1);
    a.SetPosition(130 + 10, 130 + 10);
    ctx.Commit();
    // 2.8 x 5 on each side of the layer moved down by 4, and the layer itself.
    CHECK(Pixels(Frame(ctx, 2)) == Pixels({{46, 50, 48, 48}, {116, 120, 48, 48}}));
}

TEST_CASE("Render::Update: the tree node's fields") {
    Layer root, a, inner;
    Place(root, 0, 0, 100, 100);
    Place(a, 10, 20, 40, 30);
    a.SetOpacity(0.5f);
    Place(inner, 5, 5, 10, 10);
    a.AddSublayer(&inner);
    root.AddSublayer(&a);
    LayerContext ctx;
    ctx.SetRoot(&root);
    ctx.Commit();
    Frame(ctx, 1);

    TreeNode* nr = ctx.HandleOf(root)->node;
    TreeNode* na = ctx.HandleOf(a)->node;
    TreeNode* ni = ctx.HandleOf(inner)->node;
    REQUIRE(nr != nullptr);
    REQUIRE(na != nullptr);
    REQUIRE(ni != nullptr);
    CHECK(na->parent == nr);
    CHECK(ni->parent == na);
    REQUIRE(nr->sublayers.size() == 1);
    CHECK(nr->sublayers[0] == na);
    // The frame transform is a translation into the parent's space: position less the anchor's offset.
    CHECK_FALSE(na->matrix.has_value());
    CHECK(na->translation[0] == 10.0);
    CHECK(na->translation[1] == 20.0);
    CHECK(na->colour == 0x80808080u);
    CHECK(nr->colour == 0xFFFFFFFFu);
    // Bounds on the target through both translations.
    CHECK(ni->boundsOnTarget.x == 15);
    CHECK(ni->boundsOnTarget.y == 25);
    CHECK(ni->boundsOnTarget.w == 10);
    CHECK(na->boundsOnTarget.x == 10);
    CHECK(na->boundsOnTarget.w == 40);

    SUBCASE("hidden gives colour 0 and the node is culled; its sublayer takes colour 0") {
        a.SetHidden(true);
        ctx.Commit();
        Frame(ctx, 2);
        TreeNode* n = ctx.HandleOf(a)->node;
        CHECK(n->colour == 0);
        CHECK((n->flags & 0x10) != 0);
        CHECK(ctx.HandleOf(inner)->node->colour == 0);
    }
    SUBCASE("a transform: the matrix carries the anchor, the position and the bounds' origin") {
        a.SetTransform({2, 0, 0, 0, 0, 2, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1});
        ctx.Commit();
        Frame(ctx, 2);
        TreeNode* n = ctx.HandleOf(a)->node;
        REQUIRE(n->matrix.has_value());
        // Centre (30, 35) stays; each side doubles: x from -10 to 70, y from 5 to 65.
        CHECK(n->boundsOnTarget.x == -10);
        CHECK(n->boundsOnTarget.y == 5);
        CHECK(n->boundsOnTarget.w == 80);
        CHECK(n->boundsOnTarget.h == 60);
    }
    SUBCASE("a perspective: the bounds are the projected corners', and nothing is opaque") {
        // w = 1 - x / 80 about the centre (30, 35): the right side is 20 / 0.75 away and half as far again up and down, the left 20 / 1.25.
        a.SetOpacity(1.0f);
        a.SetTransform({1, 0, 0, -0.0125, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1});
        ctx.Commit();
        Frame(ctx, 2);
        const TreeNode* n = ctx.HandleOf(a)->node;
        CHECK(n->boundsOnTarget.x == 14);
        CHECK(n->boundsOnTarget.y == 15);
        CHECK(n->boundsOnTarget.w == 43);
        CHECK(n->boundsOnTarget.h == 40);
        CHECK(n->opaque.Empty());
    }
}

TEST_CASE("Render::Update: a layer under an opaque one in front is cut by it; masksToBounds clips the sublayers") {
    Layer root, back, front;
    Place(root, 0, 0, 100, 100, 0.0f);
    root.SetBackgroundColor(0, 0, 0, 0);
    Place(back, 0, 0, 60, 20);
    Place(front, 30, 0, 30, 20);
    root.AddSublayer(&back);
    root.AddSublayer(&front);
    LayerContext ctx;
    ctx.SetRoot(&root);
    ctx.Commit();
    Frame(ctx, 1);
    const Bounds bb = ctx.HandleOf(back)->node->boundsOnTarget;
    CHECK(bb.x == 0);
    CHECK(bb.w == 30);
    CHECK((ctx.HandleOf(back)->flags[0] & 0x40) != 0);   // occluded

    Layer clipper, wide;
    Place(clipper, 10, 50, 20, 20);
    clipper.SetMasksToBounds(true);
    Place(wide, -50, -50, 200, 200);
    clipper.AddSublayer(&wide);
    root.AddSublayer(&clipper);
    ctx.Commit();
    Frame(ctx, 2);
    const Bounds wb = ctx.HandleOf(wide)->node->boundsOnTarget;
    CHECK(wb.x == 10);
    CHECK(wb.y == 50);
    CHECK(wb.w == 20);
    CHECK(wb.h == 20);
}
