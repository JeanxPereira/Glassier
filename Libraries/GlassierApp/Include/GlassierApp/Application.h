#pragma once

#include <GlassierApp/MenuBarExtra.h>
#include <GlassierApp/ViewWindow.h>
#include <GlassierApp/Window.h>

#include <Glassier/Runtime/KeyBindings.h>
#include <Glassier/Runtime/View.h>
#include <Glassier/Types.h>

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// A program with several windows, on one thread and over one graphics device: SwiftUI's App with its scenes. The first scene opens with the
// program; the others when a view asks for them by their ids, `Env<OpenWindowKey>()("about")`. The windows share what the program holds in a
// Shared (Glassier/Runtime/Shared.h). The main menu is that of the window in front.
//
//     int main(int argc, char** argv) {
//         return App::RunApp(argc, argv, {.program = "Notes"}, {
//             {.id = "notes", .window = {.body = {720, 440}}, .content = [] { return NotesView{}; }, .many = true},
//             {.id = "about", .window = {.body = {280, 200}, .resizable = false}, .content = [] { return AboutView{}; }},
//             {.id = App::SettingsScene, .window = {.body = {480, 320}}, .content = [] { return SettingsView{}; }},
//         });
//     }
namespace Glassier::App {

// The id of the scene the main menu's Settings item opens; without such a scene there is no item.
inline constexpr const char* SettingsScene = "settings";

struct Scene {
    std::string id;
    WindowOptions window;
    std::function<Runtime::Element()> content;   // the root of a window of it, for each one that opens
    ViewOptions view = {};
    // A WindowGroup: each time it is asked for another window opens. A Window otherwise: the one there is comes to the front.
    bool many = false;
};

struct ProgramOptions {
    std::string program;                // its name, the main menu's
    std::optional<Color> accent = {};   // its own, for every scene that has none
    // applicationShouldTerminateAfterLastWindowClosed:. False: it runs with no window until Quit.
    bool endsWithLastWindow = true;
    // Its own items in the main menu, whichever window is in front; a window's WindowOptions::commands take their place.
    CommandsBuilder commands = {};
    // The commands whose keys the person may change (Glassier/Runtime/KeyBindings.h), kept in the preferences of `domain`, the program's
    // name without one.
    std::vector<Runtime::KeyCommand> keyCommands = {};
    std::string domain = {};
    // Its pictures in the bar, each with a menu or a panel. With one the program goes on without a window, and may have no scene at all.
    std::vector<MenuBarExtra> extras = {};
};

class Application {
public:
    // On the thread that will Run it; `resources` as FindAssets and ReadyAssets answer it.
    Application(std::filesystem::path resources, ProgramOptions options);
    ~Application();
    Application(const Application&) = delete;
    Application& operator=(const Application&) = delete;

    void Add(Scene scene);
    // A window of the scene, or the one it has brought to the front; false and *error when there is no such scene or the window cannot be made.
    bool Open(const std::string& scene, std::string* error);
    // A window that is no scene's: of a view, or of what draws its own layers. It closes with the person, or with its host's Close.
    bool Open(WindowOptions window, Runtime::Element root, ViewOptions view, std::string* error);
    bool Open(WindowOptions window, WindowContent content, std::string* error);
    std::size_t Windows() const;

    // `work` on the program's thread, between two events. Any thread.
    void Perform(std::function<void()> work);
    // Every window closed, and Run over. Any thread.
    void Quit();
    // The windows' events until Quit, or until the last window closes. 1 when a window ended for a frame that failed.
    int Run();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// NSApplication's terminate(_:): Quit of the Application that Runs in this process, for a menu or a view that has none at hand; nothing without
// one. Any thread.
void Terminate();

// The whole of such a program's main: the assets found, the first scene opened, a failure shown to the person. The command line is RunView's.
int RunApp(int argc, char** argv, ProgramOptions options, std::vector<Scene> scenes);

} // namespace Glassier::App
