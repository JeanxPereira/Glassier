// The title bar's sharing-form button: its frame, content shape, body bitmap and press (SharingButton.h). Its painting lives
// with the traffic lights' blend operators (TrafficLights.cpp).
#include <Glassier/Asset/Catalog.h>
#include <Glassier/Asset/Locations.h>
#include <Glassier/Window/SharingButton.h>

#include "Material/ImageOps.h"
#include <Glassier/Window/Metrics.h>

#include <algorithm>
#include <cmath>
#include <filesystem>

namespace Glassier::Window {

namespace {

//@re D SwiftUICore FluidSpringAnimation.function.getter
constexpr Runtime::SpringParameters PressFadeSpring{0.5, 1.0};

} // namespace

//@own: after the zoom button at the traffic lights' spacing, centred on their row (no client of the variant in the corpus)
Rect SharingButtonFrame(const TitlebarToolbar& toolbar) {
    const Rect zoom = TrafficLightFrames(toolbar)[2];
    const double centreY = zoom.y + zoom.height / 2.0;
    return {toolbar.mirroredIn > 0.0 ? zoom.x - TrafficLightSpacing - SharingButtonWidth : zoom.x + zoom.width + TrafficLightSpacing, centreY - SharingButtonHeight / 2.0, SharingButtonWidth, SharingButtonHeight};
}

//@re D DesignLibrary sub_195E39790
Rect SharingBodyFrame(const TitlebarToolbar& toolbar) {
    const Rect frame = SharingButtonFrame(toolbar);
    return {frame.x - (SharingBodyWidth - frame.width) / 2.0, frame.y - (SharingBodyHeight - frame.height) / 2.0, SharingBodyWidth, SharingBodyHeight};
}

// The circular capsule, as the press capsule is drawn (TrafficLights.cpp): the continuous capsule's curve is not read.
//@re D DesignLibrary sub_195E39790
bool SharingButtonHit(Point point, const TitlebarToolbar& toolbar) {
    const Rect f = SharingButtonFrame(toolbar);
    const double radius = f.height / 2.0;
    const double dx = std::max(0.0, std::abs(point.x - (f.x + f.width / 2.0)) - (f.width / 2.0 - radius));
    const double dy = std::abs(point.y - (f.y + f.height / 2.0));
    return dx * dx + dy * dy <= radius * radius;
}

//@own: loads WindowControlBodies/Sharing of the appearance from DesignLibrary's catalog, resampled at scales other than 1 and 2
bool LoadSharingBody(const std::wstring& appleDir, Appearance appearance, double scale, Image* out, std::string* error) {
    const int assetScale = scale == 1.0 ? 1 : 2;
    std::string why;
    const Asset::Catalog* catalog = Asset::SharedCatalog(Asset::DesignLibraryCatalog(appleDir), &why);
    Image image = catalog != nullptr ? Asset::FacetImage(*catalog, "WindowControlBodies/Sharing", appearance == Appearance::Dark ? 1 : 0, std::uint16_t(assetScale), &why) : Image{};
    const int w = static_cast<int>(SharingBodyWidth) * assetScale, h = static_cast<int>(SharingBodyHeight) * assetScale;
    if (image.width != w || image.height != h) {
        if (error != nullptr) *error = "the sharing body WindowControlBodies/Sharing is missing or not " + std::to_string(w) + " x " + std::to_string(h) + (why.empty() ? "" : ": " + why);
        return false;
    }
    if (scale != 1.0 && scale != 2.0) image = ResizeBilinear(image, scale / 2.0);
    *out = std::move(image);
    return true;
}

//@own: idle, the press spring at rest at 0
SharingButtonController::SharingButtonController() : press_(PressFadeSpring, 0.0) {}

// A traffic light's tracking (TrafficLightsController.cpp, ApplyPressRule) for the one button.
//@re D AppKit -[NSControl _mouseDown:]
bool SharingButtonController::OnPointer(const Platform::PointerEvent& event) {
    using Type = Platform::PointerEvent::Type;
    const bool hit = SharingButtonHit(event.position, toolbar_);
    bool fired = false;
    consumed_ = false;
    switch (event.type) {
    case Type::Cancel: held_ = inside_ = false; break;
    case Type::Leave: inside_ = false; break;
    case Type::Down:
        if (event.button != 0) break;
        held_ = inside_ = hit;
        consumed_ = hit;
        break;
    case Type::Move:
        if (held_) inside_ = hit;
        break;
    case Type::Up:
        if (event.button != 0) break;
        fired = held_ && inside_;
        consumed_ = held_;
        held_ = inside_ = false;
        break;
    }
    // The press capsule turns on without animation and fades out with Animation.default (WindowControl.md, Press).
    if (Pressed()) press_.Jump(1.0);
    else press_.SetTarget(0.0);
    return fired;
}

//@own: moves the press spring on
void SharingButtonController::Advance(double seconds) { press_.Advance(seconds); }

//@own: the press capsule's opacity, clamped to a layer's range
float SharingButtonController::PressOpacity() const { return static_cast<float>(std::clamp(press_.Value(), 0.0, 1.0)); }

//@own: while the press spring moves
bool SharingButtonController::NeedsFrame() const { return !press_.Settled(); }

} // namespace Glassier::Window
