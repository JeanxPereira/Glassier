// Glassier's components in one window to try them: a sidebar of pages, one for each group of controls, over the stage's backdrop (the
// blueprint, a photograph, a colour, the canvas), which the settings button beside the traffic lights changes. The window takes the
// settings window's form (the sidebar's glass, its search and rows); the pages, their order and what each holds are Glassier's own.
// --dark and --light choose the appearance, --blueprint the blueprint backdrop, for this run, unsaved; --page <title> opens a page,
// --settings opens the settings window too (at --pane <title>), --timing --timing-file <path> writes the frame stages' times at the
// end, --no-activate leaves the focus where it is.
#include "Pages.h"

#include <Glassier/Runtime/Timing.h>
#include <GlassierApp/App.h>
#include <GlassierApp/SettingsSurface.h>
#include <GlassierApp/SettingsWindow.h>
#include <GlassierApp/Stage.h>
#include <GlassierApp/Window.h>

#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>

namespace {

using namespace Glassier;

int Run(int argc, char** argv) {
    const App::Arguments arguments(argc, argv);
    std::string error;
    const std::filesystem::path resources = App::ReadyAssets("Components", App::FindAssets(), &error);
    if (resources.empty()) {
        if (!error.empty()) App::ReportFailure("Components", error);
        return 2;
    }
    Timing::SetEnabled(arguments.Has("--timing"));
    const auto stage = std::make_shared<App::Stage>();
    stage->FollowSaved();
    if (arguments.Has("--dark") || arguments.Has("--light") || arguments.Has("--blueprint")) {
        App::StageChoices run = stage->Choices();
        if (arguments.Has("--dark") || arguments.Has("--light"))
            run.appearance = arguments.Has("--dark") ? App::AppearanceChoice::Dark : App::AppearanceChoice::Light;
        if (arguments.Has("--blueprint")) run.backdrop = App::BackdropKind::Blueprint;
        stage->Set(run);
    }
    App::SettingsWindow settings(resources, stage);
    auto surface = std::make_shared<App::SettingsSurface>(resources, stage, arguments.Value("--page").value_or(""), ComponentsApp::Pages(), false);
    surface->SetSidebarCollapses();
    App::WindowOptions options;
    options.hosted = [surface](Platform::WindowHost* host) { surface->SetHost(host); };
    options.program = "Components";
    options.body = App::SettingsWindowBody();
    options.toolbar = App::SettingsWindowToolbar();
    options.pictureContent = false;
    options.activates = !arguments.Has("--no-activate");
    if (arguments.Has("--dark") || arguments.Has("--light")) options.theme = arguments.Theme();
    App::UseStage(options, stage);
    options.settings = [&settings] { settings.Open(); };
    if (arguments.Has("--settings")) settings.Open(options.activates, arguments.Value("--pane").value_or(""));
    const int code = App::RunWindow(resources, options, surface->Content(), &error);
    if (code != 0) App::ReportFailure("Components", error);
    settings.Close();
    if (arguments.Has("--timing"))
        if (const auto path = arguments.Value("--timing-file"); path)
            if (std::FILE* out = std::fopen(path->c_str(), "w")) Timing::PrintTable(out), std::fclose(out);
    return code;
}

} // namespace

int main(int argc, char** argv) { return Run(argc, argv); }
