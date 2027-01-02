#include <GlassierApp/GlassPreference.h>
#include <GlassierApp/App.h>
#include <GlassierApp/MainMenu.h>
#include <GlassierApp/SettingsButton.h>
#include <GlassierApp/TrafficLightsDriver.h>
#include <GlassierApp/Window.h>
#include <GlassierApp/WindowFrame.h>
#include <GlassierApp/ZoomMenu.h>

#include <Glassier/Asset/Locations.h>
#include <Glassier/Asset/Strings.h>
#include <Glassier/Components/LabelMeasure.h>
#include <Glassier/Components/LayerParts.h>
#include <Glassier/Window/MenuHost.h>
#include <Glassier/Window/SharingButton.h>
#include <Glassier/Window/WindowLayers.h>
#include <Glassier/Platform/Locale.h>
#include <Glassier/Window/ZoomMenuTrigger.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <exception>
#include <memory>
#include <mutex>
#include <optional>
#include <utility>

namespace Glassier::App {

//@own: each item that can be chosen, its submenus' too
static void ForEachItem(std::vector<Components::MenuItem>& items, const std::function<void(Components::MenuItem&)>& act) {
    for (Components::MenuItem& item : items) {
        if (item.action) act(item);
        ForEachItem(item.submenu, act);
    }
}
//@own: those of every menu
static void ForEachItem(AppMenus& app, const std::function<void(Components::MenuItem&)>& act) {
    for (AppMenus::Menu& menu : app.menus) ForEachItem(menu.items, act);
}

struct OpenWindow::Impl {
    Impl(std::filesystem::path from, WindowOptions with, WindowContent over) : resources(std::move(from)), options(std::move(with)), content(std::move(over)), assets(resources.wstring()) {}

    std::filesystem::path resources;
    WindowOptions options;
    WindowContent content;
    FrameAssets assets;
    std::atomic<Appearance> appearance = Appearance::Light;
    std::unique_ptr<Window::WindowLayers> frame;
    Render::Layer body, over;   // the content over a backdrop
    SettingsButton settingsButton;
    double lastFrame = -1.0;
    double lightsThere = 1.0;   // WindowContent::titleBar as last told
    Window::TrafficLightStyle lightStyle;
    // The zoom button's menu: the pointer resting on the button opens it, or the button held, whose click is then not sent.
    Window::ZoomMenuTrigger zoomTrigger;
    std::unique_ptr<Components::LabelMeasure> zoomMeasure;
    bool inFullScreen = false, closed = false, watching = false;
    std::atomic<bool> renamed = false;   // the process has other languages than the menu's
    std::size_t themeWatch = 0, glassWatch = 0;
    // What the menus' actions reach the window by: they run on the menu's thread, and may be held for longer than the window is there.
    struct Gate {
        std::mutex mutex;
        Platform::WindowHost* host = nullptr;
    };
    std::shared_ptr<Gate> gate = std::make_shared<Gate>();
    TrafficLightsDriver lights{[this](const Window::Fired& fired) {
        if (host) Execute(fired.action, *host);
    }, [this] { Request(); }};
    // The callbacks run inside it, and what it lets go of is above. The menus over it go before it.
    std::unique_ptr<Platform::WindowHost> host;
    std::unique_ptr<Platform::MenuHost> zoomMenus;
    std::unique_ptr<MainMenu> menu;
    std::optional<AppMenus> standing;   // the menus as last told, and the program's own items in them as text
    std::string written;
    std::shared_ptr<const void> languages;

    //@own: a frame wanted, from any thread
    void Request() {
        if (host) host->RequestFrame();
    }
    // The person's choice over the theme asked for or the system's.
    //@own: the appearance drawn
    Appearance Drawn() const { return options.follows ? options.follows->Resolve(appearance.load()) : appearance.load(); }

    //@own: the menu under the zoom button
    void ShowZoomMenu(Window::ZoomMenuTrigger::Opened opened) {
        const bool held = opened == Window::ZoomMenuTrigger::Opened::Held;
        ZoomMenuActions actions;
        actions.inFullScreen = inFullScreen;
        actions.tile = [this](Window::TilingPosition position) { host->Tile(position); };
        actions.tiles = &Platform::WindowHost::CanTile;
        actions.fullScreen = [this] { host->ToggleFullScreen(); };
        std::string why;
        std::optional<std::vector<Components::MenuItem>> items = App::ZoomMenu(resources, actions, &why);
        const std::filesystem::path font = Asset::SystemFont(resources);
        if (items && !zoomMeasure) zoomMeasure = Components::MakeSystemLabelMeasure(font, &why, resources);
        if (items && zoomMeasure) {
            if (!zoomMenus) zoomMenus = std::make_unique<Platform::MenuHost>(*host, font, resources);
            const Rect button = Window::TrafficLightFrames(options.toolbar)[2];
            constexpr double margin = Window::ZoomMenuExitMargin;
            Components::MenuRequest request;
            request.items = std::move(*items), request.below = button, request.pressed = held;
            if (!held) request.hovered = Rect{button.x - margin, button.y - margin, button.width + 2.0 * margin, button.height + 2.0 * margin};
            // The events were the menu's: the buttons see the pointer again from its next move.
            request.closed = [this] { lights.OnPointer({Platform::PointerEvent::Type::Leave, {}, 0}); };
            if (held) lights.OnPointer({Platform::PointerEvent::Type::Cancel, {}, 0});
            if (zoomMenus->Show(std::move(request), *zoomMeasure, Drawn(), [](const std::function<void()>& run) { run(); }, &why)) {
                zoomMenus->Hold({.option = lights.Controller().OptionDown()});
                return;
            }
        }
        std::fprintf(stderr, "%s: no menu for the zoom button: %s\n", options.program.c_str(), why.c_str());
    }
    // Events come and go without a menu's own clock: one call waits for the time the trigger names.
    //@own: the trigger told of the pointer
    void ZoomPointer(const Platform::PointerEvent& event) {
        const auto now = [] { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); };
        const std::optional<double> before = zoomTrigger.Deadline();
        zoomTrigger.OnPointer(event, options.resizable && lightsThere > 0.0 && lights.Controller().WindowActive(), now());
        const std::optional<double> due = zoomTrigger.Deadline();
        if (due == before || !host) return;
        if (!due) host->CallIn(0.0, {});
        else host->CallIn(*due - now(), [this, now] {
            if (const auto opened = zoomTrigger.Due(now() + 0.001)) ShowZoomMenu(*opened);
        });
    }

    //@own: no menu to come
    void CancelZoomMenu() {
        zoomTrigger.Cancel();
        if (host) host->CallIn(0.0, {});
    }

    // The standard menus as the window is now; the host's calls are safe from the menu's thread.
    //@own: see above
    std::optional<AppMenus> Menus(bool full) {
        const auto told = [this](void (Platform::WindowHost::*ask)()) {
            return [gate = gate, ask] {
                const std::lock_guard<std::mutex> lock(gate->mutex);
                if (gate->host != nullptr) (gate->host->*ask)();
            };
        };
        using Platform::WindowHost;
        StandardActions actions;
        actions.inFullScreen = full;
        actions.newWindow = options.newWindow;
        actions.settings = options.openSettings ? options.openSettings : options.settings;
        actions.close = told(&WindowHost::RequestClose);
        if (options.minimizable && !full) actions.minimize = told(&WindowHost::Minimize);
        if (options.resizable && !full) actions.zoom = told(&WindowHost::ToggleZoom);
        if (options.resizable) actions.fullScreen = told(&WindowHost::ToggleFullScreen);
        actions.front = told(&WindowHost::Restore);
        actions.quit = options.quit ? options.quit : told(&WindowHost::Close);
        std::string why;
        std::optional<AppMenus> made = StandardMenus(resources, options.program, actions, &why, options.commands ? options.commands() : Commands{});
        if (!made) std::fprintf(stderr, "%s: no main menu: %s\n", options.program.c_str(), why.c_str());
        return made;
    }

    //@own: the menus as the window is now, to the program that has them, else published by the window's own
    void Publish() {
        if (options.program.empty() || (!options.menus && !menu)) return;
        std::optional<AppMenus> now = Menus(inFullScreen);
        if (!now) return;
        standing = now;
        if (options.commands) written = Written(options.commands());
        // The bar's choice comes on a thread of its own.
        if (options.commands) ForEachItem(*now, [this](Components::MenuItem& item) {
            item.action = [gate = gate, act = std::move(item.action)] {
                const std::lock_guard<std::mutex> lock(gate->mutex);
                if (gate->host != nullptr) gate->host->Perform(act);
            };
        });
        if (options.menus) options.menus(std::move(*now));
        else menu->Set(std::move(*now));
    }

    // The program's own items as text: what changes in them has the menus told again.
    //@own: see above
    static std::string Written(const Commands& commands) {
        AppMenus app;
        for (const CommandMenu& menu : commands.menus) app.menus.push_back({menu.title, menu.items});
        for (const CommandGroup& group : commands.groups) app.menus.push_back({std::to_string(static_cast<int>(group.placement)), group.items});
        return WriteMenus(app);
    }
    //@own: the menus told again when the program writes others: a title, a tick, an item that is live now
    void Republish() {
        if (options.commands && standing && Written(options.commands()) != written) Publish();
    }

    // performKeyEquivalent: of the main menu, asked after the window's views. The program's items are asked as they are at this moment.
    //@own: the item of the menus with the keys, done
    bool MenuKey(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers held) {
        const bool command = held.control || held.option || held.system || (key >= Runtime::Key::F1 && key <= Runtime::Key::F20);
        if (!command || phase != Runtime::KeyPhase::Down || !standing) return false;
        const auto done = [&](const std::vector<Components::MenuItem>& items) {
            const Components::MenuItem* const item = Components::ItemWithKeys(items, {key, held});
            if (item == nullptr) return false;
            const std::function<void()> act = item->action;
            return act(), true;
        };
        const Commands own = options.commands ? options.commands() : Commands{};
        return std::ranges::any_of(own.menus, done, &CommandMenu::items) || std::ranges::any_of(own.groups, done, &CommandGroup::items) ||
               std::ranges::any_of(standing->menus, done, &AppMenus::Menu::items);
    }

    //@own: the window's buttons where its toolbar has them
    void PlaceButtons() {
        lights.SetToolbar(options.toolbar), settingsButton.SetToolbar(options.toolbar), zoomTrigger.SetToolbar(options.toolbar);
        if (host) host->SetTitlebarToolbar(options.toolbar);
    }
    // -[NSWindow windowTitlebarLayoutDirection], the program's: they are at the right of a window written from right to left.
    //@own: see above, by the width the window has now
    void Mirror(double width) {
        const double in = Asset::ProgramRightToLeft() ? width : 0.0;
        if (in == options.toolbar.mirroredIn) return;
        options.toolbar.mirroredIn = in;
        PlaceButtons();
    }

    bool closing = true;   // the close button is live
    bool Closes() const { return !content.closes || content.closes(); }
    Platform::HostCallbacks Callbacks();
    bool Begin(std::string* error);
    void Leave();
};

//@own: what the host asks, answered
Platform::HostCallbacks OpenWindow::Impl::Callbacks() {
    Platform::HostCallbacks callbacks;
    callbacks.shadow = [this](const Platform::FrameRequest& r) { return PaintShadow(r, Drawn()); };
    callbacks.layers = [this](const Platform::FrameRequest& r, Platform::WindowRenderer& renderer, std::string* why) {
        if (const bool now = Closes(); now != closing) closing = now, lights.SetEnabled(0, now);
        lights.Frame(r.timeSeconds);
        if (renamed.exchange(false)) Publish();
        if (!frame) {
            frame = std::make_unique<Window::WindowLayers>(renderer.Context());
            frame->Content().AddSublayer(&body);
            if (options.settings) frame->Content().AddSublayer(&settingsButton.Layer());
        }
        if (options.settings) {
            if (lastFrame >= 0.0) settingsButton.Advance(r.timeSeconds - lastFrame);
            lastFrame = r.timeSeconds;
        }
        Mirror(r.bodyWidthPx / r.scale);
        const Appearance look = Drawn();
        if (content.active) content.active(r.active);
        Window::WindowLayerState state;
        state.sizePt = {r.bodyWidthPx / r.scale, r.bodyHeightPx / r.scale};
        state.scale = r.scale, state.active = r.active, state.fullScreen = r.fullScreen, state.titleBarShown = r.titleBarShown;
        state.dark = look == Appearance::Dark;   // the window's background (the frame's root fill) of the appearance drawn
        // Over a picture the traffic lights are the light ones in both appearances; over a window's own views, the appearance's.
        state.fullSizeContent = true;
        state.toolbar = options.toolbar;
        state.lightAssets = assets.LightAssets(options.pictureContent ? Appearance::Light : look, r.scale, why, options.toolbar.utility, lightStyle);
        if (state.lightAssets == nullptr) return false;
        if (options.titleShown && !options.title.empty()) {
            state.title = options.title;
            state.titleRenderer = assets.Titles(why, options.toolbar);
            if (state.titleRenderer == nullptr) return false;
        }
        const TrafficLightPaintInput paint = MapToPaint(lights);
        state.lights = std::pair{paint.window, paint.buttons};
        try {
            frame->Update(renderer.Layers(), state);
            Components::SetLayerFrame(body, {0.0, 0.0, state.sizePt.width, state.sizePt.height});
            if (options.backdrop) {
                if (!options.backdrop->Update(renderer.Context(), resources, state.sizePt, r.scale, look, why)) return false;
                Components::SetLayerFrame(over, {0.0, 0.0, state.sizePt.width, state.sizePt.height});
                Render::Layer* const order[] = {&options.backdrop->Root(), &over};
                Components::ArrangeSublayers(body, order);
                if (!content.layers(renderer, over, state.sizePt, r.scale, look, why)) return false;
            } else if (!content.layers(renderer, body, state.sizePt, r.scale, look, why)) {
                return false;
            }
        } catch (const std::exception& e) {
            if (why != nullptr) *why = e.what();
            return false;
        }
        lightsThere = !content.titleBar || r.fullScreen ? 1.0 : content.titleBar();
        frame->SetReveal(lightsThere);
        if (options.settings) {
            if (!settingsButton.Update(renderer.Context(), resources, r.scale, options.pictureContent ? Appearance::Light : look, why)) return false;
            // At rest its clock stops: the fade that comes next begins at its first frame, not at the time of the one before.
            if (settingsButton.NeedsFrame()) Request();
            else lastFrame = -1.0;
        }
        const bool moving = content.moving && content.moving();
        if (!moving) Republish();
        if (moving) Request();
        else if (content.wake && host)
            if (const std::optional<double> wake = content.wake()) host->RequestFrameIn(*wake);
        return true;
    };
    callbacks.layersReleased = [this] {
        if (content.released) content.released();
        if (zoomMenus) zoomMenus->Release();
        if (options.backdrop) options.backdrop->Release();
        settingsButton.Release();
        frame.reset();
    };
    callbacks.pointer = [this](const Platform::PointerEvent& event) {
        // Lights that are not there take no press; the pointer that comes near brings them back.
        if (lightsThere > 0.0 || event.type != Platform::PointerEvent::Type::Down) lights.OnPointer(event);
        ZoomPointer(event);
        if (options.settings) {
            const bool clicked = settingsButton.OnPointer(event);
            // A pointer that only passes over the window changes nothing the button shows.
            if (settingsButton.Stale() || settingsButton.NeedsFrame()) Request();
            if (clicked) options.settings();
            if (settingsButton.Consumed()) return;
        }
        if (content.pointer && content.pointer(event)) Request();
    };
    callbacks.contentPointer = [this](const Platform::PointerEvent& event) {
        if (content.pointer && content.pointer(event)) Request();
    };
    callbacks.key = [this](Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers held) {
        return (content.key && content.key(key, phase, held)) || MenuKey(key, phase, held);
    };
    if (content.text) callbacks.text = content.text;
    if (content.composition) callbacks.composition = content.composition;
    if (content.caret) callbacks.caret = content.caret;
    if (content.overText) callbacks.overText = content.overText;
    if (content.columnResize) callbacks.columnResize = content.columnResize;
    if (content.drop) callbacks.drop = content.drop;
    if (content.transfer) callbacks.transfer = content.transfer;
    if (content.accessibility) callbacks.accessibility = content.accessibility;
    if (content.acts) callbacks.acts = content.acts;
    callbacks.takesPointer = [this](Point at) {
        const Rect settings = Window::SharingBodyFrame(options.toolbar);
        const bool button = options.settings && at.x >= settings.x && at.x < settings.x + settings.width && at.y >= settings.y && at.y < settings.y + settings.height;
        return button || (content.takesPointer && content.takesPointer(at));
    };
    if (content.scroll)
        callbacks.scroll = [this](const Platform::ScrollEvent& event) {
            content.scroll(event);
            Request();
        };
    if (content.touch)
        callbacks.touch = [this](Point at) {
            const Rect settings = Window::SharingBodyFrame(options.toolbar);
            const bool button = options.settings && at.x >= settings.x && at.x < settings.x + settings.width && at.y >= settings.y && at.y < settings.y + settings.height;
            return button ? Runtime::TouchTarget{} : content.touch(at);
        };
    if (content.transform)
        callbacks.transform = [this](const Runtime::TransformEvent& event) {
            content.transform(event);
            Request();
        };
    callbacks.activation = [this](bool active) {
        lights.OnActivation(active);
        if (!active) CancelZoomMenu();
        else if (options.menus) Publish();
    };
    callbacks.optionKey = [this](bool down) { lights.OnOption(down); };
    callbacks.liveResize = [this](bool live) {
        lights.OnLiveResize(live);
        CancelZoomMenu();
    };
    callbacks.notification = [this](Window::Notification n) {
        if (n == Window::Notification::WillEnterFullScreen || n == Window::Notification::DidExitFullScreen)
            lights.OnFullScreen(inFullScreen = n == Window::Notification::WillEnterFullScreen);
        if (n == Window::Notification::WillEnterFullScreen || n == Window::Notification::WillExitFullScreen) CancelZoomMenu();
        if (n == Window::Notification::DidEnterFullScreen || n == Window::Notification::DidExitFullScreen) Publish();
    };
    callbacks.themeChanged = [this] {
        if (!options.theme) appearance = SystemAppearance();
        lightStyle.increasedContrast = options.lights.increasedContrast || SystemIncreasedContrast();
    };
    callbacks.shouldClose = [this] { return Closes() && (!options.shouldClose || options.shouldClose()); };
    callbacks.closed = [this] {
        closed = true;
        if (options.closed) options.closed();
    };
    return callbacks;
}

//@own: the window made, hidden, and told to who follows it
bool OpenWindow::Impl::Begin(std::string* error) {
    UseSystemText(resources);
    appearance = options.theme.value_or(SystemAppearance());
    options.toolbar.mirroredIn = Asset::ProgramRightToLeft() ? options.body.width : 0.0;
    PlaceButtons();
    if (!options.minimizable) lights.SetEnabled(1, false);
    if (!options.resizable) lights.SetEnabled(2, false);
    lightStyle = options.lights;
    lightStyle.increasedContrast |= SystemIncreasedContrast();
    std::unique_ptr<Platform::WindowHost> window = Platform::WindowHost::Create(options.body, Callbacks(), error);
    if (!window) return false;
    window->SetTitlebarToolbar(options.toolbar);
    if (const std::string& name = options.title.empty() ? options.program : options.title; !name.empty()) window->SetTitle(name);
    if (!options.resizable) window->SetFixedSize();
    window->SetDrawsCovered(options.drawsCovered);
    if (!options.resizable || options.across != 0.0) window->Center(options.across);
    // A missing bitmap is named before anything is shown.
    if (assets.LightAssets(Appearance::Light, window->Scale(), error, options.toolbar.utility, lightStyle) == nullptr) return false;
    host = std::move(window);
    gate->host = host.get();
    watching = true;
    if (options.hosted) options.hosted(host.get());
    if (content.hosted) content.hosted(host.get());
    if (content.wakes) content.wakes([target = host.get()] { target->RequestFrame(); });
    if (options.follows) themeWatch = options.follows->Watch([this] { Request(); });
    // The Liquid Glass preference: every glass of the window follows it, a change by any program drawn at once.
    FollowGlassPreference();
    glassWatch = WatchGlassPreference([this] { Request(); });
    languages = Platform::WatchProcessLanguages([this] {
        renamed = true;
        Request();
    });
    return true;
}

//@own: whoever follows the window told that it goes
void OpenWindow::Impl::Leave() {
    if (!std::exchange(watching, false)) return;
    {
        const std::lock_guard<std::mutex> lock(gate->mutex);
        gate->host = nullptr;
    }
    if (content.wakes) content.wakes({});
    menu.reset();
    zoomMenus.reset();
    languages.reset();
    if (options.follows) options.follows->Unwatch(themeWatch);
    UnwatchGlassPreference(glassWatch);
    if (options.hosted) options.hosted(nullptr);
    if (content.hosted) content.hosted(nullptr);
}

//@own: defined where Impl is complete
OpenWindow::OpenWindow(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}

//@own: the host goes with its layers, whose release the content is told of
OpenWindow::~OpenWindow() {
    impl_->Leave();
    impl_->host.reset();
}

//@own: see the header
std::unique_ptr<OpenWindow> OpenWindow::Create(const std::filesystem::path& resources, WindowOptions options, WindowContent content, std::string* error) {
    auto impl = std::make_unique<Impl>(resources, std::move(options), std::move(content));
    if (!impl->Begin(error)) return nullptr;
    return std::unique_ptr<OpenWindow>(new OpenWindow(std::move(impl)));
}

//@own: the window on the screen, its menu published
void OpenWindow::Show() {
    Impl& impl = *impl_;
    if (!impl.options.activates) KeepWindowInactive();
    if (!impl.options.program.empty() && !impl.options.menus)
        impl.menu = std::make_unique<MainMenu>(AppMenus{}), impl.Publish();
    impl.host->Show();
}

//@own: see the header
Platform::WindowHost& OpenWindow::Host() { return *impl_->host; }
//@own: see the header
bool OpenWindow::Closed() const { return impl_->closed; }

//@own: a window alone on its thread
int RunWindow(const std::filesystem::path& resources, const WindowOptions& options, WindowContent content, std::string* error) {
    const std::unique_ptr<OpenWindow> window = OpenWindow::Create(resources, options, std::move(content), error);
    if (!window) return 1;
    window->Show();
    const int code = window->Host().RunShown();
    if (code != 0 && error != nullptr) *error = "a frame of the window failed";
    return code;
}

} // namespace Glassier::App
