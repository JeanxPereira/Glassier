#pragma once

// An icon's drawing as a list of steps for the graphics card: whole images of the icon's size (sheets), taken and given back as it goes on, so
// that the card holds no more of them than are in use at once. Nothing runs before Run.

#include "Icon/VectorArt.h"

#include <Glassier/Icon/IconScene.h>
#include <Glassier/Render/Context.h>

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace Glassier::Icon {

using Row = std::array<float, 4>;

class PaintSteps {
public:
    // An image in use; given back when the holder goes.
    class Sheet {
    public:
        Sheet() = default;
        Sheet(PaintSteps* of, int at) : of_(of), at_(at) {}
        Sheet(Sheet&& other) noexcept;
        Sheet& operator=(Sheet&& other) noexcept;
        ~Sheet();
        int At() const { return at_; }
        explicit operator bool() const { return of_ != nullptr; }

    private:
        PaintSteps* of_ = nullptr;
        int at_ = -1;
    };

    // What a shape is filled with, in pixels.
    struct Paint {
        enum Kind : std::uint32_t { Solid, Linear, Radial, Picture } kind = Solid;
        Color color{0, 0, 0, 1};
        Row across{}, down{};          // a pixel's place in the paint
        std::uint32_t ramp{}, pieces{}, spread{};
        Render::BufferRange picture{};
    };

    explicit PaintSteps(int side) : side_(side) {}
    int Side() const { return side_; }

    Sheet Take();           // what it holds is not known
    Sheet Clear();          // nothing on it
    std::uint32_t Add(std::span<const Row> rows);

    void Fill(const Sheet& to, Color premultiplied);
    void Shape(const Sheet& to, std::span<const Row> lines, bool evenOdd, const Paint& paint, double opacity);
    void Blend(const Sheet& to, const Sheet& from, IconBlend mode, double opacity, bool alphaAlone = false);
    void BlendClear(const Sheet& to, const Sheet& from, IconBlend mode, double opacity);
    void BlendMoved(const Sheet& to, const Sheet& from, IconBlend mode, double opacity, Point by, const Sheet* within);
    // By the other's alpha or luminance, and within a rectangle of pixels; either may be missing.
    void Mask(const Sheet& to, const Sheet* by, bool luminance, const std::array<Point, 2>* within);
    void Blur(const Sheet& to, const Sheet& from, double sigma, int reach, bool held);
    // The distance to the edge of what `of` covers; or the ring along it, as wide as `ring`.
    Sheet Field(const Sheet& of);
    Sheet Ring(const Sheet& of, double ring);
    void Stack(const Sheet& lower, const Sheet& upper, double reach, bool deeper);

    void Translucency(const Sheet& to, const Sheet& field, std::span<const Row> rows, std::uint32_t pieces);
    void Shadow(const Sheet& to, const Sheet& of, const Sheet* ring, bool black, double brightness);
    void Behind(const Sheet& to, const Sheet& seen, const Sheet& field);
    void Outside(const Sheet& to, const Sheet& before, const Sheet& shape);
    void Refract(const Sheet& to, const Sheet& field, double height, double scale);
    void Light(const Sheet& to, const Sheet& field, std::span<const Row> lights, bool plate, bool movesColor);
    void Glow(const Sheet& to, const Sheet& field, const Row& glow, const Row& within);
    void Tint(const Sheet& to, Color tint);
    // The pixels asked for: the icon alone, a clear one over its plate's glass, or an ordinary one over it.
    enum class Over : std::uint32_t { Nothing, ClearGlass, Glass };
    void Finish(const Sheet& icon, const Sheet* plate, Over over, Color behind, Color glass);

    bool Run(Render::Context& context, std::vector<std::uint8_t>& rgba, std::string* error);

private:
    enum class Kernel : std::uint8_t { Art, Blur, Field, Compose };
    static constexpr int kRows = -1, kPicture = -2;   // in place of a sheet
    struct Step {
        Kernel kernel{};
        std::array<int, 6> bound{kRows, kRows, kRows, kRows, kRows, kRows};
        Render::BufferRange picture{};
        std::array<std::uint32_t, 24> constants{};
        std::uint32_t across{}, down{};   // workgroups
    };
    struct Compose {
        std::uint32_t step{}, first{}, count{}, mode{}, flags{};
        double opacity = 1.0;
    };
    void AddCompose(const Compose& compose, int to, int from = kRows, int field = kRows, int finished = kRows);
    Sheet Nearest(const Sheet& of, Sheet& steps, std::uint32_t first);

    int side_;
    int sheets_ = 0, finished_ = -1;
    std::vector<int> free_;
    std::vector<Row> rows_;
    std::vector<Step> steps_;
    std::optional<std::uint32_t> table_;
};

} // namespace Glassier::Icon
