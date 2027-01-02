#pragma once

// The settings window's content, laid out as macOS 27's System Settings (Notes\Settings\SettingsWindow26B131.md): a sidebar of 232 points
// listing the panes and the selected pane's grouped Form in the 508 beside it. Glassier's own: the panes and their rows (the stage's
// appearance and backdrop), each value a segmented control.
#include <GlassierApp/Dragging.h>
#include <GlassierApp/ToolTips.h>
#include <GlassierApp/LiquidGlassPreview.h>
#include <GlassierApp/SplitWindow.h>
#include <GlassierApp/Stage.h>
#include <GlassierApp/ViewPresenter.h>
#include <GlassierApp/Window.h>

#include <Glassier/Components/ControlParts.h>
#include <Glassier/Components/HostingView.h>
#include <Glassier/Components/LabelMeasure.h>
#include <Glassier/Components/MenuOverlay.h>
#include <Glassier/Components/Presentation.h>
#include <Glassier/Components/ScrollContainer.h>

#include <atomic>
#include <filesystem>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace Glassier::App {

// The window's body: 232 + 508 wide, 625 high (System Settings' default, section 2).
Size SettingsWindowBody();

// The window's toolbar as the traffic lights see it: shown, effective style 3 (unified, 52), the title hidden (section 33).
Window::TitlebarToolbar SettingsWindowToolbar();

// Whether the sidebar's list is first responder as the window opens: the window selects its first key view, and the list is its only one.
bool SettingsSidebarFocusedAtOpen();

// The sidebar's search (SettingsSidebarListState, section 40): not searching (0), searching with no text (1), results (2), none (3).
enum class SettingsSearchState { Idle = 0, Empty = 1, Results = 2, NoResults = 3 };
SettingsSearchState SettingsSearchStateOf(bool presented, const std::string& query, std::size_t matches);
// A pane of the sidebar: its title, its icon (a symbol in white on an enclosure of a colour), and what the detail shows: a Runtime element
// made when the pane is chosen, or, without one, the settings window's own pane `builtIn` (0 Appearance, 1 Wallpaper).
struct SidebarPane {
    std::string title;
    std::string symbol;
    Color enclosureLight, enclosureDark;
    std::function<Runtime::Element()> detail;
    int builtIn = -1;
    std::string section = {};   // the sidebar's section it is in: a header over the first of those that follow one another with the same one
};
// What a program's button in a pane opens over the settings window. All calls from the window's thread.
class ButtonPopover {
public:
    virtual ~ButtonPopover() = default;
    // Shows it about the button's rectangle, in body points; false and *error when it cannot be drawn.
    virtual bool Show(Rect button, Appearance appearance, std::shared_ptr<const Components::LabelMeasure> measure, std::string* error) = 0;
    // Its layers given back before the window's renderer goes.
    virtual void Release() = 0;
};
// A button at the trailing end under the Wallpaper pane's Form, for a program that has more to choose there (the lock screen's clock);
// `popover` makes what it opens over each window that shows the pane. None without a title.
struct WallpaperButton {
    std::string title;
    std::function<std::unique_ptr<ButtonPopover>(Platform::WindowHost&)> popover;
};
// The settings window's panes: Appearance and Wallpaper.
std::vector<SidebarPane> SettingsPanes();

// The panes the sidebar lists for a query: every pane when it is empty, else those whose title or section holds it, case ignored.
std::vector<int> SettingsSearchMatches(const std::string& query);
std::vector<int> SettingsSearchMatches(const std::string& query, const std::vector<SidebarPane>& panes);

// The panes visited (SettingsNavigationHistoryManager): a visit forgets those gone back over.
class SettingsHistory {
public:
    explicit SettingsHistory(int first) : panes_{first} {}
    void Visit(int pane);
    // The pane to go to, none at the end.
    std::optional<int> Back();
    std::optional<int> Forward();
    bool CanGoBack() const { return at_ > 0; }
    bool CanGoForward() const { return at_ + 1 < panes_.size(); }

private:
    std::vector<int> panes_;
    std::size_t at_ = 0;
};

// The Wallpaper pane's thumbnails, decoded once each (SettingsSurface.cpp).
class ViewInspector;
class WallpaperThumbnails;

class SettingsSurface {
public:
    // `panes` are the sidebar's; `contentBackground` false leaves the window's content background undrawn, the stage's backdrop under the
    // glass and the detail.
    SettingsSurface(std::filesystem::path resources, std::shared_ptr<Stage> stage, const std::string& pane = {}, std::vector<SidebarPane> panes = SettingsPanes(),
                    bool contentBackground = true, WallpaperButton button = {});
    // A sidebar that can be hidden, by a button in the toolbar and Control-Option-S, and goes when the window is too narrow (Settings' own is
    // fixed). Before the window is made.
    void SetSidebarCollapses();
    // Tab stops at every control of a pane (ViewOptions::fullKeyboardAccess).
    //@own: from the next frame on
    void SetFullKeyboardAccess(bool on) { fullKeyboardAccess_ = on; }
    // The window it is in, for the popovers over it and the sidebar that needs a wider one; null as the window goes.
    void SetHost(Platform::WindowHost* host);
    // The pane shown is made again on the next frame: what it shows changed elsewhere. Any thread.
    void Refresh() { stale_ = true; }
    // What RunWindow takes; it keeps this surface alive through the returned callbacks.
    WindowContent Content();

private:
    bool Layers(Platform::WindowRenderer& renderer, Render::Layer& parent, Size body, double scale, Appearance appearance, std::string* error);
    bool Pointer(const Platform::PointerEvent& event);
    bool PointTips(const Platform::PointerEvent& event);
    bool PointDrag(const Platform::PointerEvent& event);
    bool LiftDrag();
    bool CancelDrag();
    Runtime::DropOperation Drop(Runtime::DropPhase phase, Point point, const Runtime::Transfer& transfer);
    void Scroll(const Platform::ScrollEvent& event);
    Runtime::TouchTarget Touched(Point point);
    bool Key(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers);
    bool Text(const std::string& utf8);
    bool OverText(Point point);
    bool TakesPointer(Point point);
    void Choose(int pane);
    void Show(int pane);
    void Go(bool back);
    void ClearSearch(bool focus);
    std::vector<int> Listed() const;
    void Release();
    Components::HostingView& Detail();
    void ShowButtonPopover();
    std::optional<std::vector<Components::PresentationAt>> Describe();
    void ToggleSidebar();
    bool PointAtEdge(const Platform::PointerEvent& event);
    bool TypedElsewhere(Runtime::KeyModifiers modifiers);

    std::filesystem::path resources_;
    std::shared_ptr<Stage> stage_;
    std::recursive_mutex mutex_;   // what is presented describes the pane again within its own events
    std::vector<SidebarPane> panes_;
    SplitWindow window_;                 // the window's columns, and what is around their contents
    bool collapses_ = false;             // the sidebar can be hidden
    bool contentBackground_ = true;
    int pane_ = 0;
    SettingsHistory history_{0};
    bool active_ = true, fullKeyboardAccess_ = false;
    // The sidebar's list with its search field, the toolbar over the window and the chosen pane; `chrome_` is what the first two show and tell.
    struct Chrome;
    std::shared_ptr<Chrome> chrome_;
    std::unique_ptr<Components::HostingView> sidebar_, toolbar_, detail_;
    std::function<void()> wake_;   // what asks the window for a frame, from any thread
    // The search field's text, whether it is being searched in, a focus to give it once it is laid out, and how many searches were cleared.
    std::string query_;
    bool searching_ = false, focusSearch_ = false;
    int searches_ = 0;
    std::shared_ptr<const Components::LabelMeasure> measure_;
    // The measure being made, and why it was not: its font and symbols are read while the window is made.
    std::future<std::pair<std::shared_ptr<const Components::LabelMeasure>, std::string>> measuring_;
    // The Appearance pane's Liquid Glass picker (AppearancePreferencesFramework's GlassStylePicker, style .settings): drawn in the
    // place its Form row's leaf takes, on a layer of its own; `pickerFrame_` is that place in the body as the last frame laid it.
    LiquidGlassPreview glassPicker_;
    Render::Layer glassPickerRoot_;
    Rect pickerFrame_;
    Components::ControlLayers form_;
    bool sidebarFocused_ = SettingsSidebarFocusedAtOpen();
    bool fonts_ = false, moving_ = false;
    // The Form's position, kept while the pane is made again on another choice; a pane begins at its top.
    std::shared_ptr<Components::ScrollModel> detailScroll_ = std::make_shared<Components::ScrollModel>();
    std::shared_ptr<std::map<std::string, std::shared_ptr<Components::ScrollModel>>> shelves_ = std::make_shared<std::map<std::string, std::shared_ptr<Components::ScrollModel>>>();
    // The Wallpaper pane: its thumbnails, its pictures and rings over the Form, Freeform's canvas in the tiles that show it, the choices
    // the pane was made on (made again when the stage's differ: another program's, or a file chosen on the dialog's thread), and
    // whether the file dialog is open.
    std::shared_ptr<WallpaperThumbnails> thumbnails_;
    Components::ControlLayers wallpaper_;
    std::shared_ptr<Components::ScrollModel> sidebarScroll_ = std::make_shared<Components::ScrollModel>();
    std::vector<std::unique_ptr<Render::Layer>> gridHolders_;
    std::vector<std::unique_ptr<Components::CanvasDotGridLayers>> grids_;
    std::shared_ptr<StageChoices> shown_ = std::make_shared<StageChoices>();
    std::shared_ptr<std::atomic<bool>> choosing_ = std::make_shared<std::atomic<bool>>(false);
    // The colour dialog open for the Color row's well, and what the pane was last made with.
    // The colour the open dialog edits (SettingsSurface.cpp's ColourTarget), 0 while none is open.
    std::shared_ptr<std::atomic<int>> picking_ = std::make_shared<std::atomic<int>>(0);
    int pickingShown_ = 0;
    std::atomic<bool> stale_ {false};   // Refresh was called
    bool dark_ = false;   // the appearance the detail was made in
    // The menus the panes' controls open (a Picker's), drawn in the window over everything.
    Components::MenuOverlay menus_;
    ToolTips tips_;
    std::shared_ptr<ViewInspector> inspector_;
    // What the pane's views present over the window, and what they were last laid out in.
    ViewPresenter presenter_;
    std::pair<Size, Components::HostingEnvironment> laid_;
    Dragging dragging_{[this](Runtime::DropPhase phase, Point point, const Runtime::Transfer& transfer) { return Drop(phase, point, transfer); }};
    // The program's button under the Wallpaper pane and its popover, asked for by a press.
    WallpaperButton button_;
    std::unique_ptr<ButtonPopover> buttonPopover_;
    std::shared_ptr<bool> buttonAsked_ = std::make_shared<bool>(false);
};

} // namespace Glassier::App
