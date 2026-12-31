#include <GlassierApp/AppearancePhoto.h>

#include <Glassier/Asset/Catalog.h>
#include <Glassier/Asset/Locations.h>
#include <Glassier/Platform/ImageIo.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <vector>

namespace Glassier::App {

namespace {

// Display P3's numbers as sRGB's, which has the same curve: through light, by the two spaces' primaries; what sRGB has no room for is cut.
void FromDisplayP3(Image* image) {
    const auto light = [](float v) { return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); };
    const auto coded = [](float v) { return v <= 0.0031308f ? v * 12.92f : 1.055f * std::pow(v, 1.0f / 2.4f) - 0.055f; };
    std::vector<float> table(256);
    for (std::size_t i = 0; i < table.size(); ++i) table[i] = light(static_cast<float>(i) / 255.0f);
    for (std::size_t i = 0; i + 4 <= image->rgba.size(); i += 4) {
        float* const c = image->rgba.data() + i;   // opaque: a photograph, 8 bits a channel
        const auto of = [&](std::size_t channel) { return table[static_cast<std::size_t>(std::lround(std::clamp(c[channel], 0.0f, 1.0f) * 255.0f))]; };
        const float r = of(0), g = of(1), b = of(2);
        const float made[3] = {1.2249401f * r - 0.2249404f * g, -0.0420569f * r + 1.0420571f * g, -0.0196376f * r - 0.0786361f * g + 1.0982735f * b};
        for (std::size_t k = 0; k < 3; ++k) c[k] = coded(std::clamp(made[k], 0.0f, 1.0f));
    }
}

} // namespace

Image AppearancePhoto(const std::filesystem::path& assets, std::string_view name, int maxPixelSize, std::string* error) {
    const Asset::Catalog* const catalog = Asset::SharedCatalog(Asset::AppearancePreferences(assets) / "Versions/A/Resources/Assets.car", error);
    if (catalog == nullptr) return {};
    if (name == "rainbow") return Asset::FacetImage(*catalog, name, 0, 1, error);
    std::optional<std::vector<Asset::Attribute>> attributes = catalog->Facet(name);
    if (attributes) attributes->push_back({Asset::kScale, 1});
    const std::optional<Asset::Bytes> value = attributes ? catalog->Rendition(*attributes) : std::nullopt;
    if (!value) {
        if (error != nullptr) *error = "Appearance settings have no photograph named " + std::string(name);
        return {};
    }
    const std::optional<Asset::Csi> csi = Asset::ParseCsi(*value, error);
    std::vector<std::uint8_t> file;
    if (!csi || !Asset::VectorGlyphData(*csi, &file, error)) return {};   // a HEIF file, behind the same header as a glyph's document
    Image image = LoadImageBytes(file, maxPixelSize, error);
    FromDisplayP3(&image);
    return image;
}

} // namespace Glassier::App
