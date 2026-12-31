// The settings window's check, for the surface Settings and Components share.
//   SettingsCheck --dump <png>: the settings window's content drawn with no window (GlassierApp/Dump.h: --do, --scale, --timing), --dark or
//       --light, --pane <name>. The stage is its first choices, not the user's.
//       --collapses gives the sidebar its button, as Components' has. --keys has Tab stop at every control.
//   SettingsCheck --components --dump <png>: Components' pages in it instead, --pane <title>.
//   SettingsCheck --alert --dump <png>: a sample of the system's alert instead, --progress <0 to 1>, --font <file>, --icon <png>, --inactive.
//   SettingsCheck --colors --dump <png>: the colour panel instead, on the picker of the preferences.
#include "Pages.h"

#include <GlassierApp/AlertWindow.h>
#include <GlassierApp/App.h>
#include <GlassierApp/ColorPanelWindow.h>
#include <GlassierApp/Dump.h>
#include <GlassierApp/SettingsSurface.h>

#include <Glassier/Asset/Locations.h>
#include <Glassier/Platform/ImageIo.h>

#include <cstdio>
#include <exception>
#include <memory>

static int Run(int argc, char** argv);

int main(int argc, char** argv) {
    try {
        return Run(argc, argv);
    } catch (const std::exception& error) {
        return std::fprintf(stderr, "SettingsCheck: %s\n", error.what()), 1;
    }
}

static int Run(int argc, char** argv) {
    using namespace Glassier;
    const App::Arguments arguments(argc, argv);
    const std::filesystem::path resources = App::FindAssets();
    if (resources.empty() || !arguments.Value("--dump")) return std::fprintf(stderr, "SettingsCheck: --dump <png>, with Assets from ExtractApple\n"), 2;
    if (arguments.Has("--colors")) {
        App::ColorPanelPicture panel = App::ColorPanelWithoutWindow(resources, {1.0f, 0.0f, 0.0f, 1.0f});
        return App::DumpContent(arguments, resources, std::move(panel.content), panel.body, "Colors");
    }
    if (arguments.Has("--alert")) {
        App::AlertWindow::Options options;
        options.assets = resources, options.font = arguments.Value("--font").value_or(Asset::SystemFont(resources).string());
        Components::AlertContent page;
        page.message = "Components needs a few files of macOS", page.buttons = {{"Download", {}}, {"Cancel", {}}};
        page.informative = "Its text, icons and controls are Apple's own. Only what Components uses is downloaded from Apple, this once: 48 MB.";
        if (const auto progress = arguments.Value("--progress"))
            page.message = "Downloading from Apple", page.informative = "30 of 48 MB", page.progress = std::stod(*progress), page.buttons = {{"Cancel", {}}};
        if (const auto icon = arguments.Value("--icon")) page.icon = std::make_shared<const Image>(LoadPng(std::filesystem::path(*icon).wstring(), nullptr)), page.iconKey = "icon";
        App::WindowContent content = App::AlertWindow::WithoutWindow(std::move(options), std::move(page));
        if (arguments.Has("--inactive")) content.active(false), content.active = {};
        return App::DumpContent(arguments, resources, std::move(content), {480.0, 420.0}, "Alert");
    }
    App::SettingsSurface surface(resources, std::make_shared<App::Stage>(), arguments.Value("--pane").value_or(""),
                                 arguments.Has("--components") ? ComponentsApp::Pages() : App::SettingsPanes());
    if (arguments.Has("--keys")) surface.SetFullKeyboardAccess(true);
    if (arguments.Has("--collapses")) surface.SetSidebarCollapses();
    return App::DumpContent(arguments, resources, surface.Content(), App::SettingsWindowBody(), "Settings");
}
