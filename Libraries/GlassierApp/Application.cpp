#include <GlassierApp/App.h>
#include <GlassierApp/Application.h>
#include <GlassierApp/MainMenu.h>

#include <Glassier/Components/WindowActions.h>
#include <Glassier/Window/EventLoop.h>
#include <Glassier/Window/Metrics.h>

#include <algorithm>
#include <mutex>
#include <cstdint>
#include <cstdio>
#include <utility>

namespace Glassier::App {

namespace {

// The one that runs, for Terminate.
std::mutex runningMutex;
Application* running = nullptr;

} // namespace

struct Application::Impl {
    struct Opened {
        std::uint64_t number;
        std::string scene;   // empty: of none
        std::unique_ptr<OpenWindow> window;
    };

    std::filesystem::path resources;
    ProgramOptions options;
    std::vector<Scene> scenes;
    Platform::EventLoop loop;
    std::vector<Opened> windows;   // in the order they were opened
    std::shared_ptr<const std::function<void(const std::string&)>> openWindow;
    std::vector<std::unique_ptr<MenuBarExtraHost>> extras;
    std::unique_ptr<MainMenu> menu;   // the last: its actions stop before what they reach goes
    std::uint64_t next = 1;
    bool quitting = false;
    int code = 0;

    //@own: the scene of an id, none when there is none
    const Scene* SceneOf(const std::string& id) const {
        const auto found = std::ranges::find(scenes, id, &Scene::id);
        return found == scenes.end() ? nullptr : &*found;
    }

    //@own: whether the program is over without a window
    bool EndsAlone() const { return options.endsWithLastWindow && extras.empty(); }

    //@own: the program's pictures in the bar; one the desktop refuses leaves the others and the windows
    void ShowExtras() {
        for (const MenuBarExtra& each : options.extras) {
            std::string error;
            std::unique_ptr<MenuBarExtraHost> made = MenuBarExtraHost::Create(
                resources, each, {options.program, options.accent, {openWindow}, [this](std::function<void()> work) { loop.Post(std::move(work)); }}, &error);
            if (made) extras.push_back(std::move(made));
            else std::fprintf(stderr, "%s: %s\n", options.program.c_str(), error.c_str());
        }
    }

    //@own: a window that closed let go of, and the program with the last
    void Remove(std::uint64_t number) {
        const auto found = std::ranges::find(windows, number, &Opened::number);
        if (found == windows.end()) return;
        const std::unique_ptr<OpenWindow> window = std::move(found->window);
        windows.erase(found);
        code = std::max(code, window->Host().ExitCode());
        if (windows.empty() && (quitting || EndsAlone())) loop.End();
    }

    //@own: a window's close asked for by the view in it
    void Close(std::uint64_t number) {
        const auto found = std::ranges::find(windows, number, &Opened::number);
        if (found != windows.end()) found->window->Host().RequestClose();
    }

    //@own: a window made with the program's menu and its end, and shown
    bool Show(const std::string& scene, std::uint64_t number, WindowOptions window, WindowContent content, std::string* error) {
        if (window.program.empty()) window.program = options.program;
        window.closed = [this, number, told = std::move(window.closed)] {
            if (told) told();
            loop.Post([this, number] { Remove(number); });
        };
        window.menus = [this](AppMenus now) {
            if (menu) menu->Set(std::move(now));
            else menu = std::make_unique<MainMenu>(std::move(now));
        };
        if (!window.commands) window.commands = options.commands;
        if (const Scene* const own = SceneOf(scene); own != nullptr && own->many && !window.newWindow) window.newWindow = [open = openWindow, scene] { (*open)(scene); };
        window.quit = [this] { loop.Post([this] { Quit(); }); };
        if (!window.openSettings && SceneOf(SettingsScene) != nullptr) window.openSettings = [open = openWindow] { (*open)(SettingsScene); };
        const double step = Window::TitleBarHeightOf(window.toolbar);
        std::unique_ptr<OpenWindow> made = OpenWindow::Create(resources, std::move(window), std::move(content), error);
        if (!made) return false;
        const auto before = std::ranges::find_last(windows, scene, &Opened::scene);
        if (!scene.empty() && !before.empty()) made->Host().PlaceBeside(before.front().window->Host(), step);
        windows.push_back({number, scene, std::move(made)});
        windows.back().window->Show();
        return true;
    }

    //@own: a view in a window, with what it asks of the program
    bool ShowView(const std::string& scene, WindowOptions window, Runtime::Element root, ViewOptions view, std::string* error) {
        const std::uint64_t number = next++;
        if (!view.accent) view.accent = options.accent;
        view.openWindow = {openWindow};
        view.dismiss = {std::make_shared<const std::function<void()>>([this, number] { loop.Post([this, number] { Close(number); }); })};
        std::optional<WindowContent> content = PrepareView(resources, std::move(root), std::move(view), window, error);
        return content && Show(scene, number, std::move(window), std::move(*content), error);
    }

    //@own: a scene's window, or the front for the one it has
    bool Open(const std::string& id, std::string* error) {
        const Scene* const scene = SceneOf(id);
        if (scene == nullptr) {
            if (error != nullptr) *error = "there is no scene \"" + id + "\"";
            return false;
        }
        if (const auto there = std::ranges::find(windows, id, &Opened::scene); !scene->many && there != windows.end()) {
            there->window->Host().Restore();
            return true;
        }
        return ShowView(id, scene->window, scene->content(), scene->view, error);
    }

    //@own: every window asked to go, the loop over with the last
    void Quit() {
        quitting = true;
        if (windows.empty()) return loop.End();
        for (const Opened& each : windows) each.window->Host().Close();
    }
};

//@own: a program without windows yet
Application::Application(std::filesystem::path resources, ProgramOptions options) : impl_(std::make_unique<Impl>()) {
    impl_->resources = std::move(resources), impl_->options = std::move(options);
    if (const ProgramOptions& own = impl_->options; !own.keyCommands.empty()) Runtime::UseKeyCommands(own.domain.empty() ? own.program : own.domain, own.keyCommands);
    impl_->openWindow = std::make_shared<const std::function<void(const std::string&)>>([impl = impl_.get()](const std::string& id) {
        impl->loop.Post([impl, id] {
            std::string error;
            if (!impl->quitting && !impl->Open(id, &error)) ReportFailure(impl->options.program, error);
        });
    });
}

//@own: the menu, then the windows
Application::~Application() {
    impl_->menu.reset();
    impl_->extras.clear();
    impl_->windows.clear();
}

//@own: see the header
void Application::Add(Scene scene) { impl_->scenes.push_back(std::move(scene)); }
//@own: see the header
bool Application::Open(const std::string& scene, std::string* error) { return impl_->Open(scene, error); }
//@own: see the header
bool Application::Open(WindowOptions window, Runtime::Element root, ViewOptions view, std::string* error) {
    return impl_->ShowView({}, std::move(window), std::move(root), std::move(view), error);
}
//@own: see the header
bool Application::Open(WindowOptions window, WindowContent content, std::string* error) { return impl_->Show({}, impl_->next++, std::move(window), std::move(content), error); }
//@own: see the header
std::size_t Application::Windows() const { return impl_->windows.size(); }
//@own: see the header
void Application::Perform(std::function<void()> work) { impl_->loop.Post(std::move(work)); }
//@own: see the header
void Application::Quit() {
    impl_->loop.Post([impl = impl_.get()] { impl->Quit(); });
}

//@own: see the header
int Application::Run() {
    {
        const std::lock_guard<std::mutex> lock(runningMutex);
        running = this;
    }
    impl_->ShowExtras();
    if (!impl_->windows.empty() || !impl_->EndsAlone()) impl_->loop.Run();
    impl_->extras.clear();
    const std::lock_guard<std::mutex> lock(runningMutex);
    running = nullptr;
    return impl_->code;
}

//@own: see the header
void Terminate() {
    const std::lock_guard<std::mutex> lock(runningMutex);
    if (running != nullptr) running->Quit();
}

//@own: a program's main
int RunApp(int argc, char** argv, ProgramOptions options, std::vector<Scene> scenes) {
    const Arguments arguments(argc, argv);
    if (options.program.empty()) {
        const std::u8string file = ExecutableFile().stem().u8string();
        options.program.assign(file.begin(), file.end());
    }
    const std::string program = options.program;
    if (scenes.empty() && options.extras.empty()) return ReportFailure(program, "The program has no scenes."), 2;
    for (const Scene& scene : scenes)
        if (scene.window.body.width <= 0.0 || scene.window.body.height <= 0.0) return ReportFailure(program, "The window has no size: set WindowOptions::body."), 2;
    arguments.UseLanguage(), arguments.UseInspector();
    std::string error;
    // What the program must have of macOS is brought the first time, once the person agrees.
    const std::filesystem::path resources = ReadyAssets(program, FindAssets(), &error);
    if (resources.empty() && !error.empty()) return ReportFailure(program, error), 2;
    if (resources.empty()) return ReportFailure(program, "Assets was not found above the program or the working directory, nor named by GLASSIER_ASSETS; run ExtractApple."), 2;
    // Before a view is first laid out, which is before its window is made.
    UseSystemText(resources);
    Application application(resources, std::move(options));
    const std::string first = scenes.empty() ? std::string() : scenes.front().id;
    for (Scene& scene : scenes) {
        if (arguments.Has("--dark") || arguments.Has("--light")) scene.window.theme = arguments.Theme();
        if (arguments.Has("--no-activate")) scene.window.activates = false;
        application.Add(std::move(scene));
    }
    if (!first.empty() && !application.Open(first, &error)) return ReportFailure(program, error), 1;
    const int code = application.Run();
    if (code != 0) ReportFailure(program, "a frame of the window failed");
    return code;
}

} // namespace Glassier::App
