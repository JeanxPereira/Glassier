// The knob glass of the switch and the slider (Material/Recipe/ControlRecipe.h) against the bytes Apple's functions write
// (Glassier-Evidence\Tools\Glass\ControlRecipeCases.py, ClearRecipeCases.py): each step alone on Apple's input, then the recipe whole.
#include "Material/Recipe/ClearRecipe.h"
#include "Material/Recipe/ControlRecipe.h"
#include "Material/Recipe/CartouchePopoverRecipe.h"
#include "Material/Recipe/MenuRecipe.h"
#include <Glassier/Material/GlassRecipe.h>
#include "Material/Recipe/SidebarRecipe.h"
#include <Glassier/Material/SiriRecipe.h>
#include "Material/Recipe/TabRecipe.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <bit>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>
#include "../AppleResources.h"
#include "../Unverified.h"
#include "../Support.h"

using namespace Glassier::Material::Recipe;
namespace fs = std::filesystem;

namespace {

using Bytes = std::vector<std::uint8_t>;

fs::path CasesDir(const char* recipe) {
    return AppleResource(std::filesystem::path("DesignLibrary") / recipe);
}

int Differences(const std::string& what, const std::uint8_t* ours, const Bytes& apple, const Bytes& mask) {
    int count = 0;
    for (std::size_t i = 0; i < apple.size(); ++i)
        if (mask[i] != 0 && ours[i] != apple[i] && ++count <= 40)
            std::cout << "  " << what << " differs at " << i << ": " << int(ours[i]) << " / " << int(apple[i]) << "\n";
    return count;
}

} // namespace

TEST_CASE("ControlRecipe and ControlSliderRecipe write Apple's bytes") {
    const fs::path dir = CasesDir("ControlRecipe");
    if (dir.empty()) {
        Unverified() << "NOT VERIFIED: GlassierReferences/DesignLibrary/ControlRecipe is absent\n";
        return;
    }
    int cases = 0;
    for (const fs::directory_entry& entry : fs::directory_iterator(dir)) {
        const fs::path folder = entry.path();
        const bool slider = folder.filename().string().starts_with("Slider");
        const std::string last = slider ? "06-DisableUncessaryLayers" : "04-DisableUncessaryLayers";
        if (!fs::exists(folder / (last + ".mask.bin"))) {
            Unverified() << "NOT VERIFIED: " << folder.filename().string() << " has no judged steps\n";
            continue;
        }
        INFO(folder.filename().string());
        ++cases;
        ParametersContext context{};
        alignas(8) std::uint8_t features[64] = {};
        features[16] = 1;
        const Bytes contextBytes = ReadAll(folder / "context.bin");
        std::memcpy(context.Bytes, contextBytes.data(), sizeof context.Bytes);
        const std::uint64_t address = std::bit_cast<std::uintptr_t>(&features[0]);
        std::memcpy(context.Bytes + 256, &address, 8);
        Seams seams;
        Bytes all;   // what every step defines
        for (const fs::directory_entry& file : fs::directory_iterator(folder)) {
            const std::string name = file.path().filename().string();
            if (!name.ends_with(".out.bin")) continue;
            const std::string stem = name.substr(0, name.size() - 8), step = stem.substr(3);
            const Bytes in = ReadAll(folder / (stem + ".in.bin")), out = ReadAll(file.path());
            Bytes mask = ReadAll(folder / (stem + ".mask.bin"));
            Spec spec{};
            Parameters parameters{};
            const bool onSpec = step == "ControlClearSpec" || step == "SliderSpecModifier" || step == "SpecToParameters";
            std::memcpy(onSpec ? spec.Bytes : parameters.Bytes, in.data(), onSpec ? SpecSize : ParametersSize);
            if (step == "ControlClearSpec") {
                ControlClearSpec(spec, context, seams);
                // The key and fill heights are constants: past their first double, Apple's frame's leftovers (TestGlassRegularRecipe).
                for (const std::size_t number : {760u + 24u, 760u + 88u})
                    for (std::size_t i = number + 8; i < number + 57; ++i) mask[i] = 0;
            } else if (step == "SliderSpecModifier") SliderSpecModifier(spec, context, seams);
            else if (step == "SpecToParameters") CHECK(GlassSpecToParameters(spec, context, parameters));
            else if (step == "ApplyPostProcessing") ApplyPostProcessing(parameters, context, seams);
            else if (step == "ControlParametersModifier") ControlParametersModifier(parameters, context, seams);
            else if (step == "SliderParametersModifier") SliderParametersModifier(parameters, context, seams);
            else if (step == "DisableUncessaryLayers") DisableUncessaryLayers(parameters, context, seams);
            else FAIL("unknown step " << step);
            const bool toSpec = step == "ControlClearSpec" || step == "SliderSpecModifier";
            CHECK_MESSAGE(Differences(folder.filename().string() + " " + stem, toSpec ? spec.Bytes : parameters.Bytes, out, mask) == 0, stem);
            if (!toSpec) {
                all.resize(mask.size(), 1);
                for (std::size_t i = 0; i < mask.size(); ++i) all[i] &= mask[i];
            }
        }
        Parameters result{};
        CHECK(ControlRecipeParameters(context, slider, result, seams));
        CHECK(Differences(folder.filename().string() + " whole", result.Bytes, ReadAll(folder / (last + ".out.bin")), all) == 0);
    }
    CHECK(cases > 0);
    std::cout << "ControlRecipe: " << cases << " contexts\n";
}

TEST_CASE("MenuRecipe writes Apple's bytes") {
    const fs::path dir = CasesDir("MenuRecipe");
    if (dir.empty()) {
        Unverified() << "NOT VERIFIED: GlassierReferences/DesignLibrary/MenuRecipe is absent\n";
        return;
    }
    int cases = 0;
    for (const fs::directory_entry& entry : fs::directory_iterator(dir)) {
        const fs::path folder = entry.path();
        if (!fs::exists(folder / "05-DisableUncessaryLayers.mask.bin")) continue;
        INFO(folder.filename().string());
        ++cases;
        ParametersContext context{};
        alignas(8) std::uint8_t features[64] = {};
        features[16] = 1;
        const Bytes contextBytes = ReadAll(folder / "context.bin");
        std::memcpy(context.Bytes, contextBytes.data(), sizeof context.Bytes);
        const std::uint64_t address = std::bit_cast<std::uintptr_t>(&features[0]);
        std::memcpy(context.Bytes + 256, &address, 8);
        Seams seams;
        Spec spec{};
        std::memcpy(spec.Bytes, ReadAll(folder / "01-GlassWindowActiveShadow.in.bin").data(), SpecSize);
        GlassWindowActiveShadow(spec, context, seams);
        CHECK(Differences("shadow", spec.Bytes, ReadAll(folder / "01-GlassWindowActiveShadow.out.bin"), ReadAll(folder / "01-GlassWindowActiveShadow.mask.bin")) == 0);
        Parameters result{};
        CHECK(MenuRecipeParameters(context, result, seams));
        Bytes mask = ReadAll(folder / "05-DisableUncessaryLayers.mask.bin");
        for (const char* step : {"03-SpecToParameters", "04-ApplyPostProcessing"}) {
            const Bytes other = ReadAll(folder / (std::string(step) + ".mask.bin"));
            for (std::size_t i = 0; i < mask.size(); ++i) mask[i] &= other[i];
        }
        CHECK(Differences(folder.filename().string() + " whole", result.Bytes, ReadAll(folder / "05-DisableUncessaryLayers.out.bin"), mask) == 0);
    }
    CHECK(cases > 0);
    std::cout << "MenuRecipe: " << cases << " contexts\n";
}

TEST_CASE("CartouchePopoverRecipe writes Apple's bytes") {
    const fs::path dir = CasesDir("CartouchePopoverRecipe");
    if (dir.empty()) {
        Unverified() << "NOT VERIFIED: GlassierReferences/DesignLibrary/CartouchePopoverRecipe is absent\n";
        return;
    }
    int cases = 0;
    for (const fs::directory_entry& entry : fs::directory_iterator(dir)) {
        const fs::path folder = entry.path();
        if (!fs::exists(folder / "05-DisableUncessaryLayers.mask.bin")) continue;
        INFO(folder.filename().string());
        ++cases;
        ParametersContext context{};
        alignas(8) std::uint8_t features[64] = {};
        features[16] = 1;
        const Bytes contextBytes = ReadAll(folder / "context.bin");
        std::memcpy(context.Bytes, contextBytes.data(), sizeof context.Bytes);
        const std::uint64_t address = std::bit_cast<std::uintptr_t>(&features[0]);
        std::memcpy(context.Bytes + 256, &address, 8);
        Seams seams;
        Spec spec{};
        std::memcpy(spec.Bytes, ReadAll(folder / "01-Refraction.in.bin").data(), SpecSize);
        CartouchePopoverRefraction(spec, context, seams);
        CHECK(Differences("Refraction", spec.Bytes, ReadAll(folder / "01-Refraction.out.bin"), ReadAll(folder / "01-Refraction.mask.bin")) == 0);
        Parameters result{};
        CHECK(CartouchePopoverRecipeParameters(context, result, seams));
        Bytes mask = ReadAll(folder / "05-DisableUncessaryLayers.mask.bin");
        for (const char* step : {"02-SpecToParameters", "03-ApplyPostProcessing"}) {
            const Bytes other = ReadAll(folder / (std::string(step) + ".mask.bin"));
            for (std::size_t i = 0; i < mask.size(); ++i) mask[i] &= other[i];
        }
        CHECK(Differences(folder.filename().string() + " whole", result.Bytes, ReadAll(folder / "05-DisableUncessaryLayers.out.bin"), mask) == 0);
    }
    CHECK(cases > 0);
    std::cout << "CartouchePopoverRecipe: " << cases << " contexts\n";
}

TEST_CASE("SidebarRecipe writes Apple's bytes") {
    const fs::path dir = CasesDir("SidebarRecipe");
    if (dir.empty()) {
        Unverified() << "NOT VERIFIED: GlassierReferences/DesignLibrary/SidebarRecipe is absent\n";
        return;
    }
    int cases = 0;
    for (const fs::directory_entry& entry : fs::directory_iterator(dir)) {
        const fs::path folder = entry.path();
        if (!fs::exists(folder / "whole.txt")) continue;
        INFO(folder.filename().string());
        ++cases;
        ParametersContext context{};
        alignas(8) std::uint8_t features[64] = {};
        features[16] = 1;
        const Bytes contextBytes = ReadAll(folder / "context.bin");
        std::memcpy(context.Bytes, contextBytes.data(), sizeof context.Bytes);
        const std::uint64_t address = std::bit_cast<std::uintptr_t>(&features[0]);
        std::memcpy(context.Bytes + 256, &address, 8);
        Seams seams;
        // Each Spec step alone on Apple's input, each that ran for the context.
        using SpecStep = void (*)(Spec&, const ParametersContext&, Seams&);
        const std::pair<const char*, SpecStep> specSteps[] = {
            {"01-SidebarDiffusionAmount", SidebarDiffusionAmount}, {"02-Shadow", SidebarShadow}, {"03-Planar", SidebarPlanar},
            {"04-FaceEffect", SidebarFaceEffect}, {"06-AXFaceContrast", SidebarAXFaceContrast}, {"07-DisableHighlights", SidebarDisableHighlights}};
        for (const auto& [stem, step] : specSteps) {
            if (!fs::exists(folder / (std::string(stem) + ".in.bin"))) continue;
            Spec spec{};
            std::memcpy(spec.Bytes, ReadAll(folder / (std::string(stem) + ".in.bin")).data(), SpecSize);
            step(spec, context, seams);
            CHECK_MESSAGE(Differences(folder.filename().string() + " " + stem, spec.Bytes, ReadAll(folder / (std::string(stem) + ".out.bin")),
                                      ReadAll(folder / (std::string(stem) + ".mask.bin"))) == 0, stem);
        }
        if (fs::exists(folder / "13-InactiveFaceEffect.in.bin")) {
            Parameters parameters{};
            const Bytes in = ReadAll(folder / "13-InactiveFaceEffect.in.bin");
            std::memcpy(parameters.Bytes, in.data(), std::min(in.size(), sizeof parameters.Bytes));
            SidebarInactiveFaceEffect(parameters, context, seams);
            CHECK(Differences(folder.filename().string() + " InactiveFaceEffect", parameters.Bytes, ReadAll(folder / "13-InactiveFaceEffect.out.bin"),
                              ReadAll(folder / "13-InactiveFaceEffect.mask.bin")) == 0);
        }
        CHECK(seams.Reached.empty());
        // The recipe whole: complete where the case says so, with a seam where the port leaves a step out.
        Seams whole;
        Parameters result{};
        const bool complete = ReadAll(folder / "whole.txt")[0] == '1';
        CHECK(SidebarRecipeParameters(context, result, whole) == complete);
        if (!complete) continue;
        Bytes mask = ReadAll(folder / "14-DisableUncessaryLayers.mask.bin");
        for (const char* step : {"08-SpecToParameters", "09-ApplyPostProcessing", "12-ApplyLegacySubvariant"}) {
            const Bytes other = ReadAll(folder / (std::string(step) + ".mask.bin"));
            for (std::size_t i = 0; i < mask.size(); ++i) mask[i] &= other[i];
        }
        CHECK(Differences(folder.filename().string() + " whole", result.Bytes, ReadAll(folder / "14-DisableUncessaryLayers.out.bin"), mask) == 0);
    }
    CHECK(cases > 0);
    std::cout << "SidebarRecipe: " << cases << " contexts\n";
}

TEST_CASE("TabRecipe writes Apple's bytes") {
    const fs::path dir = CasesDir("TabRecipe");
    if (dir.empty()) {
        Unverified() << "NOT VERIFIED: GlassierReferences/DesignLibrary/TabRecipe is absent\n";
        return;
    }
    int cases = 0;
    for (const fs::directory_entry& entry : fs::directory_iterator(dir)) {
        const fs::path folder = entry.path();
        if (!fs::exists(folder / "07-DisableUncessaryLayers.out.bin")) continue;
        INFO(folder.filename().string());
        ++cases;
        ParametersContext context{};
        alignas(8) std::uint8_t features[64] = {};
        features[16] = 1;
        const Bytes contextBytes = ReadAll(folder / "context.bin");
        std::memcpy(context.Bytes, contextBytes.data(), sizeof context.Bytes);
        const std::uint64_t address = std::bit_cast<std::uintptr_t>(&features[0]);
        std::memcpy(context.Bytes + 256, &address, 8);
        Seams seams;
        Spec spec{};
        std::memcpy(spec.Bytes, ReadAll(folder / "04-TabAccessibility.in.bin").data(), SpecSize);
        TabApplyAccessibility(spec, context, seams);
        CHECK(Differences(folder.filename().string() + " TabAccessibility", spec.Bytes, ReadAll(folder / "04-TabAccessibility.out.bin"),
                          ReadAll(folder / "04-TabAccessibility.mask.bin")) == 0);
        CHECK(seams.Reached.empty());
        Seams whole;
        Parameters result{};
        const bool complete = ReadAll(folder / "whole.txt")[0] == '1';
        CHECK(TabRecipeParameters(context, result, whole) == complete);
        if (!complete) continue;
        Bytes mask = ReadAll(folder / "07-DisableUncessaryLayers.mask.bin");
        for (const char* step : {"05-SpecToParameters", "06-ApplyPostProcessing"}) {
            const Bytes other = ReadAll(folder / (std::string(step) + ".mask.bin"));
            for (std::size_t i = 0; i < std::min(mask.size(), other.size()); ++i) mask[i] &= other[i];
        }
        CHECK(Differences(folder.filename().string() + " whole", result.Bytes, ReadAll(folder / "07-DisableUncessaryLayers.out.bin"), mask) == 0);
    }
    CHECK(cases > 0);
    std::cout << "TabRecipe: " << cases << " contexts\n";
}

TEST_CASE("A sidebar glass resolves through the sidebar's recipe") {
    for (const GlassAppearance appearance : {GlassAppearance::Light, GlassAppearance::Dark}) {
        GlassConfiguration configuration;
        configuration.Variant = GlassVariant::Sidebar;
        configuration.Appearance = appearance;
        configuration.Width = 240.0;
        configuration.Height = 600.0;
        configuration.CornerRadius = 0.0;
        ParametersContext context{};
        GlassContext(configuration, context);
        CHECK(context.Bytes[280] == GlassSidebarProperty);
        CHECK(context.Bytes[320] == GlassSidebarTag);
        Seams seams;
        Parameters expected{};
        CHECK(SidebarRecipeParameters(context, expected, seams));
        const ResolvedGlass glass = ResolveGlass(configuration);
        CHECK(std::memcmp(glass.Parameters.Bytes, expected.Bytes, ParametersSize) == 0);
        for (const std::string& seam : glass.Seams.Reached) MESSAGE(seam);
        CHECK(glass.Seams.Reached.empty());
    }
}

TEST_CASE("SiriRecipe writes Apple's bytes") {
    const fs::path dir = CasesDir("SiriRecipe");
    if (dir.empty()) {
        Unverified() << "NOT VERIFIED: GlassierReferences/DesignLibrary/SiriRecipe is absent\n";
        return;
    }
    int cases = 0;
    for (const fs::directory_entry& entry : fs::directory_iterator(dir)) {
        const fs::path folder = entry.path();
        if (!fs::exists(folder / "12-DisableUncessaryLayers.mask.bin")) continue;
        INFO(folder.filename().string());
        ++cases;
        ParametersContext context{};
        alignas(8) std::uint8_t features[64] = {};
        features[16] = 1;
        const Bytes contextBytes = ReadAll(folder / "context.bin");
        std::memcpy(context.Bytes, contextBytes.data(), sizeof context.Bytes);
        const std::uint64_t address = std::bit_cast<std::uintptr_t>(&features[0]);
        std::memcpy(context.Bytes + 256, &address, 8);
        Seams seams;
        Spec spec{};
        std::memcpy(spec.Bytes, ReadAll(folder / "03-SiriModifier.in.bin").data(), SpecSize);
        SiriModifier(spec, context, seams);
        CHECK(Differences("SiriModifier", spec.Bytes, ReadAll(folder / "03-SiriModifier.out.bin"), ReadAll(folder / "03-SiriModifier.mask.bin")) == 0);
        Parameters gradient{};
        std::memcpy(gradient.Bytes, ReadAll(folder / "08-SiriContourGradientModifier.in.bin").data(), ParametersSize);
        SiriContourGradientModifier(gradient, context, seams);
        CHECK(Differences("SiriContourGradientModifier", gradient.Bytes, ReadAll(folder / "08-SiriContourGradientModifier.out.bin"),
                          ReadAll(folder / "08-SiriContourGradientModifier.mask.bin")) == 0);
        Parameters result{};
        CHECK(SiriRecipeParameters(context, result, seams));
        Bytes mask = ReadAll(folder / "12-DisableUncessaryLayers.mask.bin");
        for (const char* step : {"04-SpecToParameters", "05-ApplyPostProcessing"}) {
            const Bytes other = ReadAll(folder / (std::string(step) + ".mask.bin"));
            for (std::size_t i = 0; i < std::min(mask.size(), other.size()); ++i) mask[i] &= other[i];
        }
        CHECK(Differences(folder.filename().string() + " whole", result.Bytes, ReadAll(folder / "12-DisableUncessaryLayers.out.bin"), mask) == 0);
    }
    CHECK(cases > 0);
    std::cout << "SiriRecipe: " << cases << " contexts\n";
}

TEST_CASE("A Siri glass asked by its configuration resolves through SiriRecipe, its subvariant, base 21 and layers in the context") {
    for (const std::uint16_t kind : {GlassSubvariantSpotlightField, GlassSubvariantSearchResults}) {
        GlassConfiguration configuration;
        configuration.Variant = GlassVariant::Siri, configuration.Subvariant = kind;
        if (kind == GlassSubvariantSpotlightField) configuration.Metrics = GlassSizeSmall;
        configuration.Width = 520.0, configuration.Height = kind == GlassSubvariantSearchResults ? 410.0 : 86.0;
        ParametersContext context{};
        GlassContext(configuration, context);
        CHECK(context.Bytes[322] == kind);
        CHECK(context.Bytes[324] == 1);
        std::uint64_t base = 0;
        std::memcpy(&base, context.Bytes + 280, 8);
        CHECK(base == 21);
        configuration.Options = GlassOptionExcludeShadow;
        GlassContext(configuration, context);
        std::uint64_t layers = 0;
        std::memcpy(&layers, context.Bytes + 328, 8);
        CHECK(layers == 0x15806035EULL);
        Seams seams;
        Parameters expected{};
        CHECK(SiriRecipeParameters(context, expected, seams));
        const ResolvedGlass glass = ResolveGlass(configuration);
        CHECK(std::memcmp(glass.Parameters.Bytes, expected.Bytes, ParametersSize) == 0);
        for (const std::string& seam : glass.Seams.Reached) MESSAGE(seam);
        CHECK(glass.Seams.Reached.empty());
        // The contour gradient (layers bit 27): black, from the start's alpha to the end's down the angle pi.
        const auto contour = std::find_if(glass.Layers.begin(), glass.Layers.end(), [](const GlassLayer& l) { return l.Kind == "SDFLayer.gradientContour"; });
        REQUIRE(contour != glass.Layers.end());
        const auto value = [&](const char* name) {
            for (const LayerProperty& property : contour->Properties)
                if (property.Name == name) return property.Values;
            return std::vector<double>{};
        };
        CHECK(value("startColor")[3] == doctest::Approx(kind == GlassSubvariantSpotlightField ? 1.0 : 0.5));
        CHECK(value("endColor")[3] == doctest::Approx(kind == GlassSubvariantSpotlightField ? 0.5 : 0.2));
        CHECK(value("angle")[0] == doctest::Approx(3.141592653589793));
        CHECK(glass.Shape.Ovalization == 0.5f);
    }
}

TEST_CASE("WindowRecipe writes Apple's bytes") {
    const fs::path dir = CasesDir("WindowRecipe");
    if (dir.empty()) {
        Unverified() << "NOT VERIFIED: GlassierReferences/DesignLibrary/WindowRecipe is absent\n";
        return;
    }
    int cases = 0;
    for (const fs::directory_entry& entry : fs::directory_iterator(dir)) {
        const fs::path folder = entry.path();
        if (!fs::exists(folder / "04-DisableUncessaryLayers.mask.bin")) continue;
        INFO(folder.filename().string());
        ++cases;
        ParametersContext context{};
        alignas(8) std::uint8_t features[64] = {};
        features[16] = 1;
        const Bytes contextBytes = ReadAll(folder / "context.bin");
        std::memcpy(context.Bytes, contextBytes.data(), sizeof context.Bytes);
        const std::uint64_t address = std::bit_cast<std::uintptr_t>(&features[0]);
        std::memcpy(context.Bytes + 256, &address, 8);
        Seams seams;
        Spec spec{};
        std::memcpy(spec.Bytes, ReadAll(folder / "00-GlassWindowActiveShadow.in.bin").data(), SpecSize);
        GlassWindowActiveShadow(spec, context, seams);
        CHECK(Differences("shadow", spec.Bytes, ReadAll(folder / "00-GlassWindowActiveShadow.out.bin"), ReadAll(folder / "00-GlassWindowActiveShadow.mask.bin")) == 0);
        Parameters result{};
        CHECK(WindowRecipeParameters(context, result, seams));
        Bytes mask = ReadAll(folder / "04-DisableUncessaryLayers.mask.bin");
        for (const char* step : {"02-SpecToParameters", "03-ApplyPostProcessing"}) {
            const Bytes other = ReadAll(folder / (std::string(step) + ".mask.bin"));
            for (std::size_t i = 0; i < mask.size(); ++i) mask[i] &= other[i];
        }
        CHECK(Differences(folder.filename().string() + " whole", result.Bytes, ReadAll(folder / "04-DisableUncessaryLayers.out.bin"), mask) == 0);
    }
    CHECK(cases > 0);
    std::cout << "WindowRecipe: " << cases << " contexts\n";
}

TEST_CASE("ClearRecipe and ControlCenterRecipe write Apple's bytes") {
    const fs::path dir = CasesDir("ClearRecipe");
    if (dir.empty()) {
        Unverified() << "NOT VERIFIED: GlassierReferences/DesignLibrary/ClearRecipe is absent\n";
        return;
    }
    int cases = 0;
    for (const fs::directory_entry& entry : fs::directory_iterator(dir)) {
        const fs::path folder = entry.path();
        const std::string name = folder.filename().string();
        const bool controlCenter = name.starts_with("ControlCenter");
        const std::string last = controlCenter ? "07-DisableUncessaryLayers" : "06-DisableUncessaryLayers";
        if (!fs::exists(folder / (last + ".mask.bin"))) {
            Unverified() << "NOT VERIFIED: " << name << " has no judged steps\n";
            continue;
        }
        INFO(name);
        ++cases;
        ParametersContext context{};
        alignas(8) std::uint8_t features[64] = {};
        features[16] = 1;
        std::memcpy(context.Bytes, ReadAll(folder / "context.bin").data(), sizeof context.Bytes);
        const std::uint64_t address = std::bit_cast<std::uintptr_t>(&features[0]);
        std::memcpy(context.Bytes + 256, &address, 8);
        Seams seams;
        Bytes all;   // what every step on the Parameters defines
        for (const fs::directory_entry& file : fs::directory_iterator(folder)) {
            const std::string fileName = file.path().filename().string();
            if (!fileName.ends_with(".out.bin")) continue;
            const std::string stem = fileName.substr(0, fileName.size() - 8), step = stem.substr(3);
            const Bytes in = ReadAll(folder / (stem + ".in.bin")), out = ReadAll(file.path());
            Bytes mask = ReadAll(folder / (stem + ".mask.bin"));
            Spec spec{};
            Parameters parameters{};
            const bool toSpec = out.size() == SpecSize, onSpec = toSpec || step == "SpecToParameters";
            std::memcpy(onSpec ? spec.Bytes : parameters.Bytes, in.data(), onSpec ? SpecSize : ParametersSize);
            if (step == "BaseSpec") BaseSpec(spec, context, seams);
            else if (step == "ClearSpecModifier") ClearSpecModifier(spec, context, seams);
            else if (step == "IdiomModifier") ControlCenterIdiomModifier(spec, context, seams);
            else if (step == "ClearDiffusionAmount") ClearDiffusionAmount(spec, context, seams);
            else if (step == "SpecToParameters") CHECK(GlassSpecToParameters(spec, context, parameters));
            else if (step == "ApplyPostProcessing") ApplyPostProcessing(parameters, context, seams);
            else if (step == "ApplyLegacySubvariant") ApplyLegacySubvariant(parameters, context, seams);
            else if (step == "DisableUncessaryLayers") DisableUncessaryLayers(parameters, context, seams);
            else FAIL("unknown step " << step);
            if (step == "BaseSpec" || step == "ClearSpecModifier") {
                // The key and fill heights are constants: past their first double, Apple's frame's leftovers (TestGlassRegularRecipe).
                for (const std::size_t number : {760u + 24u, 760u + 88u})
                    for (std::size_t i = number + 8; i < number + 57; ++i) mask[i] = 0;
                // So is the padding of the Highlights: after the fill's opacity (a float at 16) and after the key height (its kind at 81).
                for (const std::size_t i : {780u, 781u, 782u, 783u, 842u, 843u, 844u, 845u, 846u, 847u}) mask[i] = 0;
            }
            CHECK_MESSAGE(Differences(name + " " + stem, toSpec ? spec.Bytes : parameters.Bytes, out, mask) == 0, stem);
            if (!toSpec) {
                all.resize(mask.size(), 1);
                for (std::size_t i = 0; i < mask.size(); ++i) all[i] &= mask[i];
            }
        }
        Parameters result{};
        CHECK(ClearRecipeParameters(context, controlCenter, result, seams));
        CHECK(Differences(name + " whole", result.Bytes, ReadAll(folder / (last + ".out.bin")), all) == 0);
    }
    CHECK(cases > 0);
    std::cout << "ClearRecipe: " << cases << " contexts\n";
}
