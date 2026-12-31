#include <Glassier/Window/Content.h>

#include <cmath>

namespace Glassier::Window {

//@re D SwiftUICore CoreUIDefaultSystemColorDefinition.value(for:environment:)
Color PrimaryTextColor(Appearance appearance) {
    // labelColor in the catalog: black (Aqua) and white (DarkAqua), both at 0xd8 (SwiftUI\TemplateContent.md).
    constexpr float alpha = 216.0f / 255.0f;
    const float channel = appearance == Appearance::Light ? 0.0f : 1.0f;
    return {channel, channel, channel, alpha};
}

//@re D SwiftUICore NSAttributedString.MetricsCache.metrics(requestedSize:layoutMargins:wantsNumberOfLineFragments:context:)
Size TextSize(double advance, const TitleCell& cell, double scale) {
    // The metrics round both extents up to the pixel length p: ceil when p is 1.0, else p * ceil(extent / p).
    const double pixelLength = 1.0 / scale;
    const auto up = [pixelLength](double extent) {
        return pixelLength == 1.0 ? std::ceil(extent) : pixelLength * std::ceil(extent / pixelLength);
    };
    return {up(advance), up(cell.height)};
}

} // namespace Glassier::Window
