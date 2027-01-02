#pragma once

#include <GlassierApp/Theme.h>

#include <GlassierApp/Commands.h>
#include <Glassier/Window/WindowHost.h>
#include <Glassier/Window/WindowRenderer.h>
#include <Glassier/Render/Layer.h>
#include <Glassier/Types.h>
#include <Glassier/Window/TrafficLights.h>

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Glassier::App {

struct AppMenus;

// What a program draws in a window of its own, the traffic lights over it.
struct WindowContent {
    // The content's layers under `parent`, which is the body in points.
    std::function<bool(Platform::WindowRenderer&, Render::Layer& parent, Size body, double scale, Appearance appearance, std::string* error)> layers;
    // Whether the window is the active (key) one, told before each frame's layers.
    std::function<void(bool active)> active;
    // Whether it still moves: the next frame is then asked for.
    std::function<bool()> moving;
    // When it does not, how long until it changes again (a clock's next minute): a frame then. None waits for an event.
    std::function<std::optional<double>()> wake;
    // True when a frame is wanted.
    std::function<bool(const Platform::PointerEvent&)> pointer;
    // True when the key was taken.
    std::function<bool(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers)> key;
    // Text typed, the wheel and the I-beam's place, as Platform::HostCallbacks has them.
    std::function<void(const std::string& utf8)> text;
    std::function<void(const std::string& utf8, std::size_t caret)> composition;
    std::function<std::optional<Rect>()> caret;
    std::function<void(const Platform::ScrollEvent&)> scroll;
    std::function<Runtime::TouchTarget(Point position)> touch;
    std::function<void(const Runtime::TransformEvent&)> transform;
    std::function<bool(Point position)> overText;
    std::function<std::optional<Platform::ColumnResize>(Point position)> columnResize;
    // Whether the content has a control there: under the title bar the pointer is then the control's, and drags the window everywhere else.
    std::function<bool(Point position)> takesPointer;
    // Files dragged over the window, as Platform::HostCallbacks has them.
    std::function<bool(Platform::DropPhase phase, Point position, const std::vector<std::string>& files, Runtime::KeyModifiers held)> drop;
    // Drags of any kind, asked first, as Platform::HostCallbacks has them.
    std::function<Runtime::DropOperation(Platform::DropPhase phase, Point position, const Runtime::Transfer& transfer)> transfer;
    // The elements of what is shown for a screen reader, and an action of one of them, as Platform::HostCallbacks has them.
    std::function<std::vector<Runtime::AccessibilityNode>()> accessibility;
    std::function<void(const std::function<void()>& run)> acts;
    // False while the window does not close as its button does (performClose: under a sheet): the button is there and not live.
    std::function<bool()> closes;
    // How much of the traffic lights is there, 0 to 1, asked after each frame's layers were made: a player's go with its controls. At 0 they
    // take no press. Always there without one, and in full screen, where the title bar comes down by itself.
    std::function<double()> titleBar;
    // Told what asks the window for a frame, from any thread, once the window is there, and an empty function before it goes.
    std::function<void(std::function<void()> request)> wakes;
    // The host once it is made, and null as it goes: for a content that sizes its window or asks how it stands.
    std::function<void(Platform::WindowHost*)> hosted;
    // What was made on the renderer's context is given back now.
    std::function<void()> released;
};

// What a window draws under its content, on the window's thread.
class WindowBackdrop {
public:
    virtual ~WindowBackdrop() = default;
    // Its layers for a body in points; false and *error on a failure.
    virtual bool Update(Render::Context& context, const std::filesystem::path& resources, Size body, double scale, Appearance appearance, std::string* error) = 0;
    virtual Render::Layer& Root() = 0;
    // What was made on the context is given back now.
    virtual void Release() = 0;
};

struct WindowOptions {
    Size body = {};
    // The program's name: what the system shows for the window where it has no title, and its main menu's (MainMenu.h), published while its
    // window is there; none without one (a second window's).
    std::string program = {};
    std::optional<Appearance> theme = {};   // the system's, followed, without one
    bool activates = true;             // false for a check that must not take the focus
    bool pictureContent = true;        // the content is a picture (a photograph, a desktop): the traffic lights stay the light ones
    // The appearance a person chose, over `theme` and the system's, followed as it changes.
    std::shared_ptr<Theme> follows = {};
    // What is drawn under the content; none leaves the body to the content. One window's own (UseStage, Stage.h, makes one).
    std::shared_ptr<WindowBackdrop> backdrop = {};
    // The host once it is made, and null as it goes: for a caller that closes the window from another thread.
    std::function<void(Platform::WindowHost*)> hosted = {};
    // When set, the title bar carries the settings button (SettingsButton.h) after the traffic lights; a click calls it on the window's thread.
    std::function<void()> settings = {};
    // The window's title bar: a utility window's or the template's, and its toolbar; where the traffic lights sit and are hit
    // (Glassier/Window/Metrics.h).
    Window::TitlebarToolbar toolbar = {};
    // The traffic lights with a graphite accent or with borders shown; more contrast than asked for here is the system's to ask.
    Window::TrafficLightStyle lights = {};
    // The title the frame draws in the title bar; none when empty (the content draws its own). The system shows it for the window.
    std::string title = {};
    // titleVisibility: false for a title that is the system's alone and is not drawn.
    bool titleShown = true;
    // The style mask's miniaturizable bit: without it the minimize button is shown and not live (a panel's).
    bool minimizable = true;
    // The resizable bit: without it the window keeps its size, the zoom button is shown and not live, and it comes a quarter down its display.
    bool resizable = true;
    // Such a window, or one with a place of its own, is this many points right of its display's middle: two of a program side by side.
    double across = 0.0;
    // Frames are drawn while other windows cover it whole (a program that captures its own picture).
    bool drawsCovered = false;
    // windowShouldClose:, asked when the person closes the window; yes without one.
    std::function<bool()> shouldClose = {};
    // The window is gone (Platform::HostCallbacks::closed).
    std::function<void()> closed = {};
    // What the main menu's Settings item does, for a program without the settings button; and its Quit, in place of closing the window.
    std::function<void()> openSettings = {}, quit = {};
    // Another window like this one, for the main menu's New Window; no item without it.
    std::function<void()> newWindow = {};
    // The program's own items in the main menu, and their keys. An Application has its program's for every window without its own.
    CommandsBuilder commands = {};
    // The menus of a window among others (Application.h), given whenever it comes to the front and whenever they change: they are not published
    // here then.
    std::function<void(AppMenus)> menus = {};
};

// A window with the content over its whole body, under a transparent title bar, on the thread that makes it and whose events reach it
// (Platform::EventLoop, or RunWindow for one alone). It goes with the object, which is not let go of while an event of the window is answered.
class OpenWindow {
public:
    // Hidden; null with *error.
    static std::unique_ptr<OpenWindow> Create(const std::filesystem::path& resources, WindowOptions options, WindowContent content, std::string* error);
    ~OpenWindow();
    void Show();
    Platform::WindowHost& Host();
    bool Closed() const;

private:
    struct Impl;
    explicit OpenWindow(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

// Such a window alone, until it is closed; 0, or 1 with *error.
int RunWindow(const std::filesystem::path& resources, const WindowOptions& options, WindowContent content, std::string* error);

// The window hosts of this thread never take the focus; before Run shows them.
void KeepWindowInactive();

} // namespace Glassier::App
