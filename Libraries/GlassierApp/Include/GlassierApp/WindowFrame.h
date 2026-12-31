#pragma once

// A window's frame around a program's content: its shadow, what its traffic lights and title are made from, and what its buttons do.
#include <Glassier/Asset/Locations.h>
#include <Glassier/Window/WindowHost.h>
#include <Glassier/Runtime/Timing.h>
#include <Glassier/Types.h>
#include <Glassier/Window/Frame.h>
#include <Glassier/Window/Metrics.h>
#include <Glassier/Window/TrafficLights.h>
#include <Glassier/Window/TrafficLightsController.h>
#include <Glassier/Window/Title.h>

#include <array>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include <Glassier/Material/WindowShadow.h>

namespace Glassier::App {

//@own: the frame input of a request: the active state from the host (O18)
inline Window::FrameInput FrameInputOf(const Platform::FrameRequest& request, Appearance appearance) {
    Window::FrameInput input{request.bodyWidthPx, request.bodyHeightPx, request.scale, appearance,
                             request.active ? ActiveState::Active : ActiveState::Inactive};
    input.fullScreen = request.fullScreen;
    return input;
}

//@own: the host's shadow callback: the shadow and the rim of a request; one that cannot be painted is named on stderr and the host fails the frame
inline Platform::ShadowImage PaintShadow(const Platform::FrameRequest& request, Appearance appearance) {
    std::string error;
    Window::FrameLayers layers;
    const Window::FrameInput input = FrameInputOf(request, appearance);
    if (!Window::PaintFrameShadow(input, layers, &error)) std::fprintf(stderr, "%s\n", error.c_str());
    Platform::ShadowImage image{std::move(layers.shadow), layers.marginPx};
    if (!input.fullScreen) {
        const Material::ShadowLayerProperties properties =
            Material::ShadowProperties(Material::ShadowRecordFor(appearance, input.state, request.scale), request.scale);
        image.borderAlpha = properties.borderAlpha, image.borderWidthPt = properties.borderWidth, image.borderWhite = properties.borderWhite;
    }
    return image;
}

// What the window's layers are made from, under an assets root: the traffic-light bitmaps and the title's
// renderer, each loaded on first use; a missing file is named in the error, never replaced by a placeholder.
class FrameAssets {
public:
    //@own: over an assets root
    explicit FrameAssets(std::wstring appleDir) : appleDir_(std::move(appleDir)) {}

    //@own: the traffic-light bitmaps of an appearance and scale, loaded on first use and again when either changes; null and *error on failure
    const Window::TrafficLightAssets* LightAssets(Appearance appearance, double scale, std::string* error, bool small = false, const Window::TrafficLightStyle& style = {}) {
        if (!haveAssets_ || loadedAppearance_ != appearance || loadedScale_ != scale || loadedSmall_ != small || assets_.style != style) {
            Window::TrafficLightAssets assets;
            if (!Window::LoadTrafficLightAssets(appleDir_, appearance, scale, &assets, error, small, style)) return nullptr;
            assets_ = std::move(assets);
            loadedAppearance_ = appearance;
            loadedScale_ = scale;
            loadedSmall_ = small;
            haveAssets_ = true;
        }
        return &assets_;
    }

    //@own: the title renderer of a title bar (the palette font for a utility window), its face owned by the thread that asks first; null and *error on failure
    Window::TitleRenderer* Titles(std::string* error, const Window::TitlebarToolbar& toolbar = {}) {
        if (!titleRenderer_) {
            // The face is owned here, on the thread that paints.
            const std::filesystem::path font = Glassier::Asset::SystemFont(appleDir_);
            if (!std::filesystem::exists(font)) {
                if (error != nullptr) *error = "NOT VERIFIED: missing " + font.string() + "; run ExtractApple from the repository root";
                return nullptr;
            }
            titleRenderer_ = Window::TitleRenderer::Create(font, error, toolbar);
        }
        return titleRenderer_.get();
    }

private:

    std::wstring appleDir_;
    std::unique_ptr<Window::TitleRenderer> titleRenderer_;
    Window::TrafficLightAssets assets_;
    bool haveAssets_ = false;
    Appearance loadedAppearance_ = Appearance::Light;
    double loadedScale_ = 0.0;
    bool loadedSmall_ = false;
};

//@own: the mapping of an action to the host, the Windows stand-in: close (the close transition, then the window is destroyed); minimize (also for minimize all, there is one window); toggling full screen to the host's full screen; zooming to the maximize toggle (O13)
inline void Execute(Window::Action action, Platform::WindowHost& host) {
    switch (action) {
    case Window::Action::Close: host.RequestClose(); break;
    case Window::Action::Minimize:
    case Window::Action::MinimizeAll: host.Minimize(); break;
    case Window::Action::ToggleFullScreen: host.ToggleFullScreen(); break;
    case Window::Action::Zoom: host.ToggleZoom(); break;
    case Window::Action::None: break;
    }
}

} // namespace Glassier::App
