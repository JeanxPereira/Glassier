// What an icon's SVG drawing is read to: arcs, shorthand curves, a gradient's place, dashes and mitres, each by the area or the
// reach of the outline that is filled.
#include "Icon/VectorArt.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <numbers>
#include <string>

using namespace Glassier;

namespace {

std::unique_ptr<Icon::VectorArt> Read(const std::string& body) {
    std::string error;
    auto art = Icon::ReadSvg("<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 100 100\">" + body + "</svg>", false, &error);
    INFO(error);
    REQUIRE(art != nullptr);
    REQUIRE(art->nodes.size() == 1);
    return art;
}

double Area(const std::vector<std::array<float, 4>>& lines) {
    double area = 0;
    for (const auto& l : lines) area += (l[0] + l[2]) * (l[3] - l[1]) / 2.0;
    return std::abs(area);
}

double Right(const std::vector<std::array<float, 4>>& lines) {
    double right = -1e9;
    for (const auto& l : lines) right = std::max({right, static_cast<double>(l[0]), static_cast<double>(l[2])});
    return right;
}

double Filled(const std::string& path) {
    const auto art = Read("<path d=\"" + path + "\"/>");
    return Area(Icon::FilledOutline(art->nodes[0].path, art->nodes[0].place));
}

double Stroked(const std::string& body) {
    const auto art = Read(body);
    return Area(Icon::StrokedOutline(art->nodes[0].path, art->nodes[0].stroke, art->nodes[0].place));
}

} // namespace

TEST_CASE("VectorArt: arcs and quadratic curves fill what they enclose") {
    CHECK(Filled("M30 50A20 20 0 1 1 70 50A20 20 0 1 1 30 50Z") == doctest::Approx(400 * std::numbers::pi).epsilon(0.002));
    CHECK(Filled("M30 50a20,20 0 0170 50z") > 0);                   // flags written without a space
    CHECK(Filled("M10 50Q50 0 90 50Z") == doctest::Approx(80 * 50 * 2 / 6.0).epsilon(0.002));
}

TEST_CASE("VectorArt: a stroke is cut to its dashes, and a mitre past its limit is cut flat") {
    const std::string line = "<path d=\"M10 50H90\" fill=\"none\" stroke=\"#000\" stroke-width=\"4\"";
    CHECK(Stroked(line + "/>") == doctest::Approx(320));
    CHECK(Stroked(line + " stroke-dasharray=\"10\"/>") == doctest::Approx(160));
    const auto reach = [](const char* limit) {
        const auto art = Read(std::string("<path d=\"M10 40L60 50L10 60\" fill=\"none\" stroke=\"#000\" stroke-width=\"4\" stroke-miterlimit=\"") + limit + "\"/>");
        return Right(Icon::StrokedOutline(art->nodes[0].path, art->nodes[0].stroke, art->nodes[0].place));
    };
    CHECK(reach("10") == doctest::Approx(60 + 2 * std::hypot(50, 10) / 10).epsilon(0.002));
    CHECK(reach("4") < 62);
}

TEST_CASE("VectorArt: a gradient's own transform is taken inside the shape's box") {
    const auto art = Read("<defs><radialGradient id=\"g\" cx=\".4\" cy=\".35\" r=\".7\" gradientTransform=\"rotate(90 .5 .5)\"><stop offset=\"0\" stop-color=\"#fff\"/>"
                          "<stop offset=\"1\"/></radialGradient></defs><rect x=\"10\" y=\"20\" width=\"40\" height=\"20\" fill=\"url(#g)\"/>");
    const auto& gradient = art->nodes[0].fill.gradient;
    REQUIRE(static_cast<bool>(gradient));
    const Point middle = gradient->toUser(gradient->middle);
    CHECK(middle.x == doctest::Approx(10 + 0.65 * 40));
    CHECK(middle.y == doctest::Approx(20 + 0.4 * 20));
}
