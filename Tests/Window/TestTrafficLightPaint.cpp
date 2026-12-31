#include <Glassier/Window/Metrics.h>
#include <Glassier/Window/TrafficLights.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>

using namespace Glassier;
using namespace Glassier::Window;

namespace {

Image Opaque(int size, float r, float g, float b) {
    Image image = Image::Make(size, size);
    for (int i = 0; i < size * size; ++i) {
        image.rgba[4 * i] = r;
        image.rgba[4 * i + 1] = g;
        image.rgba[4 * i + 2] = b;
        image.rgba[4 * i + 3] = 1.0f;
    }
    return image;
}

// White bodies, an inactive body of 0.5 gray, fully opaque glyphs: the pixel at a button's centre
// then shows only the glyph style's arithmetic.
TrafficLightAssets Synthetic(double scale) {
    const int body = static_cast<int>(22 * scale);
    const int glyph = static_cast<int>(14 * scale);
    TrafficLightAssets assets;
    for (Image& image : assets.active) {
        image = Opaque(body, 1.0f, 1.0f, 1.0f);
    }
    assets.inactive = Opaque(body, 0.5f, 0.5f, 0.5f);
    for (Image& image : assets.glyphs) {
        image = Opaque(glyph, 0.0f, 0.0f, 0.0f);
    }
    return assets;
}

TrafficLightVisual Button(int state, double glyph = 1.0, double press = 0.0) {
    TrafficLightVisual visual;
    visual.interactionState = state;
    visual.glyphOpacity = glyph;
    visual.pressOpacity = press;
    return visual;
}

const float* Centre(const Image& image) { return image.Pixel(image.width / 2, image.height / 2); }

constexpr double Scales[] = {1.0, 2.0};

} // namespace

TEST_CASE("the glyph is hidden at idle and disabled for ordinary buttons, shown at hover and press, and the edited dot always") {
    for (int index = 0; index < 3; ++index)
        for (int state = 0; state < 4; ++state) {
            CHECK(TrafficLightGlyphHidden(index, false, state) == (state < 2));
            CHECK(TrafficLightGlyphHidden(index, true, state) == (index != 0 && state < 2));
        }
}

TEST_CASE("the glyph is drawn by its opacity alone: 0 leaves the body, a fraction is in between, even below state 2") {
    const TrafficLightAssets assets = Synthetic(1.0);
    const Image none = PaintTrafficLightButton(assets, {}, Button(0, 0.0), 0, 1.0);
    const Image half = PaintTrafficLightButton(assets, {}, Button(0, 0.5), 0, 1.0); // fading out: the state is already idle
    const Image full = PaintTrafficLightButton(assets, {}, Button(0, 1.0), 0, 1.0);
    CHECK(none.rgba == assets.active[0].rgba);
    CHECK(Centre(none)[0] > Centre(half)[0]);
    CHECK(Centre(half)[0] > Centre(full)[0]);
}

TEST_CASE("the inactive rule picks the body: disabled, or idle in an inactive window") {
    CHECK(TrafficLightInactive(1, ActiveState::Active));
    CHECK(TrafficLightInactive(0, ActiveState::Inactive));
    CHECK_FALSE(TrafficLightInactive(0, ActiveState::Active));
    CHECK_FALSE(TrafficLightInactive(2, ActiveState::Inactive));
    CHECK_FALSE(TrafficLightInactive(3, ActiveState::Inactive));
    const TrafficLightAssets assets = Synthetic(1.0);
    TrafficLightWindowState window;
    window.active = ActiveState::Inactive;
    CHECK(PaintTrafficLightButton(assets, window, Button(0, 0.0), 0, 1.0).rgba == assets.inactive.rgba);
    CHECK(PaintTrafficLightButton(assets, window, Button(2, 0.0), 0, 1.0).rgba == assets.active[0].rgba);
}

TEST_CASE("the glyph follows the zoom variant and the edited flag") {
    // One glyph alone is opaque: a button darkens when that glyph is the one it draws.
    const auto drawn = [](bool edited, ZoomVariant zoom, int index) {
        TrafficLightWindowState window;
        window.edited = edited;
        window.zoom = zoom;
        int found = -1;
        for (std::size_t i = 0; i < GlyphCount; ++i) {
            TrafficLightAssets assets = Synthetic(1.0);
            for (std::size_t other = 0; other < GlyphCount; ++other)
                if (other != i) assets.glyphs[other] = Image::Make(14, 14);
            if (Centre(PaintTrafficLightButton(assets, window, Button(2), index, 1.0))[0] == 1.0f) continue;
            CHECK(found == -1);
            found = static_cast<int>(i);
        }
        return static_cast<Glyph>(found);
    };
    CHECK(drawn(false, ZoomVariant::Expand, 0) == Glyph::Close);
    CHECK(drawn(true, ZoomVariant::Expand, 0) == Glyph::CloseUnsaved);
    CHECK(drawn(true, ZoomVariant::Expand, 1) == Glyph::Minimize);
    CHECK(drawn(false, ZoomVariant::Expand, 2) == Glyph::Zoom);
    CHECK(drawn(false, ZoomVariant::FullScreenEnter, 2) == Glyph::FullScreenEnter);
    CHECK(drawn(false, ZoomVariant::FullScreenExit, 2) == Glyph::FullScreenExit);
}

TEST_CASE("the press capsule lifts the 14 pt frame and touches nothing outside it") {
    for (double scale : Scales) {
        // Gray bodies so that the dodge has something to lift.
        TrafficLightAssets assets = Synthetic(scale);
        for (Image& image : assets.active) image = Opaque(static_cast<int>(22 * scale), 0.5f, 0.5f, 0.5f);
        const Image base = PaintTrafficLightButton(assets, {}, Button(3, 0.0, 0.0), 0, scale);
        const Image pressed = PaintTrafficLightButton(assets, {}, Button(3, 0.0, 1.0), 0, scale);
        const int first = static_cast<int>(4 * scale), last = static_cast<int>(18 * scale);   // the frame in the 22 pt bitmap
        for (int y = 0; y < pressed.height; ++y)
            for (int x = 0; x < pressed.width; ++x)
                if (x < first || x >= last || y < first || y >= last) CHECK(pressed.Pixel(x, y)[0] == base.Pixel(x, y)[0]);
        CHECK(Centre(pressed)[0] > Centre(base)[0]);
        // The capsule's corner pixel is not covered.
        CHECK(pressed.Pixel(first, first)[0] == base.Pixel(first, first)[0]);
    }
}
