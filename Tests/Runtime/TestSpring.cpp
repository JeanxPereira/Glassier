#include <Glassier/Runtime/Animation.h>
#include <Glassier/Runtime/Spring.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include "../AppleResources.h"
#include "../Unverified.h"
#include "../Support.h"

using namespace Glassier::Runtime;

namespace {

constexpr double kPi = 3.14159265358979323846;

// The critically damped closed form from rest at 0 to 1, the analytic curve the integrator follows
// to within a step.
double CriticalIn(double response, double t) {
    const double omega = 2.0 * kPi / response;
    return 1.0 - std::exp(-omega * t) * (1.0 + omega * t);
}

} // namespace

TEST_CASE("spring: stiffness is (2 pi / response)^2 under its cap, damping is fraction * 2 * sqrt(stiffness)") {
    const SpringParameters p{0.5, 1.0};
    const double omega = 2.0 * kPi / 0.5;
    CHECK(Stiffness(p) == doctest::Approx(omega * omega));
    CHECK(Damping(p) == doctest::Approx(2.0 * omega));
    CHECK(Damping({0.2, 0.9}) == doctest::Approx(0.9 * 2.0 * 2.0 * kPi / 0.2));
    CHECK(Stiffness({0.01, 1.0}) == 44999.99999999999);
    CHECK(Stiffness({0.0, 1.0}) == 44999.99999999999);
    CHECK(Stiffness({-1.0, 1.0}) == 44999.99999999999);
}

TEST_CASE("spring: the first step from rest gives the force, the second moves by stiffness / 300 squared, whatever the damping") {
    for (const double damping : {0.4, 1.0, 1.5}) {
        Spring spring({0.3, damping}, 0.0);
        spring.SetTarget(1.0);
        spring.Advance(1.0 / 300.0);
        CHECK(spring.Value() == 0.0);
        CHECK(spring.Velocity() == doctest::Approx(Stiffness({0.3, damping}) / 600.0));
        spring.Advance(1.0 / 300.0);
        CHECK(spring.Value() == doctest::Approx(Stiffness({0.3, damping}) / 90000.0));
    }
}

TEST_CASE("spring: critical damping from rest stays within four steps of the analytic curve and does not overshoot") {
    for (const double response : {0.1, 0.5}) {
        Spring spring({response, 1.0}, 0.0);
        spring.SetTarget(1.0);
        double elapsed = 0.0;
        for (int i = 0; i < 40; ++i) {
            spring.Advance(0.01);
            elapsed += 0.01;
            // The motion starts from rest with no acceleration, so it trails the analytic curve by up to four steps of 1/300 s and leads it by at most one.
            CHECK(spring.Value() >= CriticalIn(response, elapsed - 4.0 / 300.0) - 1e-3);
            CHECK(spring.Value() <= CriticalIn(response, elapsed + 1.0 / 300.0) + 1e-3);
            CHECK(spring.Value() <= 1.0);
        }
    }
}

TEST_CASE("spring: an underdamped spring overshoots, an overdamped one does not") {
    Spring under({0.2, 0.4}, 0.0);
    under.SetTarget(1.0);
    double peak = 0.0;
    for (int i = 0; i < 100; ++i) {
        under.Advance(0.005);
        peak = std::max(peak, under.Value());
    }
    CHECK(peak > 1.0);
    Spring over({0.2, 2.0}, 0.0);
    over.SetTarget(1.0);
    for (int i = 0; i < 400; ++i) {
        over.Advance(0.005);
        CHECK(over.Value() <= 1.0);
    }
}

TEST_CASE("spring: the frame rate changes the value by at most the lead of one step") {
    Spring a({0.5, 1.0}, 0.0), b({0.5, 1.0}, 0.0);
    a.SetTarget(1.0);
    b.SetTarget(1.0);
    for (int i = 0; i < 20; ++i) a.Advance(0.01);
    b.Advance(0.2);
    // Peak speed of the response 0.5 curve is 2 pi / 0.5 / e, about 4.6 per second.
    CHECK(std::fabs(a.Value() - b.Value()) <= 4.6 / 300.0);
}

TEST_CASE("spring: the end rule snaps to the target once motion is under 0.06 and the displacement is inside 1 percent") {
    Spring spring({0.5, 1.0}, 0.0);
    CHECK(spring.Settled());
    spring.SetTarget(1.0);
    CHECK_FALSE(spring.Settled());
    for (int i = 0; i < 300 && !spring.Settled(); ++i) spring.Advance(0.01);
    CHECK(spring.Settled());
    CHECK(spring.Value() == 1.0);
    CHECK(spring.Velocity() == 0.0);
}

TEST_CASE("spring: a fade to 0 ends by the motion test alone (the displacement test is open for target 0)") {
    Spring spring({0.5, 1.0}, 0.0);
    spring.Jump(1.0);
    spring.SetTarget(0.0);
    int frames = 0;
    while (!spring.Settled() && frames < 1000) {
        spring.Advance(1.0 / 60.0);
        ++frames;
    }
    CHECK(spring.Settled());
    CHECK(spring.Value() == 0.0);
    CHECK(frames > 10);
}

TEST_CASE("spring: retargeting mid-flight keeps position and velocity, and continues from them") {
    Spring spring({0.2, 0.8}, 0.0);
    spring.SetTarget(1.0);
    for (int i = 0; i < 4; ++i) spring.Advance(0.01);
    const double value = spring.Value(), velocity = spring.Velocity();
    CHECK(velocity > 0.0);
    spring.SetTarget(0.0);
    CHECK(spring.Value() == value);
    CHECK(spring.Velocity() == velocity);
    CHECK_FALSE(spring.Settled());
    // The motion it had carries it further before it turns back.
    spring.Advance(1.0 / 300.0);
    CHECK(spring.Value() > value);
    for (int i = 0; i < 300 && !spring.Settled(); ++i) spring.Advance(0.01);
    CHECK(spring.Value() == 0.0);
}

TEST_CASE("spring: a gap longer than a second is cut to one 60 Hz frame of integration") {
    Spring spring({0.5, 1.0}, 0.0), shorter({0.5, 1.0}, 0.0), longer({0.5, 1.0}, 0.0);
    for (Spring* s : {&spring, &shorter, &longer}) s->SetTarget(1.0);
    spring.Advance(5.0);
    shorter.Advance(1.0 / 60.0 - 1.0 / 300.0);
    longer.Advance(1.0 / 60.0 + 2.0 / 300.0);
    CHECK(spring.Value() > shorter.Value());
    CHECK(spring.Value() < longer.Value());
}

TEST_CASE("spring: Jump lands at once with no velocity") {
    Spring spring({0.5, 1.0}, 0.0);
    spring.SetTarget(1.0);
    spring.Advance(0.1);
    spring.Jump(0.25);
    CHECK(spring.Value() == 0.25);
    CHECK(spring.Velocity() == 0.0);
    CHECK(spring.Settled());
}

TEST_CASE("spring: a non-positive step changes nothing") {
    Spring spring({0.5, 1.0}, 0.0);
    spring.SetTarget(1.0);
    spring.Advance(0.0);
    spring.Advance(-1.0);
    CHECK(spring.Value() == 0.0);
}

// Spring(duration:bounce:) (Notes\SwiftUICore\GlassTransitionTiming26B131.md). The four words and the bounce are checked against
// Apple's functions run by `re judge`: Glassier-Evidence's Tools\Runtime\SpringCases.py writes
// SwiftUICore\Spring\DurationBounce.txt under the reference root (GLASSIER_REFERENCES, else %LOCALAPPDATA%\GlassierReferences); without it those cases print NOT VERIFIED and fail.

namespace {

struct JudgedSpring {
    double duration, bounce;
    double words[4];
    double bounceOut;
};

std::vector<JudgedSpring> JudgedSprings() {
    std::vector<JudgedSpring> out;
    const auto file = AppleResource("SwiftUICore/Spring/DurationBounce.txt");
    if (file.empty()) return out;
    std::ifstream in(file);
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream fields(line);
        JudgedSpring s{};
        std::string w0, w1, w2, w3, b;
        fields >> s.duration >> s.bounce >> w0 >> w1 >> w2 >> w3 >> b;
        s.words[0] = FromBits(w0);
        s.words[1] = FromBits(w1);
        s.words[2] = FromBits(w2);
        s.words[3] = FromBits(w3);
        s.bounceOut = FromBits(b);
        out.push_back(s);
    }
    return out;
}

// The response and damping fraction Animation.spring(_:blendDuration:) (0x1908f3ac8) gives the four words, written here from
// the note's reading, independently of the library: the bounce through the getter's two branches, then the damping fraction
// from the bounce and the response from the words.
SpringParameters ReadingOfBox(const double w[4]) {
    const double f0 = w[0], f1 = w[1];
    const double half = f1 * 0.5;
    const double over = 1.0 + (half * (-2.0 * kPi / std::sqrt(f0 * f0 + f1 * f1))) / kPi;
    const double under = 1.0 / ((half * (2.0 * kPi / std::sqrt(f1 * f1 - f0 * f0))) / kPi) - 1.0;
    const double b = (f0 >= 0.0 || std::isnan(f0)) ? over : under;
    double damping;
    if (b <= -1.0) damping = INFINITY;
    else if (b < 0.0) damping = 1.0 / (b + 1.0);
    else if (b == 0.0) damping = 1.0;
    else damping = 1.0 - (b > 1.0 ? 1.0 : b);
    const double response = 2.0 * kPi / std::sqrt(f1 * f1 + f0 * (f0 < 0.0 ? -f0 : f0));
    return {response, damping};
}

} // namespace

TEST_CASE("spring(duration:bounce:): the four words and the bounce against Apple's functions, bit for bit") {
    const std::vector<JudgedSpring> cases = JudgedSprings();
    if (cases.empty()) {
        Unverified() << "NOT VERIFIED: GlassierReferences/SwiftUICore/Spring/DurationBounce.txt is absent\n";
        return;
    }
    for (const JudgedSpring& c : cases) {
        INFO("duration " << c.duration << " bounce " << c.bounce);
        const SpringValue s = SpringValue::DurationBounce(c.duration, c.bounce);
        CHECK(Bits(s.dampedFrequency) == Bits(c.words[0]));
        CHECK(Bits(s.decayRate) == Bits(c.words[1]));
        CHECK(Bits(s.third) == Bits(c.words[2]));
        CHECK(Bits(s.fourth) == Bits(c.words[3]));
        // A bounce of -1 or below makes the words (-inf, inf), whose bounce is a NaN: Apple's (arm64) is the default NaN, the x86
        // one has its sign set, so a NaN is checked as a NaN.
        if (std::isnan(c.bounceOut)) CHECK(std::isnan(s.Bounce()));
        else CHECK(Bits(s.Bounce()) == Bits(c.bounceOut));
    }
    CHECK(cases.size() == 20);
}

TEST_CASE("spring(duration:bounce:): the fluid spring of the note's table, with the round trip's rounding") {
    struct Row {
        double duration, bounce, response, damping;
    };
    const Row rows[] = {{0.5, 0.3, 0.5000000000000001, 0.7000000000000002}, {0.5, 0.0, 0.5, 1.0}, {0.3, 0.0, 0.3, 1.0},
                        {0.35, 0.6, 0.35, 0.4}, {0.5, 0.5, 0.5, 0.5}, {0.5, 0.6, 0.5000000000000001, 0.40000000000000013},
                        {0.6, 0.2, 0.6, 0.8000000000000002}};
    for (const Row& r : rows) {
        INFO("duration " << r.duration << " bounce " << r.bounce);
        const Animation a = Animation::Spring(SpringValue::DurationBounce(r.duration, r.bounce));
        REQUIRE(a.Animates());
        CHECK(Bits(a.Parameters().response) == Bits(r.response));
        CHECK(Bits(a.Parameters().dampingFraction) == Bits(r.damping));
        CHECK_FALSE(a.IsDefault());
    }
}

TEST_CASE("spring(duration:bounce:): the Runtime's response and damping are those of the judged words") {
    const std::vector<JudgedSpring> cases = JudgedSprings();
    if (cases.empty()) {
        Unverified() << "NOT VERIFIED: GlassierReferences/SwiftUICore/Spring/DurationBounce.txt is absent\n";
        return;
    }
    int curves = 0;
    for (const JudgedSpring& c : cases) {
        const SpringParameters judged = ReadingOfBox(c.words);
        if (!(judged.response > 0.0) || !std::isfinite(judged.dampingFraction)) continue; // no curve to sample
        INFO("duration " << c.duration << " bounce " << c.bounce);
        const Animation a = Animation::Spring(SpringValue::DurationBounce(c.duration, c.bounce));
        CHECK(Bits(a.Parameters().response) == Bits(judged.response));
        CHECK(Bits(a.Parameters().dampingFraction) == Bits(judged.dampingFraction));
        ++curves;
    }
    CHECK(curves == 18);
}
