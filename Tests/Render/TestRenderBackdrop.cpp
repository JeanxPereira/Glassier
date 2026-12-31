#include <Glassier/Render/Backdrop.h>
#include <Glassier/Render/Layer.h>
#include "Render/Tree.h"
#include <Glassier/Render/Types.h>
#include "Render/Update.h"

#include <doctest/doctest.h>

#include <limits>

using namespace Glassier::Render;

namespace {

void Place(Layer& l, double x, double y, double w, double h) {
    l.SetBounds({0, 0, w, h});
    l.SetPosition(x + w * 0.5, y + h * 0.5);
    l.SetBackgroundColor(0.2f, 0.4f, 0.6f, 1.0f);
}

void Run(LayerContext& ctx, std::uint32_t seed) {
    Update u({0, 0, 200, 200}, seed);
    u.AddContext(ctx);
    u.AddedAllContexts();
}

} // namespace

TEST_CASE("Render::Layer: a commit of a descendant alone keeps every group of the layer over it") {
    Layer root, glass, child;
    Place(root, 0, 0, 200, 200), Place(glass, 10, 10, 100, 60), Place(child, 0, 0, 10, 10);
    BackdropRecord record;
    record.marginWidth = 7.0f;
    glass.SetBackdrop(record);
    glass.SetName("glass");
    glass.SetFilters({Filter::Make(Filter::kGlassBackground)});
    glass.SetBackgroundFilters({Filter::Make(Filter::kGaussianBlur)});
    glass.SetCompositingFilter(Filter::Make(Filter::kDestIn));
    glass.AddSublayer(&child);
    root.AddSublayer(&glass);
    LayerContext ctx;
    ctx.SetRoot(&root);
    ctx.Commit();
    child.SetPosition(40, 40);
    ctx.Commit();
    const LayerFields& f = ctx.HandleOf(glass)->current->fields;
    CHECK(f.subclass == kSubclassBackdrop);
    CHECK(f.backdrop.marginWidth == 7.0f);
    CHECK(f.name == "glass");
    CHECK(f.filters.size() == 1);
    CHECK(f.backgroundFilters.size() == 1);
    CHECK(static_cast<bool>(f.compositingFilter));
}

TEST_CASE("Render::Filter: the glass filters' regions with the keys' defaults") {
    using Glassier::Material::Filter::Rect;
    LayerFields layer;
    layer.bounds = {0, 0, 100, 60};
    layer.subclass = kSubclassBackdrop;
    layer.backdrop.flags = BackdropRecord::kEnabled;
    layer.backdrop.marginWidth = 16.0f;
    const auto glass = Filter::Make(Filter::kGlassBackground);
    const auto fore = Filter::Make(Filter::kGlassForeground);

    // get_backdrop_bounds: the layer's bounds outset by the margin; a negative margin is 0 under the flag.
    Rect b = BackdropBounds(layer);
    CHECK(b.x == -16.0); CHECK(b.y == -16.0); CHECK(b.w == 132.0); CHECK(b.h == 92.0);
    LayerFields neg = layer;
    neg.backdrop.marginWidth = -4.0f;
    CHECK(BackdropBounds(neg).w == 92.0);
    neg.backdrop.flags |= BackdropRecord::kSourceSublayerDefinesBounds;
    CHECK(BackdropBounds(neg).w == 100.0);

    // DOD: R0 grown by 280 and met with the bounds, then the shadow (63.75, moved by (0, 10)) met with the backdrop's
    // clip, which it fills.
    Rect d = GlassBackgroundDod(*glass, layer, {0, 0, 100, 60});
    CHECK(d.x == -16.0); CHECK(d.y == -16.0); CHECK(d.w == 132.0); CHECK(d.h == 92.0);
    // A plain layer's clip is its bounds.
    LayerFields plain;
    plain.bounds = {0, 0, 100, 60};
    d = GlassBackgroundDod(*glass, plain, {0, 0, 100, 60});
    CHECK(d.x == 0.0); CHECK(d.y == 0.0); CHECK(d.w == 100.0); CHECK(d.h == 60.0);
    // inverseMeshed (+12 bit 14) makes it infinite.
    LayerFields meshed = layer;
    meshed.backdrop.flags |= BackdropRecord::kInverseMeshed;
    CHECK(GlassBackgroundDod(*glass, meshed, {0, 0, 100, 60}).w == std::numeric_limits<double>::max());

    // ROI: the largest term is the shadow reach, 50 + 200 + 12.5 * 5.6 = 320, then one more unit.
    Rect r = GlassBackgroundRoi(*glass, {0, 0, 100, 60});
    CHECK(r.x == -321.0); CHECK(r.y == -321.0); CHECK(r.w == 742.0); CHECK(r.h == 702.0);

    // The foreground: max(|-150|, |-15|) on each side, DOD and ROI alike.
    Rect fd = GlassForegroundDod(*fore, {0, 0, 100, 60});
    CHECK(fd.x == -150.0); CHECK(fd.w == 400.0); CHECK(fd.h == 360.0);

    // filter_source_roi: the shadow outset by 25 * 1.7 and moved by -(0, 10), floored and ceiled.
    const Bounds s = GlassBackgroundSourceRoi(*glass, {0, 0, 100, 60});
    CHECK(s.x == -43); CHECK(s.y == -53); CHECK(s.w == 186); CHECK(s.h == 146);
}

TEST_CASE("Render::Updater: a glass layer's subtree covers its backdrop's clip on the target") {
    Layer root, glass;
    Place(root, 0, 0, 200, 200);
    Place(glass, 20, 20, 100, 60);
    BackdropRecord record;
    record.flags = BackdropRecord::kEnabled;
    record.marginWidth = 16.0f;
    glass.SetBackdrop(record);
    glass.SetFilters({Filter::Make(Filter::kGlassBackground)});
    root.AddSublayer(&glass);
    LayerContext ctx;
    ctx.SetRoot(&root);
    ctx.Commit();
    Run(ctx, 1);
    const Bounds b = ctx.HandleOf(glass)->lastBounds;
    CHECK(b.x == 4); CHECK(b.y == 4); CHECK(b.w == 132); CHECK(b.h == 92);
}

namespace {

// root < below < glass < above, the glass a backdrop layer of the record given at (50, 50, 100, 60).
struct BackdropScene {
    Layer root, below, glass, above;
    LayerContext ctx;
    explicit BackdropScene(const BackdropRecord& record) {
        Place(root, 0, 0, 200, 200);
        Place(below, 10, 10, 20, 20);
        Place(glass, 50, 50, 100, 60);
        glass.SetBackgroundColor(0.1f, 0.1f, 0.1f, 0.5f);   // translucent: the layers beneath are not cut by it
        Place(above, 160, 160, 20, 20);
        glass.SetBackdrop(record);
        root.AddSublayer(&below);
        root.AddSublayer(&glass);
        root.AddSublayer(&above);
        ctx.SetRoot(&root);
        ctx.Commit();
    }
    // One update at time t; the damage it leaves, the record of the glass copied out.
    Region Frame(std::uint32_t seed, double t, BackdropEntry* entry = nullptr) {
        ctx.Commit();
        Update u({0, 0, 200, 200}, seed);
        u.SetTime(t);
        u.AddContext(ctx);
        u.AddedAllContexts();
        if (entry != nullptr) {
            REQUIRE(u.Backdrops().size() == 1);
            *entry = u.Backdrops()[0];
        }
        Region d;
        d.Unite(u.Damage());
        return d;
    }
};

BackdropRecord Enabled() {
    BackdropRecord r;
    r.flags = BackdropRecord::kEnabled;
    return r;
}

} // namespace

TEST_CASE("Render::Updater: a backdrop layer and every ancestor are prepared on an update that commits nothing") {
    BackdropScene s(Enabled());
    s.Frame(1, 0.0);
    Handle& h = *s.ctx.HandleOf(s.glass);
    CHECK((h.flags[0] & 0x400000000004ull) == 0x400000000004ull);
    CHECK((s.ctx.HandleOf(s.root)->flags[0] & 0x20) != 0);
    REQUIRE(static_cast<bool>(h.node->backdrop));
    CHECK(h.node->backdrop->stamp == 1);
    // Nothing committed: the record is made again and stamped by the second update's seed.
    BackdropEntry e;
    const Region d = s.Frame(2, 1.0, &e);
    CHECK(h.node->backdrop->stamp == 2);
    CHECK(e.node == h.node);
    CHECK(h.node->backdrop->rect.x == 50); CHECK(h.node->backdrop->rect.w == 100);
    CHECK(d.Empty());
}

TEST_CASE("Render::Update: a layer beneath a backdrop that moves invalidates the backdrop over its new bounds; one above does not") {
    BackdropScene s(Enabled());
    s.Frame(1, 0.0);
    s.Frame(2, 0.0);
    // below moves under the glass: its new bounds met with the backdrop's rectangle. The group's invalid shape is what a
    // capture consumes; emptied here as a capture would.
    s.ctx.HandleOf(s.glass)->node->backdrop->invalid = Region();
    s.below.SetPosition(60 + 10, 55 + 10);
    BackdropEntry e;
    s.Frame(3, 0.0, &e);
    CHECK(e.invalid.x == 60); CHECK(e.invalid.y == 55); CHECK(e.invalid.w == 20); CHECK(e.invalid.h == 20);
    CHECK(s.ctx.HandleOf(s.glass)->node->backdrop->invalid.GetBounds().w == 20);
    // above moves over the glass: no invalidation of the record.
    s.above.SetPosition(100 + 10, 60 + 10);
    s.Frame(4, 0.0, &e);
    CHECK(e.invalid.w == 0);
}

TEST_CASE("Render::Update: a layer beneath a backdrop that leaves invalidates the backdrop where it was") {
    BackdropScene s(Enabled());
    s.below.SetPosition(60 + 10, 55 + 10);
    s.Frame(1, 0.0);
    s.Frame(2, 0.0);
    BackdropEntry e;
    SUBCASE("moved away") { s.below.SetPosition(10 + 10, 10 + 10); }
    SUBCASE("removed") { s.below.RemoveFromSuperlayer(); }
    SUBCASE("hidden") { s.below.SetHidden(true); }
    const Region d = s.Frame(3, 0.0, &e);
    CHECK(e.invalid.x == 60); CHECK(e.invalid.y == 55); CHECK(e.invalid.w == 20); CHECK(e.invalid.h == 20);
    CHECK(d.Contains({60, 55, 20, 20}));
}

TEST_CASE("Render::Update: the backdrop's invalid rectangle, grown for a scale below 1, joins the damage") {
    BackdropRecord r = Enabled();
    r.scale = 0.25f;
    BackdropScene s(r);
    s.Frame(1, 0.0);
    s.Frame(2, 0.0);
    s.below.SetPosition(60 + 10, 55 + 10);
    BackdropEntry e;
    const Region d = s.Frame(3, 0.0, &e);
    // ceil(0.5 / 0.25) = 2 more on each side, inside the backdrop's rectangle.
    CHECK(e.invalid.x == 58); CHECK(e.invalid.y == 53); CHECK(e.invalid.w == 24); CHECK(e.invalid.h == 24);
    CHECK(d.Contains({58, 53, 24, 24}));
}

TEST_CASE("Render::Update: the stamp under updateRate, and the invalidation it missed") {
    BackdropRecord r = Enabled();
    r.updateRate = 0.1f;
    BackdropScene s(r);
    s.Frame(1, 0.5);
    BackdropState& st = *s.ctx.HandleOf(s.glass)->node->backdrop;
    CHECK(st.stamp == 1);
    st.lastCapture = 0.5;
    // Inside the interval (0.1 - 0.0005): not stamped; an invalidation is missed.
    s.below.SetPosition(60 + 10, 55 + 10);
    s.Frame(2, 0.55);
    CHECK(st.stamp == 1);
    CHECK(st.missed);
    // Past it: stamped, and the whole backdrop rectangle joins the damage.
    const Region d = s.Frame(3, 0.7);
    CHECK(st.stamp == 3);
    CHECK(d.Contains({50, 50, 100, 60}));
}

TEST_CASE("Render::Backdrop: the capture region, rounded inwards and met with the clip") {
    using Glassier::Material::Filter::Rect;
    // A glass at (48, 40, 160, 80) with a 16-point margin: (32, 24, 192, 112) inside a 256 x 160 update.
    Bounds r = CaptureRegion(Rect {32, 24, 192, 112}, {0, 0, 256, 160});
    CHECK(r.x == 32); CHECK(r.y == 24); CHECK(r.w == 192); CHECK(r.h == 112);
    // Fractional edges round inwards.
    r = CaptureRegion(Rect {32.5, 24.25, 191.0, 111.5}, {0, 0, 256, 160});
    CHECK(r.x == 33); CHECK(r.y == 25); CHECK(r.w == 190); CHECK(r.h == 110);
    // Clipped to the update's bounds.
    r = CaptureRegion(Rect {-10, -10, 100, 100}, {0, 0, 256, 160});
    CHECK(r.x == 0); CHECK(r.y == 0); CHECK(r.w == 90); CHECK(r.h == 90);
    // A side under 2 keeps the pixel its origin falls in.
    r = CaptureRegion(Rect {10.5, 10.5, 1.0, 50.0}, {0, 0, 256, 160});
    CHECK(r.x == 10); CHECK(r.w == 1);
    // Wholly outside: none.
    r = CaptureRegion(Rect {300, 300, 10, 10}, {0, 0, 256, 160});
    CHECK(r.w == 0);
}

TEST_CASE("Render::Backdrop: the four cases of a capture") {
    BackdropState state;
    state.stamp = 7;
    BackdropBuffer buffer;
    const Bounds region {32, 24, 192, 112};
    // No surface: whole.
    CHECK(CaptureCaseOf(buffer, state, region, 7) == CaptureCase::Whole);
    // Not stamped in this update: kept.
    CHECK(CaptureCaseOf(buffer, state, region, 8) == CaptureCase::Kept);
    Surface kept;
    kept.bounds = region;
    buffer.capture = &kept;
    // The same surface, nothing invalid: nothing to copy.
    CHECK(CaptureCaseOf(buffer, state, region, 7) == CaptureCase::Nothing);
    // An invalid shape inside the region: partial.
    state.invalid = Region(Bounds {60, 50, 20, 20});
    CHECK(CaptureCaseOf(buffer, state, region, 7) == CaptureCase::Partial);
    // The invalid shape outside the region: nothing.
    state.invalid = Region(Bounds {0, 0, 10, 10});
    CHECK(CaptureCaseOf(buffer, state, region, 7) == CaptureCase::Nothing);
    // The glass moved: whole.
    CHECK(CaptureCaseOf(buffer, state, {40, 24, 192, 112}, 7) == CaptureCase::Whole);
    // Captured already in this update: kept.
    buffer.seed = 7;
    CHECK(CaptureCaseOf(buffer, state, region, 7) == CaptureCase::Kept);
    buffer.capture = nullptr;
}
