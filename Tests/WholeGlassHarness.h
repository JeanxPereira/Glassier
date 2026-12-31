#pragma once

// What the tests of a whole glass share: the geometry of a 256 x 160 field and a Rig (context, persistent destination, renderer,
// read-back).
#include <doctest/doctest.h>

#include <Glassier/Components/GlassLayers.h>
#include <Glassier/Material/GlassRecipe.h>
#include <Glassier/Material/GlassTint.h>
#include <Glassier/Material/HighlightGroup.h>
#include <Glassier/Material/SdfElementGroup.h>
#include "Reference/GlassDrivers.h"
#include <Glassier/Render/GpuDevice.h>
#include <Glassier/Render/Context.h>
#include <Glassier/Render/Filter.h>
#include <Glassier/Render/Layer.h>
#include <Glassier/Render/Region.h>
#include "Render/Renderer.h"
#include "Render/Tree.h"
#include "Render/Update.h"

#include <algorithm>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include "Unverified.h"

namespace WholeGlassHarness {

using namespace Glassier;
using namespace Glassier::Render;
namespace F = Glassier::Material::Filter;
namespace R = Glassier::Material::Recipe;

constexpr int kWidth = 256, kHeight = 160;
constexpr Bounds kAll {0, 0, kWidth, kHeight};

inline void Place(Layer& l, double x, double y, double w, double h) {
    l.SetBounds({x, y, w, h});
    l.SetPosition(x + w * 0.5, y + h * 0.5);
}

struct Shape {
    double x, y, w, h;
};

const std::vector<Shape> kLone {{68, 58, 120, 44}};
const std::vector<Shape> kContainer {{40, 58, 96, 44}, {144, 58, 44, 44}};

struct Rig {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context;
    Surface* destination = nullptr;
    std::unique_ptr<Renderer> renderer;
    std::uint32_t seed = 0;
    std::vector<DrawRecord> draws;

    bool Open() {
        std::string error;
        gpu = Platform::GpuDevice::Create(nullptr, &error);
        if (!gpu) {
            Unverified() << "NOT VERIFIED: no GPU device (" << error << ")\n";
            return false;
        }
        context = Context::Create(gpu, &error);
        REQUIRE_MESSAGE(context != nullptr, error);
        SurfaceProperties properties;
        properties.format = PixelFormat::Bgra8Unorm;
        destination = context->CreateSurface(kAll, kExactSize | kPersistent | 0xF, properties, "destination", &error);
        REQUIRE_MESSAGE(destination != nullptr, error);
        renderer = Renderer::Create(*context);
        renderer->SetDestination(destination);
        return true;
    }
    std::vector<float> Draw(LayerContext& layers) {
        layers.Commit();
        Update update(kAll, ++seed);
        update.AddContext(layers);
        update.AddedAllContexts();
        std::string error;
        REQUIRE_MESSAGE(renderer->Render(update, &error), error);
        REQUIRE_MESSAGE(context->Wait(&error), error);
        draws = context->Draws();
        std::vector<float> got;
        REQUIRE_MESSAGE(context->ReadBack(destination, 0, kAll, got, &error), error);
        return got;
    }
};

} // namespace WholeGlassHarness
