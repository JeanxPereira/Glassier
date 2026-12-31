// Renderer::set_device_scale (0x18dd71df8) and the clip Renderer::render makes from the damage under it (Glassier-Evidence
// Notes/QuartzCore/RenderUpdate26B131.md, R5 of stage 4): the Renderer's scale fields field by field, the root gstate's transform, and the clip
// in device pixels.

#include <doctest/doctest.h>

#include <Glassier/Render/GpuDevice.h>
#include <Glassier/Render/Context.h>
#include <Glassier/Render/Region.h>
#include "Render/Renderer.h"

#include <memory>
#include <string>
#include "../Unverified.h"

using namespace Glassier;
using namespace Glassier::Render;
namespace F = Glassier::Material::Filter;

namespace {

struct Fresh {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context;
    std::unique_ptr<Renderer> renderer;
    bool Open() {
        std::string error;
        gpu = Platform::GpuDevice::Create(nullptr, &error);
        if (!gpu) {
            Unverified() << "NOT VERIFIED: no GPU device (" << error << ")\n";
            return false;
        }
        context = Context::Create(gpu, &error);
        REQUIRE_MESSAGE(context != nullptr, error);
        renderer = Renderer::Create(*context);
        return true;
    }
};

void IsDiagonal(const F::Transform& t, double s) {
    CHECK(t.m[0] == s);
    CHECK(t.m[5] == s);
    CHECK(t.m[10] == 1.0);
    CHECK(t.m[15] == 1.0);
    for (int i = 0; i < 16; ++i)
        if (i != 0 && i != 5 && i != 10 && i != 15) CHECK(t.m[i] == 0.0);
}

} // namespace

TEST_CASE("Render::DeviceScale: a scale of 3 is integral, 1 after 2 puts everything back, the same scale again changes nothing") {
    Fresh r;
    if (!r.Open()) return;
    r.renderer->SetDeviceScale(3.0);
    CHECK(r.renderer->IntegralDeviceScale() == 3);
    CHECK(r.renderer->IntegralAboveOne());
    r.renderer->SetDeviceScale(2.0);
    const F::Transform before = r.renderer->DeviceTransform();
    r.renderer->SetDeviceScale(2.0);
    CHECK(r.renderer->DeviceScale() == 2.0);
    CHECK(r.renderer->DeviceTransform().m[0] == before.m[0]);
    CHECK(r.renderer->DeviceTransform().scale == before.scale);
    CHECK(r.renderer->DeviceTransform().flags == before.flags);
    r.renderer->SetDeviceScale(1.0);
    IsDiagonal(r.renderer->DeviceTransform(), 1.0);
    CHECK(r.renderer->DeviceTransform().scale_recip == 1.0);
    CHECK((r.renderer->DeviceTransform().flags & F::Transform::kScale) == 0);   // bit 3 = (s != 1)
    CHECK(r.renderer->IntegralDeviceScale() == 1);
    CHECK_FALSE(r.renderer->IntegralAboveOne());
}

TEST_CASE("Render::DeviceScale: the clip is the damage as it is at scale 1, moved to device pixels by shape_scale at an integral scale above 1") {
    Fresh r;
    if (!r.Open()) return;
    Region damage;
    damage.Unite(Bounds {1, 2, 3, 4});
    damage.Unite(Bounds {10, 20, 5, 6});
    // +208 == 1, +212 == 0: unchanged.
    Region one = r.renderer->DeviceClip(damage);
    REQUIRE(one.Count() == 2);
    CHECK(one.Contains({1, 2, 3, 4}));
    CHECK(one.Contains({10, 20, 5, 6}));
    // +208 > 1: translated by (+216, +220) = (0, 0), then scaled by n.
    r.renderer->SetDeviceScale(2.0);
    const Region two = r.renderer->DeviceClip(damage);
    REQUIRE(two.Count() == 2);
    CHECK(two.Contains({2, 4, 6, 8}));
    CHECK(two.Contains({20, 40, 10, 12}));
    CHECK_FALSE(two.Contains({1, 2, 3, 4}));
    CHECK(two.GetBounds().x == 2);
    CHECK(two.GetBounds().w == 28);
    // +208 == 0: its bounds times the scale, rounded outward.
    r.renderer->SetDeviceScale(1.5);
    const Region fractional = r.renderer->DeviceClip(damage);
    REQUIRE(fractional.Count() == 1);
    const Bounds b = fractional.GetBounds();
    CHECK(b.x == 1);          // floor(1 * 1.5)
    CHECK(b.y == 3);          // floor(2 * 1.5)
    CHECK(b.x + b.w == 23);   // ceil((10 + 5) * 1.5) = ceil(22.5)
    CHECK(b.y + b.h == 39);   // ceil((20 + 6) * 1.5)
}
