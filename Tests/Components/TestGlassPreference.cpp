// The Liquid Glass clear / tinted preference (NSGlassTintAmount, 26B131) as a Runtime environment key: its default, how
// DesignLibrary resolves _Glass.Diffusion, the increased flag, and DiffusionBlur's fraction against the judged runs.

#include <Glassier/Components/GlassPreference.h>
#include <Glassier/Runtime/View.h>

#include <doctest/doctest.h>

#include <bit>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include "../AppleResources.h"
#include "../Unverified.h"

using namespace Glassier;
using namespace Glassier::Components;

TEST_CASE("GlassPreference: DesignLibrary's ResolvedDiffusion and the increased flag") {
    const ResolvedDiffusion increased = ResolveGlassDiffusion(GlassDiffusion::Increased());
    CHECK(increased.amount == 1.0f);
    CHECK(increased.isCase);
    CHECK(GlassDiffusionRaisesIncreasedFlag(increased));

    const ResolvedDiffusion automatic = ResolveGlassDiffusion(GlassDiffusion::Automatic());
    CHECK(automatic.amount == 0.0f);
    CHECK(automatic.isCase);
    CHECK_FALSE(GlassDiffusionRaisesIncreasedFlag(automatic));

    const ResolvedDiffusion amount = ResolveGlassDiffusion(GlassDiffusion::Amount(0.7f));
    CHECK(amount.amount == 0.7f);
    CHECK_FALSE(amount.isCase);
    CHECK_FALSE(GlassDiffusionRaisesIncreasedFlag(amount));
    CHECK(IncreasedDiffusionFlag == 0x1000000u);
}

TEST_CASE("GlassPreference: DiffusionBlur's fraction between its two blurs, as judged with (1, 9)") {
    const auto blur = [](ResolvedDiffusion d) { return 1.0 + (9.0 - 1.0) * DiffusionBlurFraction(d); };
    CHECK(blur(ResolveGlassDiffusion(GlassDiffusion::Amount(0.0f))) == 1.0);
    CHECK(blur(ResolveGlassDiffusion(GlassDiffusion::Amount(0.25f))) == 5.0);
    CHECK(blur(ResolveGlassDiffusion(GlassDiffusion::Amount(0.5f))) == 9.0);
    CHECK(blur(ResolveGlassDiffusion(GlassDiffusion::Amount(0.75f))) == 9.0);
    CHECK(blur(ResolveGlassDiffusion(GlassDiffusion::Increased())) == 9.0);
}

TEST_CASE("GlassPreference: the amount steps' neutral point") {
    CHECK(GlassDiffusionIsNeutral(ResolveGlassDiffusion(GlassDiffusion::Amount(0.5f))));
    CHECK(GlassDiffusionIsNeutral(ResolveGlassDiffusion(GlassDiffusion::Amount(0.5003f))));
    CHECK_FALSE(GlassDiffusionIsNeutral(ResolveGlassDiffusion(GlassDiffusion::Amount(0.75f))));
    CHECK(GlassDiffusionIsNeutral(ResolveGlassDiffusion(GlassDiffusion::Increased())));
}

namespace {

GlassDiffusion g_seen;

struct DiffusionReader {
    Runtime::Element body() {
        g_seen = Runtime::Env<GlassDiffusionKey>();
        return Runtime::Leaf({"Probe", [](const Runtime::ProposedSize&) { return Size{1.0, 1.0}; }, {}, nullptr});
    }
};

} // namespace

namespace {

float FloatOf(const std::string& hex) {
    return std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(hex, nullptr, 16)));
}

ResolvedDiffusion ResolvedOf(const std::string& amount, int tag) {
    if (tag == 0) return ResolveGlassDiffusion(GlassDiffusion::Amount(FloatOf(amount)));
    return ResolveGlassDiffusion(FloatOf(amount) != 0.0f ? GlassDiffusion::Increased() : GlassDiffusion::Automatic());
}

} // namespace

TEST_CASE("GlassPreference: DiffusionBlur and the amount steps' neutral point against the judged cases") {
    for (const char* name : {"DesignLibrary/GlassPreference/DiffusionBlur.txt", "DesignLibrary/GlassPreference/Neutral.txt"}) {
        const auto path = AppleResource(name);
        if (path.empty()) {
            Unverified() << "NOT VERIFIED: GlassierReferences/" << name << " is absent\n";
            continue;
        }
        const bool blur = std::string(name).find("DiffusionBlur") != std::string::npos;
        std::ifstream in(path);
        std::string line;
        int cases = 0;
        while (std::getline(in, line)) {
            if (line.empty() || line[0] == '#') continue;
            std::istringstream row(line);
            std::string amount, result;
            int tag = 0;
            row >> amount >> tag >> result;
            const ResolvedDiffusion diffusion = ResolvedOf(amount, tag);
            if (blur) {
                // The step's lerp in f32 between its blurs 1 and 9.
                const float k = static_cast<float>(DiffusionBlurFraction(diffusion));
                const float ours = 1.0f + (9.0f - 1.0f) * k;
                CHECK_MESSAGE(std::bit_cast<std::uint32_t>(ours) == std::bit_cast<std::uint32_t>(FloatOf(result)), line);
            } else {
                CHECK_MESSAGE(GlassDiffusionIsNeutral(diffusion) == (result == "1"), line);
            }
            ++cases;
        }
        CHECK(cases > 0);
    }
}
