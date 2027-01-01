#pragma once

// An icon as Icon Composer's documents describe one: groups of layers over a plate, each group a piece of glass with its light, shadow,
// translucency and refraction. IconRendering draws it in six looks; IconPainter does the same on the graphics card.
//
// The canvas is a square of 1024 by 1024 points, whatever the picture's size; y goes down.

#include <Glassier/Types.h>

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace Glassier::Platform {
class GpuDevice;
}

namespace Glassier::Icon {

// A layer's picture: an SVG drawing, or a bitmap.
class IconArt {
public:
    // Null and *error when the file does not read. `displayP3`: the drawing's plain colours are Display P3's.
    static std::shared_ptr<const IconArt> Svg(std::string_view text, bool displayP3, std::string* error);
    static std::shared_ptr<const IconArt> Bitmap(std::span<const std::uint8_t> file, std::string* error);

    // Its size in points at a scale of 1.
    Size NaturalSize() const;
    // What of the drawing is left out, in words.
    const std::vector<std::string>& Notes() const;

    struct Impl;
    explicit IconArt(std::unique_ptr<Impl> impl);
    ~IconArt();
    const Impl& Read() const { return *impl_; }

private:
    std::unique_ptr<Impl> impl_;
};

// What a plate or a drawing's shapes are filled with. Colours are encoded sRGB, extended: a Display P3 colour goes past 0 and 1.
struct IconFill {
    enum class Kind : std::uint8_t { Solid, AutomaticGradient, LinearGradient, SystemLight, SystemDark };
    Kind kind = Kind::Solid;
    Color color{}, second{};
    Point start{0.0, 0.0}, end{0.0, 1.0};   // of the drawing's own square
};

// Core Graphics' numbers.
enum class IconBlend : std::uint8_t { Normal = 0, Multiply = 1, Screen = 2, Overlay = 3, Darken = 4, Lighten = 5, SoftLight = 8, HardLight = 9, PlusDarker = 26, PlusLighter = 27 };

// Where something is on the canvas: about its middle.
struct IconPlacement {
    double scale = 1.0, x{}, y{};
};

struct IconLayer {
    std::shared_ptr<const IconArt> art;
    std::optional<IconFill> fill;   // without one a drawing keeps its own colours; a bitmap always does
    bool glass = true;
    double opacity = 1.0;
    IconBlend blend = IconBlend::Normal;
    IconPlacement place;
};

struct IconGroup {
    enum class Specular : std::uint8_t { Off, Automatic, Inside, Outside };
    enum class Shadow : std::uint8_t { None, Automatic, LayerColor, Neutral };
    std::vector<IconLayer> layers;   // the first is on top
    double opacity = 1.0;
    IconBlend blend = IconBlend::Normal;
    IconPlacement place;
    Specular specular = Specular::Automatic;
    bool combined{};                 // lit as one piece, rather than each layer as its own
    Shadow shadow = Shadow::Automatic;
    double shadowOpacity{}, translucency{}, refraction{}, depth = 0.5;
    double blur{};                   // of what is behind the glass, from 0 to 1
};

struct IconScene {
    std::optional<IconFill> background;   // without one there is no plate
    bool circle{};                        // watchOS's plate
    std::vector<IconGroup> groups;        // the first is on top
};

enum class IconLook : std::uint8_t { Light, Dark, TintedLight, TintedDark, ClearLight, ClearDark };

struct IconRequest {
    int side = 512;                         // pixels
    IconLook look = IconLook::Light;
    bool year26{};                          // the glass of the systems of 26, rather than of 27
    Color behind{0.12f, 0.12f, 0.12f, 1};   // what a tinted or clear icon is over
    Color tint{1, 1, 1, 1};                 // of the dark tinted look; its alpha is how much of the icon's own colours stays
    bool whole{};                           // what of its layers lies outside the icon's own shape too
};

// Draws icons, on a context of its own over the device. One thread at a time.
class IconPainter {
public:
    static std::unique_ptr<IconPainter> Create(std::shared_ptr<Platform::GpuDevice> gpu, std::string* error);
    ~IconPainter();
    IconPainter(const IconPainter&) = delete;
    IconPainter& operator=(const IconPainter&) = delete;

    // The icon's pixels: R, G, B and A, straight, encoded sRGB. False and *error when the device failed.
    bool Paint(const IconScene& scene, const IconRequest& request, std::vector<std::uint8_t>& rgba, std::string* error);

    struct Impl;

private:
    explicit IconPainter(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

} // namespace Glassier::Icon
