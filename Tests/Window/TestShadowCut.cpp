// The shadow window's image has its pixels under the opaque body cut out (Window::CutBodyOutOfShadow), so a body window that lags
// does not leave a veil of shadow-image pixels where the body should be.

#include <Glassier/Material/ContinuousCorner.h>
#include <Glassier/Window/Presenter.h>
#include <Glassier/Window/Frame.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include <doctest/doctest.h>

using namespace Glassier;

TEST_CASE("CutBodyOutOfShadow clears exactly the pixels under the opaque body") {
    for (const Appearance appearance : {Appearance::Light, Appearance::Dark}) {
        std::string error;
        constexpr int kWidth = 480, kHeight = 300;
        Window::FrameLayers layers;
        REQUIRE_MESSAGE(Window::PaintFrameShadow({kWidth, kHeight, 1.0, appearance, ActiveState::Inactive}, layers, &error), error);
        Image cut = layers.shadow;
        Window::CutBodyOutOfShadow(cut, kWidth, kHeight, 1.0, layers.marginPx);
        const int left = static_cast<int>(layers.marginPx.left), top = static_cast<int>(layers.marginPx.top);
        std::vector<float> body(kWidth);
        int cleared = 0, kept = 0, edge = 0;
        bool exact = true;
        for (int y = 0; y < cut.height; ++y) {
            const int by = y - top;
            const bool row = by >= 0 && by < kHeight;
            if (row) Material::BodyMaskRow(kWidth, kHeight, 1.0, by, body.data());
            for (int x = 0; x < cut.width; ++x) {
                const int bx = x - left;
                const float covered = row && bx >= 0 && bx < kWidth ? body[static_cast<std::size_t>(bx)] : 0.0f;
                const float* c = cut.Pixel(x, y);
                const float* o = layers.shadow.Pixel(x, y);
                if (covered == 1.0f) {
                    ++cleared;
                    exact = exact && c[0] == 0.0f && c[1] == 0.0f && c[2] == 0.0f && c[3] == 0.0f;
                } else {
                    ++kept;
                    if (covered > 0.0f) ++edge;
                    exact = exact && c[0] == o[0] && c[1] == o[1] && c[2] == o[2] && c[3] == o[3];
                }
            }
        }
        CHECK(exact);
        CHECK(cleared > 140000); // the interior of a 480 x 300 body
        CHECK(edge > 0);         // the anti-aliased rim of the corners keeps its shadow pixels
        CHECK(kept > 0);
    }
}
