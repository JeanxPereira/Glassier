#include <Glassier/Components/PosterLuminance.h>

#include <doctest/doctest.h>

using namespace Glassier;
using namespace Glassier::Components;

TEST_CASE("the histogram's median falls inside its bin, linearly") {
    std::array<std::uint32_t, 256> bins{};
    bins[10] = 4;
    // Half of four is two: halfway through bin 10.
    CHECK(HistogramPercentile(bins, 0.5) == doctest::Approx(10.5 / 256.0));
    bins[200] = 4;
    // Half of eight is four: the whole of bin 10.
    CHECK(HistogramPercentile(bins, 0.5) == doctest::Approx(11.0 / 256.0));
}

TEST_CASE("the luminance under the clock is the region's alone, cut to the picture") {
    LumaPlane plane{4, 2, {0, 0, 255, 255, 0, 0, 255, 255}};
    CHECK(*MedianLuminance(plane, {2.0, 0.0, 4.0, 2.0}) == doctest::Approx(255.5 / 256.0));
    CHECK(*MedianLuminance(plane, {0.0, 0.0, 2.0, 2.0}) == doctest::Approx(0.5 / 256.0));
    CHECK_FALSE(MedianLuminance(plane, {5.0, 0.0, 2.0, 2.0}).has_value());
}
