#include <Glassier/Window/HitTest.h>

#include <doctest/doctest.h>

using namespace Glassier;
using Window::Zone;

namespace {

void CheckRect(const Rect& actual, double x, double y, double width, double height) {
    CHECK(actual.x == x);
    CHECK(actual.y == y);
    CHECK(actual.width == width);
    CHECK(actual.height == height);
}

bool Overlap(const Rect& a, const Rect& b) {
    return a.x < b.x + b.width && b.x < a.x + a.width && a.y < b.y + b.height &&
           b.y < a.y + a.height;
}

} // namespace

TEST_CASE("ResizeRects of 480 x 300 are the eight rectangles of the note") {
    // AppKit\WindowBehavior.md "Resize zones", y-down, order right, top-right, top, top-left,
    // left, bottom-left, bottom, bottom-right.
    const std::array<Rect, 8> rects = Window::ResizeRects({480, 300});
    CheckRect(rects[0], 477, 16, 7, 268);
    CheckRect(rects[1], 464, -4, 20, 20);
    CheckRect(rects[2], 16, -4, 448, 7);
    CheckRect(rects[3], -4, -4, 20, 20);
    CheckRect(rects[4], -4, 16, 7, 268);
    CheckRect(rects[5], -4, 284, 20, 20);
    CheckRect(rects[6], 16, 297, 448, 7);
    CheckRect(rects[7], 464, 284, 20, 20);
}

TEST_CASE("ResizeRects of 161 x 161 do not overlap") {
    const std::array<Rect, 8> rects = Window::ResizeRects({161, 161});
    for (std::size_t i = 0; i < rects.size(); ++i) {
        CHECK(rects[i].width > 0);
        CHECK(rects[i].height > 0);
        for (std::size_t j = i + 1; j < rects.size(); ++j) {
            CHECK_FALSE(Overlap(rects[i], rects[j]));
        }
    }
    // Edge runs: 161 - 2 * 16 = 129.
    CheckRect(rects[2], 16, -4, 129, 7);
    CheckRect(rects[0], 158, 16, 7, 129);
}

TEST_CASE("HitTest resolves resize zones") {
    const Size body{480, 300};
    CHECK(Window::HitTest(body, {1, 150}, true) == Zone::Left);
    CHECK(Window::HitTest(body, {-3, 150}, true) == Zone::Left);
    CHECK(Window::HitTest(body, {-5, 150}, true) == Zone::Transparent);
    CHECK(Window::HitTest(body, {4, 150}, true) == Zone::Client);
    CHECK(Window::HitTest(body, {1, 1}, true) == Zone::TopLeft);
    CHECK(Window::HitTest(body, {2, 15}, true) == Zone::TopLeft);
    CHECK(Window::HitTest(body, {15, 2}, true) == Zone::TopLeft);
    CHECK(Window::HitTest(body, {478, 150}, true) == Zone::Right);
    CHECK(Window::HitTest(body, {240, 1}, true) == Zone::Top);
    CHECK(Window::HitTest(body, {240, 298}, true) == Zone::Bottom);
    CHECK(Window::HitTest(body, {470, 1}, true) == Zone::TopRight);
    CHECK(Window::HitTest(body, {1, 298}, true) == Zone::BottomLeft);
    CHECK(Window::HitTest(body, {470, 298}, true) == Zone::BottomRight);
}

TEST_CASE("HitTest resizes only between the outer and the inner round-rect paths") {
    // AppKit\WindowBehavior.md "Rounded resize paths": outer = the body outset by 4.0, radius
    // 16 - 6 = 10; inner = the body inset by 4.0, radius 16 + 6 = 22; resize only inside the outer
    // and outside the inner, then the rectangles decide the direction.
    const Size body{480, 300};
    // Outer corner arcs, centres (6, 6) and (474, 294): the corners' outer tips do not resize.
    CHECK(Window::HitTest(body, {-3, -3}, true) == Zone::Transparent);
    CHECK(Window::HitTest(body, {483, 303}, true) == Zone::Transparent);
    CHECK(Window::HitTest(body, {-1, -1}, true) == Zone::TopLeft);
    // Inner corner arcs, centres (26, 274) and (454, 274): deep in the corner squares is content.
    CHECK(Window::HitTest(body, {14, 286}, true) == Zone::Client);
    CHECK(Window::HitTest(body, {466, 286}, true) == Zone::Client);
    CHECK(Window::HitTest(body, {10, 290}, true) == Zone::BottomLeft);
    CHECK(Window::HitTest(body, {470, 290}, true) == Zone::BottomRight);
    // Top-right deep inside the corner square is the title bar.
    CHECK(Window::HitTest(body, {466, 14}, true) == Zone::Caption);
}

TEST_CASE("HitTest blocks resize inside the traffic-light group frame") {
    // Group frame x 9 to 69, y 9 to 23 (union of the three 14 x 14 frames).
    const Size body{480, 300};
    CHECK(Window::HitTest(body, {12, 12}, true) == Zone::Client);
    CHECK(Window::HitTest(body, {15, 15}, true) == Zone::Client);
    CHECK(Window::HitTest(body, {20, 10}, true) == Zone::Client);
}

TEST_CASE("HitTest resolves caption and client") {
    const Size body{480, 300};
    CHECK(Window::HitTest(body, {100, 10}, true) == Zone::Caption);
    CHECK(Window::HitTest(body, {100, 100}, true) == Zone::Client);
}

TEST_CASE("A non-resizable window has no resize zones") {
    const Size body{480, 300};
    CHECK(Window::HitTest(body, {1, 150}, false) == Zone::Client);
    CHECK(Window::HitTest(body, {478, 150}, false) == Zone::Client);
    CHECK(Window::HitTest(body, {240, 298}, false) == Zone::Client);
    CHECK(Window::HitTest(body, {240, 1}, false) == Zone::Caption);
    CHECK(Window::HitTest(body, {1, 1}, false) == Zone::Caption);
    CHECK(Window::HitTest(body, {-3, 150}, false) == Zone::Transparent);
}

TEST_CASE("A control under the title bar takes the pointer, the window's resize edge before it") {
    const Size body{480, 300};
    CHECK(Window::HitTest(body, {200, 14}, true) == Zone::Caption);
    CHECK(Window::HitTest(body, {200, 14}, true, {}, true) == Zone::Client);
    CHECK(Window::HitTest(body, {200, 1}, true, {}, true) == Zone::Top);
    CHECK(Window::HitTest(body, {200, 1}, false, {}, true) == Zone::Client);
    CHECK(Window::HitTest(body, {200, -8}, true, {}, true) == Zone::Transparent);
}
