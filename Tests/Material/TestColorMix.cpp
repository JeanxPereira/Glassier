// SwiftUICore's ResolvedGradient.ColorSpace.mix (26B131), the arithmetic of Color.MixProvider, against the results Apple's
// function gave under `re judge SwiftUICore 0x190848714` (Glassier-Evidence Notes\SwiftUICore\ColorMix26B131.md,
// "Judged"): space 0 device, 1 linear, 2 perceptual; a colour mixed from clear keeps its RGB at opacity t.
#include <Glassier/Material/GlassMix.h>

#include <doctest/doctest.h>

#include <cmath>

using namespace Glassier::Material::Recipe;

namespace {

struct MixCase {
    std::uint8_t Space;
    ResolvedColor A, B;
    float T;
    ResolvedColor Result;
};

// The judged table, the results as the note prints them (seven significant digits).
const MixCase kCases[] = {
    {0, {0, 0, 0, 0}, {0, 0.2158605f, 1, 1}, 0.25f, {0, 0.2158605f, 1, 0.25f}},
    {1, {0, 0, 0, 0}, {0, 0.2158605f, 1, 1}, 0.25f, {0, 0.2158605f, 1, 0.25f}},
    {0, {0, 0, 0, 0}, {0, 0.2158605f, 1, 1}, 0.5f, {0, 0.2158605f, 1, 0.5f}},
    {1, {0, 0, 0, 0}, {0, 0.2158605f, 1, 1}, 0.5f, {0, 0.2158605f, 1, 0.5f}},
    {2, {0, 0, 0, 0}, {0, 0.2158605f, 1, 1}, 0.25f, {1.04e-07f, 0.2158604f, 1, 0.25f}},
    {2, {0, 0, 0, 0}, {0, 0.2158605f, 1, 1}, 0.5f, {1.04e-07f, 0.2158604f, 1, 0.5f}},
    {0, {0.2f, 0.4f, 0.8f, 1}, {1, 0.5f, 0, 1}, 0.5f, {0.5105522f, 0.4483745f, 0.1732237f, 1}},
    {1, {0.2f, 0.4f, 0.8f, 1}, {1, 0.5f, 0, 1}, 0.5f, {0.6f, 0.45f, 0.4f, 1}},
    {2, {0.2f, 0.4f, 0.8f, 1}, {1, 0.5f, 0, 1}, 0.5f, {0.5250349f, 0.4760114f, 0.3453296f, 1}},
    {0, {0.2f, 0.4f, 0.8f, 1}, {1, 0.5f, 0, 0.5f}, 0.3f, {0.2906896f, 0.4167058f, 0.5169167f, 0.85f}},
    {1, {0.2f, 0.4f, 0.8f, 1}, {1, 0.5f, 0, 0.5f}, 0.3f, {0.3411765f, 0.4176471f, 0.6588235f, 0.85f}},
    {2, {0.2f, 0.4f, 0.8f, 1}, {1, 0.5f, 0, 0.5f}, 0.3f, {0.2985164f, 0.4327164f, 0.6258085f, 0.85f}},
};

// Seven significant digits, as printed: half a unit of the seventh digit, and 1e-9 near zero.
bool Near(float ours, float apple) {
    return std::fabs(ours - apple) <= std::fmax(std::fabs(apple) * 6e-7f, 1e-9f);
}

} // namespace

TEST_CASE("ColorSpaceMix: Apple's judged mixes, devices 0, 1 and 2") {
    for (const MixCase& c : kCases) {
        const ResolvedColor mixed = ColorSpaceMix(c.Space, c.A, c.B, c.T);
        CAPTURE(int(c.Space));
        CAPTURE(c.T);
        CHECK(Near(mixed.Red, c.Result.Red));
        CHECK(Near(mixed.Green, c.Result.Green));
        CHECK(Near(mixed.Blue, c.Result.Blue));
        CHECK(Near(mixed.Opacity, c.Result.Opacity));
    }
}

// The materialize's tint (Color.MixProvider(clear, tint, 2, p), GlassMix): the tint at opacity p times its own.
TEST_CASE("MaterializeTint: the tint mixed from clear in the perceptual space") {
    const ResolvedColor tint{0.0f, 0.2158605f, 1.0f, 1.0f};
    const ResolvedColor at = MaterializeTint(tint, 0.25f);
    CHECK(at.Opacity == doctest::Approx(0.25f));
    CHECK(at.Green == doctest::Approx(0.2158605f).epsilon(1e-6));
    const ResolvedColor start = MaterializeTint(tint, 0.0f);
    CHECK(start.Opacity == 0.0f);
}
