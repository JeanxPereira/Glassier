// A variableBlur on a backdrop layer (VariableBlurFilter, texture function 41): the radius a pixel takes is the filter's times the
// alpha of the sublayer inputSourceSublayerName names, the pyramid is transparent past the capture and the result is divided by its
// alpha under inputNormalizeEdges.
#include "../WholeGlassHarness.h"

#include <cmath>

using namespace Glassier;
using namespace Glassier::Render;
using namespace WholeGlassHarness;

namespace {

// White left of the middle, black right of it, under a backdrop layer whose mask is opaque above half the height. The mask is read
// clamped past its surface, so a layer of that size holds the bar.
struct Scene {
    Layer root, black, blur, mask, bar, foot;
    LayerContext layers;
    explicit Scene(double radius, double soft = 0.0) {
        Place(root, 0, 0, kWidth, kHeight);
        root.SetBackgroundColor(1.0f, 1.0f, 1.0f, 1.0f);
        Place(black, kWidth / 2, 0, kWidth - kWidth / 2, kHeight);
        black.SetBackgroundColor(0.0f, 0.0f, 0.0f, 1.0f);
        root.AddSublayer(&black);
        Place(blur, 10, 10, kWidth - 20, kHeight - 20);
        BackdropRecord record;
        record.flags = BackdropRecord::kEnabled;
        blur.SetBackdrop(record);
        Place(mask, 10, 10, kWidth - 20, kHeight - 20);
        Place(bar, 10, 10, kWidth - 20, kHeight / 2 - 10);
        Place(foot, 10, kHeight - 11, kWidth - 20, 1);
        foot.SetBackgroundColor(0.0f, 0.0f, 0.0f, 0.004f);
        bar.SetBackgroundColor(0.0f, 0.0f, 0.0f, 1.0f);
        mask.AddSublayer(&bar);
        mask.AddSublayer(&foot);
        mask.SetName("mask");
        if (soft > 0.0) {
            auto gaussian = Filter::Make(Filter::kGaussianBlur);
            gaussian->values.set_numbers("inputRadius", {soft});
            mask.SetFilters({gaussian});
        }
        blur.AddSublayer(&mask);
        auto filter = Filter::Make(Filter::kVariableBlur);
        filter->values.set_numbers("inputNormalizeEdges", {1.0});
        filter->values.set_numbers("inputRadius", {radius});
        filter->SetSourceSublayerName("mask");
        blur.SetFilters({filter});
        root.AddSublayer(&blur);
        layers.SetRoot(&root);
    }
};

float At(const std::vector<float>& image, int x, int y) { return image[(static_cast<std::size_t>(y) * kWidth + x) * 4]; }

// The second moment of the edge's derivative along a row: the blur's variance.
double Spread(const std::vector<float>& image, int y) {
    double sum = 0.0, second = 0.0;
    for (int x = kWidth / 2 - 60; x < kWidth / 2 + 60; ++x) {
        const double step = At(image, x - 1, y) - At(image, x, y), at = x - kWidth / 2;
        sum += step, second += step * at * at;
    }
    return second / sum;
}

} // namespace

TEST_CASE("Render::VariableBlur: blurred where the mask is, untouched where it is not, flat colours and the layer's edges kept") {
    Rig rig;
    if (!rig.Open()) return;
    Scene s(4.0);
    const std::vector<float> image = rig.Draw(s.layers);
    const int high = kHeight / 4, low = kHeight * 3 / 4, middle = kWidth / 2;
    // Under the mask: an edge that falls without a rebound, half at the middle.
    CHECK(At(image, middle - 1, high) < 0.8f);
    CHECK(At(image, middle, high) > 0.2f);
    for (int x = 12; x < kWidth - 12; ++x) CHECK(At(image, x, high) <= At(image, x - 1, high) + 1.0f / 255.0f);
    // Without it: the edge as it was.
    CHECK(At(image, middle - 1, low) == 1.0f);
    CHECK(At(image, middle, low) == 0.0f);
    // Outside the layer nothing is drawn.
    for (const int x : {0, 5, 9, kWidth - 10, kWidth - 1}) CHECK(At(image, x, high) == (x < middle ? 1.0f : 0.0f));
    for (const int y : {0, 5, 9, kHeight - 10, kHeight - 1}) CHECK(At(image, 60, y) == 1.0f);
    // White stays white to the layer's corner, and alpha 1 over all of it.
    CHECK(At(image, 10, 10) == 1.0f);
    CHECK(At(image, 11, 30) == 1.0f);
    for (int x = 0; x < kWidth; ++x) CHECK(image[(static_cast<std::size_t>(high) * kWidth + x) * 4 + 3] == 1.0f);
}

TEST_CASE("Render::VariableBlur: a larger radius spreads more, and a soft mask goes from one to the other") {
    Rig rig;
    if (!rig.Open()) return;
    const int high = kHeight / 4;
    Scene small(2.0), large(8.0);
    const double two = Spread(rig.Draw(small.layers), high), eight = Spread(rig.Draw(large.layers), high);
    CHECK(two > 1.0);
    CHECK(eight > 4.0 * two);
    Scene soft(6.0, 8.0);
    const std::vector<float> image = rig.Draw(soft.layers);
    double last = Spread(image, kHeight / 2 - 24);
    for (int y = kHeight / 2 - 16; y <= kHeight / 2 + 24; y += 8) {
        const double now = Spread(image, y);
        CHECK(now <= last + 0.05);
        last = now;
    }
    CHECK(last < 0.5);
}

TEST_CASE("Render::VariableBlur: a layer that ends between two pixels leaves no row the capture does not hold") {
    Rig rig;
    if (!rig.Open()) return;
    Scene s(1.5);
    Place(s.blur, 10.5, 10.25, kWidth - 20.75, kHeight - 20.5);
    const std::vector<float> image = rig.Draw(s.layers);
    for (int y = 0; y < kHeight; ++y) CHECK(At(image, 20, y) == 1.0f);
    for (int x = 0; x < kWidth / 2 - 8; ++x) CHECK(At(image, x, kHeight * 3 / 4) == 1.0f);
}
