// QuartzCore's gaussianBlur plan (Material/Blur/GaussianBlur.h, 26B131): narrowBlurParameters and blur_downsample_alignment
// against the records Apple's functions wrote, run by re judge (Glassier-Evidence Tools/Glass/GaussianBlurCases.py writes
// GlassierReferences/QuartzCore/GaussianBlur/NarrowBlurParameters.txt and BlurDownsampleAlignment.txt), and the plan for radii
// of 0 to 10 points at 1x and 2x against the table of Notes/QuartzCore/GaussianBlur26B131.md. Without the cases the judged
// comparisons print NOT VERIFIED and fail.
//
// Then the whole blur on the GPU (GlassDraw::DrawGaussianBlur) for radii of 0 to 10 points at 1x and 2x over a 128 x 96
// synthetic source, against the assembled reference: with GLASSIER_GAUSSIAN_BLUR_CASES set to a folder the test writes each
// case's passes there (passes.txt: the padded source and, per pass, its kernel, grid, per-pixel texture coordinates and
// encoded buffers; glassier.bin is Glassier's result, to look at the two side by side), and GaussianBlurCases.py --whole runs
// them through Apple's kernels in that order, each on Apple's own result for what it reads, into
// GlassierReferences/QuartzCore/GaussianBlur/Whole/<case>/. The result is compared per pixel with the design's limits (1.5e-2
// scaled, 5e-5 signed mean over the pixels the blur reaches). The destination is RGBA16Float, so the comparison is of the
// passes and not of an 8-bit rounding; the band around the source is wide, so the GPU filter's 8-bit sub-texel positions
// (which move each narrow pass by up to 1/512 texel) do not carry the blur's mass across the surface's edge as a bias.
#include "Material/Blur/GaussianBlur.h"
#include "../ReferenceGpu.h"
#include "../Reference/GlassDrivers.h"
#include <Glassier/Render/GpuDevice.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>
#include "../AppleResources.h"
#include "../Unverified.h"
#include "../Support.h"

using namespace Glassier::Material::Blur;

namespace {

std::filesystem::path BlurCases(const char* name) {
    return AppleResource(std::filesystem::path("QuartzCore/GaussianBlur") / name);
}

} // namespace

TEST_CASE("NarrowBlurParameters writes the offsets and weights Apple's narrowBlurParameters writes") {
    const auto file = BlurCases("NarrowBlurParameters.txt");
    if (file.empty()) {
        Unverified() << "NOT VERIFIED: no GlassierReferences/QuartzCore/GaussianBlur/NarrowBlurParameters.txt\n";
        return;
    }
    std::ifstream stream(file);
    std::string line;
    int cases = 0, differing = 0;
    while (std::getline(stream, line)) {
        if (line.empty()) continue;
        std::istringstream words(line);
        std::string bits, offsetsHex, weightsHex;
        int width = 0, horizontal = 0;
        words >> bits >> width >> horizontal >> offsetsHex >> weightsHex;
        const float variance = std::bit_cast<float>(std::uint32_t(std::stoul(bits, nullptr, 16)));
        float offsets[16] = {};
        float weights[8] = {};
        NarrowBlurParameters(variance, width, horizontal != 0, offsets, weights);
        const std::vector<std::uint8_t> appleOffsets = FromHex(offsetsHex);
        const std::vector<std::uint8_t> appleWeights = FromHex(weightsHex);
        REQUIRE(appleOffsets.size() == sizeof offsets);
        REQUIRE(appleWeights.size() == sizeof weights);
        const bool same = std::memcmp(appleOffsets.data(), offsets, sizeof offsets) == 0 &&
                          std::memcmp(appleWeights.data(), weights, sizeof weights) == 0;
        if (!same && differing++ < 4) std::cout << "narrowBlurParameters differs: " << line << "\n";
        ++cases;
    }
    std::cout << "narrowBlurParameters: " << cases << " cases, " << differing << " differing\n";
    CHECK(cases > 0);
    CHECK(differing == 0);
}

TEST_CASE("BlurDownsampleAlignment answers what Apple's blur_downsample_alignment answers") {
    const auto file = BlurCases("BlurDownsampleAlignment.txt");
    if (file.empty()) {
        Unverified() << "NOT VERIFIED: no GlassierReferences/QuartzCore/GaussianBlur/BlurDownsampleAlignment.txt\n";
        return;
    }
    std::ifstream stream(file);
    std::string line;
    int cases = 0;
    while (std::getline(stream, line)) {
        if (line.empty()) continue;
        std::istringstream words(line);
        std::string bits;
        int fixed = 0;
        std::int64_t apple = 0;
        words >> bits >> fixed >> apple;
        const double variance = std::bit_cast<double>(std::uint64_t(std::stoull(bits, nullptr, 16)));
        INFO(line);
        CHECK(BlurDownsampleAlignment(variance, fixed != 0) == apple);
        ++cases;
    }
    CHECK(cases > 0);
}

TEST_CASE("PlanGaussianBlur: the passes of Notes/QuartzCore/GaussianBlur26B131.md's table, sigma 0.25 to 20 pixels") {
    struct Row {
        float sigma;
        int factor;          // the downsample, 1 for none
        double variance;     // the pass's variance (both axes)
        int width;           // the narrow kernel's, 0 for the single pass
    };
    const Row rows[] = {
        {0.25f, 1, 0.0625, 0},     {0.5f, 1, 0.25, 0},         {1.0f, 1, 1.0, 7},          {2.0f, 1, 4.0, 15},
        {3.0f, 1, 9.0, 19},        {4.0f, 2, 3.234375, 11},    {5.0f, 2, 5.484375, 15},    {6.0f, 4, 1.777344, 11},
        {7.0f, 4, 2.589844, 11},   {8.0f, 4, 3.527344, 11},    {9.0f, 4, 4.589844, 15},    {10.0f, 4, 5.777344, 15},
        {12.0f, 4, 8.527344, 19},  {14.0f, 4, 11.777344, 23},  {16.0f, 4, 15.527344, 23},  {18.0f, 4, 19.777344, 27},
        {20.0f, 4, 24.527344, 27},
    };
    for (const Row& row : rows) {
        INFO("sigma " << row.sigma);
        const GaussianBlurPlan plan = PlanGaussianBlur(row.sigma, row.sigma);
        CHECK(plan.seams.empty());
        CHECK(plan.factorX == row.factor);
        CHECK(plan.factorY == row.factor);
        std::size_t at = 0;
        if (row.factor == 4) {
            REQUIRE(plan.steps.size() > at);
            CHECK(plan.steps[at].kind == GaussianBlurStep::Kind::DownsampleBox4);
            ++at;
        } else if (row.factor == 2) {
            REQUIRE(plan.steps.size() > at);
            CHECK(plan.steps[at].kind == GaussianBlurStep::Kind::DownsampleBox2);
            CHECK(plan.steps[at].factorX == 2);
            CHECK(plan.steps[at].factorY == 2);
            ++at;
        }
        if (row.width == 0) {
            REQUIRE(plan.steps.size() == at + 1);
            CHECK(plan.steps[at].kind == GaussianBlurStep::Kind::SinglePassBlur);
            CHECK(plan.steps[at].varianceX == doctest::Approx(row.variance).epsilon(1e-6));
            CHECK(plan.steps[at].varianceY == doctest::Approx(row.variance).epsilon(1e-6));
        } else {
            REQUIRE(plan.steps.size() == at + 2);
            for (const bool horizontal : {true, false}) {
                const GaussianBlurStep& step = plan.steps[at++];
                CHECK(step.kind == GaussianBlurStep::Kind::NarrowBlur);
                CHECK(step.horizontal == horizontal);
                CHECK(step.width == row.width);
                CHECK(step.variance == doctest::Approx(row.variance).epsilon(1e-6));
            }
        }
    }
    // A radius of 0: the variance 0, the single pass with its taps on the pixel.
    const GaussianBlurPlan none = PlanGaussianBlur(0.0f, 0.0f);
    REQUIRE(none.steps.size() == 1);
    CHECK(none.steps[0].kind == GaussianBlurStep::Kind::SinglePassBlur);
    float offsets[8];
    SinglePassBlurOffsets(0.0f, 0.0f, 0.1f, 0.1f, offsets);
    for (const float o : offsets) CHECK(o == 0.0f);
}

namespace {

namespace fs = std::filesystem;
using Glassier::Platform::GlassDraw;
using Glassier::Platform::GlassDrawRecord;
using Glassier::Platform::GlassSurface;

constexpr int kSourceWidth = 128;
constexpr int kSourceHeight = 96;

// The source: a premultiplied pattern inside an opaque-to-translucent rectangle, transparent around it, so the blur's
// edges fade into the transparent band around it, which is wide enough (40 and 32 pixels, two sigmas of the widest blur)
// that little of the blur leaves the surface.
std::vector<float> SourcePixels() {
    std::vector<float> rgba(static_cast<std::size_t>(kSourceWidth) * kSourceHeight * 4, 0.0f);
    for (int y = 0; y < kSourceHeight; ++y)
        for (int x = 0; x < kSourceWidth; ++x) {
            if (x < 40 || x >= 88 || y < 32 || y >= 64) continue;
            const float a = 0.55f + 0.45f * static_cast<float>((x / 6 + y / 5) % 2);
            float* p = &rgba[4 * (static_cast<std::size_t>(y) * kSourceWidth + static_cast<std::size_t>(x))];
            p[0] = a * (0.5f + 0.5f * std::sin(static_cast<float>(x) * 0.7f));
            p[1] = a * (0.5f + 0.5f * std::cos(static_cast<float>(y) * 0.9f));
            p[2] = a * static_cast<float>((x * 3 + y * 5) % 11) / 10.0f;
            p[3] = a;
        }
    return rgba;
}

// An FNV-1a hash of bytes, continued from `hash`.
std::uint64_t Fnv(std::uint64_t hash, const void* data, std::size_t size) {
    const auto* bytes = static_cast<const std::uint8_t*>(data);
    for (std::size_t i = 0; i < size; ++i) hash = (hash ^ bytes[i]) * 0x100000001B3ull;
    return hash;
}

void WriteBytes(const fs::path& path, const void* data, std::size_t size) {
    std::ofstream(path, std::ios::binary).write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
}

// The oracle's kernel of a pass: Apple's for the blur's kernels, the bilinear copy for the uber copy.
std::string PassKernel(std::uint8_t function) {
    if (function == kTextureFunctionBlurCopy) return "copy";
    if (function == kTextureFunctionDownsample4) return "downsample_4_frag_lph";
    if (function == kTextureFunctionSinglePassBlur) return "single_pass_blur_3_lph";
    if (function >= kTextureFunctionNarrowBlur7 && function <= kTextureFunctionNarrowBlur27)
        return "narrow_blur_" + std::to_string(7 + 4 * (function - kTextureFunctionNarrowBlur7)) + "_frag_lph";
    return {};
}

// A pass's per-pixel texture coordinates: its quad covers the whole target, so the coordinate at a pixel's centre is the
// first texture coordinate interpolated between the quad's corners and scaled by the texture matrix.
std::vector<float> PassCoordinates(const GlassDrawRecord& d) {
    std::vector<float> values(static_cast<std::size_t>(d.levelWidth) * d.levelHeight * 2);
    const auto& v0 = d.vertices[0];
    const auto& v2 = d.vertices[2];
    for (std::uint32_t y = 0; y < d.levelHeight; ++y)
        for (std::uint32_t x = 0; x < d.levelWidth; ++x) {
            const float px = static_cast<float>(d.surfaceX) + static_cast<float>(x) + 0.5f;
            const float py = static_cast<float>(d.surfaceY) + static_cast<float>(y) + 0.5f;
            const float s = v0.s0 + (px - v0.x) / (v2.x - v0.x) * (v2.s0 - v0.s0);
            const float t = v0.t0 + (py - v0.y) / (v2.y - v0.y) * (v2.t0 - v0.t0);
            const std::size_t at = 2 * (static_cast<std::size_t>(y) * d.levelWidth + x);
            values[at] = d.textureMatrix[0] * s + d.textureMatrix[2];
            values[at + 1] = d.textureMatrix[1] * t + d.textureMatrix[3];
        }
    return values;
}

fs::path WholeFolder(const std::string& name) {
    return AppleResource(std::filesystem::path("QuartzCore/GaussianBlur/Whole") / name / "manifest.txt").parent_path();
}

} // namespace

TEST_CASE("DrawGaussianBlur: radii 0 to 10 points at 1x and 2x against Apple's kernels run in the plan's order") {
    std::string error;
    auto gpu = Glassier::Platform::GpuDevice::Create(nullptr, &error);
    if (!gpu) {
        Unverified() << "NOT VERIFIED: no GPU device (" << error << ")\n";
        return;
    }
    auto draw = GlassDraw::Create(gpu, &error);
    REQUIRE_MESSAGE(draw != nullptr, error);
    // An RGBA16Float destination (Metal 115): the source and the result hold half values, so the comparison is of the passes,
    // not of an 8-bit rounding of their result.
    draw->Context().SetDestinationFormat(Glassier::Render::PixelFormat::Rgba16Float);
    std::vector<float> pixels = SourcePixels();
    GlassSurface* source = draw->Upload(kSourceWidth, kSourceHeight, pixels, &error);
    REQUIRE_MESSAGE(source != nullptr, error);
    GlassDraw::AsStored(source->format, pixels);
    const int pad = GlassDraw::kGaussianBlurPad;
    const char* cases = std::getenv("GLASSIER_GAUSSIAN_BLUR_CASES");
    int verified = 0, missing = 0;
    for (const int scale : {1, 2}) {
        for (int radius = 0; radius <= 10; ++radius) {
            const std::string name = "Radius" + std::to_string(radius) + "Scale" + std::to_string(scale);
            INFO(name);
            GlassSurface* result = draw->DrawGaussianBlur(source, static_cast<float>(radius), static_cast<float>(scale), &error);
            REQUIRE_MESSAGE(result != nullptr, error);
            CHECK(draw->GaussianBlurSeams().empty());
            const std::vector<GlassDrawRecord> draws = draw->Draws();
            std::vector<float> gpuResult;
            REQUIRE(draw->ReadBack(result, 0, gpuResult, &error));
            draw->Release(result);
            REQUIRE(draws.size() >= 3);
            CHECK(draws.front().textureFunction == kTextureFunctionBlurCopy);
            CHECK(draws.back().textureFunction == kTextureFunctionBlurCopy);

            // The padded source as the copy leaves it: the source's stored texels inside a transparent pad.
            const GlassDrawRecord& first = draws[1];
            const int paddedWidth = static_cast<int>(draws.front().levelWidth);
            const int paddedHeight = static_cast<int>(draws.front().levelHeight);
            std::vector<float> padded(static_cast<std::size_t>(paddedWidth) * static_cast<std::size_t>(paddedHeight) * 4, 0.0f);
            for (int y = 0; y < kSourceHeight; ++y)
                for (int x = 0; x < kSourceWidth; ++x)
                    for (int k = 0; k < 4; ++k)
                        padded[4 * (static_cast<std::size_t>(y + pad) * static_cast<std::size_t>(paddedWidth) +
                                    static_cast<std::size_t>(x + pad)) + static_cast<std::size_t>(k)] =
                            pixels[4 * (static_cast<std::size_t>(y) * kSourceWidth + static_cast<std::size_t>(x)) +
                                   static_cast<std::size_t>(k)];
            CHECK(first.levelWidth > 0);
            std::uint64_t hash = Fnv(0xCBF29CE484222325ull, padded.data(), padded.size() * 4);
            std::vector<std::vector<float>> coordinates;
            for (std::size_t i = 1; i < draws.size(); ++i) {
                const GlassDrawRecord& d = draws[i];
                REQUIRE(!PassKernel(d.textureFunction).empty());
                coordinates.push_back(PassCoordinates(d));
                hash = Fnv(hash, PassKernel(d.textureFunction).data(), PassKernel(d.textureFunction).size());
                hash = Fnv(hash, coordinates.back().data(), coordinates.back().size() * 4);
                hash = Fnv(hash, d.uniforms.data(), d.uniforms.size());
                hash = Fnv(hash, &d.edrScale, 2);
            }
            char hex[17];
            std::snprintf(hex, sizeof hex, "%016llx", static_cast<unsigned long long>(hash));
            if (cases != nullptr) {
                const fs::path folder = fs::path(cases) / name;
                fs::create_directories(folder);
                WriteBytes(folder / "source.bin", padded.data(), padded.size() * 4);
                WriteBytes(folder / "glassier.bin", gpuResult.data(), gpuResult.size() * 4);
                std::ofstream list(folder / "passes.txt");
                list << "inputs " << hex << "\n";
                list << "source " << paddedWidth << " " << paddedHeight << " source.bin\n";
                list << "final rgba16float\n";
                std::string previous = "source";
                for (std::size_t i = 1; i < draws.size(); ++i) {
                    const GlassDrawRecord& d = draws[i];
                    const std::string pass = "pass" + std::to_string(i);
                    fs::create_directories(folder / pass);
                    const std::vector<float>& c = coordinates[i - 1];
                    WriteBytes(folder / pass / "inputs.bin", c.data(), c.size() * 4);
                    std::ofstream manifest(folder / pass / "pass.txt");
                    manifest << "kernel " << PassKernel(d.textureFunction) << "\n";
                    manifest << "grid " << d.levelWidth << " " << d.levelHeight << "\n";
                    manifest << "inputs inputs.bin\n";
                    if (d.textureFunction != kTextureFunctionBlurCopy) {
                        WriteBytes(folder / pass / "u.bin", d.uniforms.data(), d.uniforms.size());
                        WriteBytes(folder / pass / "edr_scale.bin", &d.edrScale, 2);
                        manifest << "buffer u u.bin\n";
                        manifest << "buffer edr_scale edr_scale.bin\n";
                    }
                    manifest << "texture " << previous << "\n";
                    list << "pass " << pass << "\n";
                    previous = pass;
                }
            }

            const fs::path apple = WholeFolder(name);
            std::string manifest;
            if (!apple.empty()) std::getline(std::ifstream(apple / "manifest.txt"), manifest);
            if (manifest != std::string("inputs ") + hex) {
                ++missing;
                continue;
            }
            const std::vector<float> expected = ReadFloats(apple / "result.bin");
            REQUIRE(expected.size() == gpuResult.size());
            // Every channel of the pixels the blur reaches (Apple's or Glassier's alpha not 0); the transparent rest is
            // compared for the worst error only, so it does not thin the mean.
            double worst = 0.0, sum = 0.0;
            std::size_t count = 0;
            for (std::size_t i = 0; i < expected.size(); ++i) {
                const double diff = (static_cast<double>(gpuResult[i]) - expected[i]) / std::max(1.0, std::abs(static_cast<double>(expected[i])));
                worst = std::max(worst, std::abs(diff));
                const std::size_t alpha = i / 4 * 4 + 3;
                if (expected[alpha] == 0.0f && gpuResult[alpha] == 0.0f) continue;
                sum += diff;
                ++count;
            }
            const double bias = count == 0 ? 0.0 : sum / static_cast<double>(count);
            std::cout << "Gaussian blur " << name << ": " << draws.size() - 2 << " passes, " << count / 4
                      << " pixels reached, worst " << worst << ", signed mean " << bias << "\n";
            CHECK(worst <= 1.5e-2);
            if (Glassier::Tests::OnReferenceGpu()) CHECK(std::abs(bias) <= 5e-5);
            ++verified;
        }
    }
    draw->Release(source);
    if (missing > 0)
        Unverified() << "NOT VERIFIED: " << missing << " Gaussian blurs against Apple's kernels (no GlassierReferences/QuartzCore/"
                  << "GaussianBlur/Whole for their inputs; GLASSIER_GAUSSIAN_BLUR_CASES and GaussianBlurCases.py --whole make "
                  << "them)\n";
    CHECK(verified + missing == 22);
    CHECK(draw->AtRest());
    std::cout << "validation errors " << Glassier::Platform::GetValidationCounts().errors << "\n";
    CHECK(Glassier::Platform::GetValidationCounts().errors == 0);
}

TEST_CASE("PlanGaussianBlur: a sigma over 20 starts with the 8 by 8 box, the variance over 64 less 0.140625") {
    const GaussianBlurPlan plan = PlanGaussianBlur(24.0f, 24.0f);
    CHECK(plan.seams.empty());
    CHECK(plan.factorX == 8);
    REQUIRE(plan.steps.size() == 3);
    CHECK(plan.steps[0].kind == GaussianBlurStep::Kind::DownsampleBox8);
    CHECK(plan.steps[1].variance == doctest::Approx(576.0 / 64.0 - 0.140625));
    float offsets[8];
    DownsampleBox8Offsets(0.25f, 0.5f, offsets);
    const float want[8] = {0.25f, 0.5f, 0.25f, 1.5f, 0.75f, 0.5f, 0.75f, 1.5f};
    for (int i = 0; i < 8; ++i) CHECK(offsets[i] == want[i]);
}
