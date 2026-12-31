#include "../WholeGlassHarness.h"

#include <Glassier/Components/FocusBorderLayers.h>

#include <cmath>
#include <cstdlib>

using namespace WholeGlassHarness;

namespace {

// A tile under its rim, and what lies under both reaching `reach` to the right.
struct Scene {
    Layer root, under, tile;
    Components::FocusBorderLayers rim;
    LayerContext layers;

    explicit Scene(double reach) {
        Place(root, 0, 0, kWidth, kHeight);
        root.SetBackgroundColor(0.3f, 0.5f, 0.8f, 1.0f);
        Reach(reach);
        Place(tile, 60, 40, 125, 75);
        tile.SetBackgroundColor(0.1f, 0.4f, 0.2f, 1.0f), tile.SetCornerRadius(15.0);
        rim.Show({60, 40, 125, 75}, 15.0, false, true);
        for (Layer* layer : {&under, &tile, &rim.Root()}) root.AddSublayer(layer);
        layers.SetRoot(&root);
    }
    void Reach(double reach) {
        Place(under, 10, 20, reach, 120);
        under.SetBackgroundColor(0.9f, 0.8f, 0.2f, 1.0f);
    }
};

} // namespace

TEST_CASE("FocusBorderLayers: under a change that ends inside the rim the frame is a full frame's") {
    Rig rig, whole;
    if (!rig.Open() || !whole.Open()) return;
    Scene s(60.0);
    rig.Draw(s.layers);
    for (int step = 1; step <= 40; ++step) {
        const double reach = 60.0 + step * 1.75;
        CAPTURE(reach);
        s.Reach(reach);
        const std::vector<float> partial = rig.Draw(s.layers);
        Scene fresh(reach);
        Rig full;
        REQUIRE(full.Open());
        const std::vector<float> expected = full.Draw(fresh.layers);
        int differ = 0, x0 = kWidth, x1 = -1;
        float worst = 0.0f;
        for (std::size_t i = 0; i < partial.size(); ++i)
            if (const float d = std::fabs(partial[i] - expected[i]); d > 1.5f / 255.0f) ++differ, worst = std::max(worst, d), x0 = std::min(x0, int(i / 4) % kWidth), x1 = std::max(x1, int(i / 4) % kWidth);
        if (differ != 0) MESSAGE("reach ", reach, " differ ", differ, " x ", x0, "..", x1, " worst ", worst * 255.0f);
        CHECK(differ == 0);
    }
}
