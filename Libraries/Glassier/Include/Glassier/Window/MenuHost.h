#pragma once

#include <Glassier/Components/LabelMeasure.h>
#include <Glassier/Components/Menu.h>
#include <Glassier/Components/MenuSession.h>
#include <Glassier/Window/WindowHost.h>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <tuple>
#include <vector>

// Menus over a window: each level of a MenuSession a popup of the host, its glass over the body and the menus under it as they were when
// it opened (seam MenuBackdropLive), its shadow the menu glass's own (GlassWindowActiveShadow) taken from that glass over white. All
// calls from the thread of Run.
namespace Glassier::Platform {

class MenuHost {
public:
    MenuHost(WindowHost& host, std::filesystem::path font, std::filesystem::path symbols);

    // Shows a menu; `perform` runs the chosen item's action and the request's `closed`, in the caller's lock when it has one. `measure`
    // outlives the menu. `base` is the level of its first popup: above 0 over popups that are open under it (a popover's).
    bool Show(Components::MenuRequest request, const Components::LabelMeasure& measure, Appearance appearance,
              std::function<void(const std::function<void()>&)> perform, std::string* error, std::size_t base = 0);
    // The modifiers held as it opened, or now: which of the alternates it shows.
    void Hold(Runtime::KeyModifiers held);
    bool Open() const { return session_ != nullptr; }
    // The open menus for a screen reader (MenuSession::Accessibility).
    std::vector<Runtime::AccessibilityNode> Accessibility(std::uint64_t space);
    // What is made on the popups' renderers, given back before they go (HostCallbacks::layersReleased).
    void Release();

private:
    // A level as it is on the screen.
    struct Shown {
        std::uint64_t id = 0, version = 0;
        Rect frame{};
        Image behind;
        std::string key;
        Rect room{};     // where it may grow
        Rect column{};   // what `screen` is of
        Image screen;    // the screen behind it when it came, empty when the body is all there is
    };
    bool Shadow(std::size_t level, Size menu, double scale, ShadowImage* out, std::string* error);
    bool ShowLevel(std::size_t level, std::string* error);
    // The windows brought to the session, its next time asked for, its end carried out.
    bool Sync(std::string* error);
    void Follow();
    void Close(double fade);

    WindowHost& host_;
    std::filesystem::path font_, symbols_;
    std::vector<std::unique_ptr<Components::MenuLayers>> layers_;   // by level
    std::shared_ptr<Components::MenuSession> session_;
    std::size_t base_ = 0;
    std::vector<Shown> shown_;
    std::function<void(const std::function<void()>&)> perform_;
    Image body_;
    Appearance appearance_ = Appearance::Light;
    std::uint64_t pictures_ = 0;
    // By appearance, scale and the reference menu's size in pixels.
    std::map<std::tuple<bool, double, int, int>, ShadowImage> shadows_;
};

} // namespace Glassier::Platform
