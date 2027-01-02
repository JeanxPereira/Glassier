#include <GlassierApp/App.h>
#include <GlassierApp/SplitWindow.h>
#include <GlassierApp/ViewPresenter.h>

#include <Glassier/Components/Alert.h>
#include <Glassier/Components/ControlParts.h>
#include <Glassier/Components/LayerParts.h>
#include <Glassier/Components/MenuOverlay.h>
#include <Glassier/Components/Menu.h>
#include <Glassier/Components/NavigationStack.h>
#include <Glassier/Components/Popover.h>
#include <Glassier/Components/SearchSuggestions.h>
#include <Glassier/Components/Sheet.h>
#include <Glassier/Window/MenuHost.h>
#include <Glassier/Window/PopoverHost.h>
#include <Glassier/Render/PathField.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <utility>

namespace Glassier::App {

namespace {

using Components::Presentation;
using Components::PresentationAt;
using Components::PresentationKind;
using What = std::shared_ptr<const Presentation>;

constexpr const char* kContent = "presented";

//@own: seconds on the steady clock
double Now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

//@own: the content at its own size
Runtime::Element Whole(const Presentation& what) {
    return Runtime::Element(*what.content).FixedSize(true, true).Id(kContent);
}

//@own: a panel over the window, which ends what is under it
bool IsModal(const PresentationAt& at) { return at.what->kind == PresentationKind::Sheet || at.what->kind == PresentationKind::Cover || at.what->kind == PresentationKind::Alert; }

//@own: what is presented is written as its view is
bool RightToLeft(const Presentation& what) { return what.environment.Get<Runtime::LayoutDirectionKey>() == Runtime::LayoutDirection::RightToLeft; }

//@own: arrowEdge is the side of the anchor the popover is on; a popover's preferred edge is its own side that has the arrow, the opposite
Material::PopoverEdge ArrowSide(const Presentation& what) {
    using Side = Material::PopoverEdge;
    Runtime::Edge edge = what.arrow;
    if (RightToLeft(what)) edge = edge == Runtime::Edge::Leading ? Runtime::Edge::Trailing : edge == Runtime::Edge::Trailing ? Runtime::Edge::Leading : edge;
    return edge == Runtime::Edge::Top ? Side::Bottom : edge == Runtime::Edge::Bottom ? Side::Top : edge == Runtime::Edge::Leading ? Side::Right : Side::Left;
}

//@own: a layer scaled about a point of its own frame, and faded; its transform is about its middle
void ScaleAbout(Render::Layer& layer, Point about, double scale, double opacity) {
    about.x -= layer.Fields().bounds.w * 0.5, about.y -= layer.Fields().bounds.h * 0.5;
    const std::array<double, 16> m{scale, 0, 0, 0, 0, scale, 0, 0, 0, 0, 1, 0, about.x * (1.0 - scale), about.y * (1.0 - scale), 0, 1};
    if (layer.Fields().transform != m) layer.SetTransform(m);
    layer.SetOpacity(static_cast<float>(std::clamp(opacity, 0.0, 1.0)));
}

//@own: the binding written once, when it does not say so already
void Dismiss(const Presentation& what) {
    if (what.shown.Get()) what.shown.Set(false);
    if (what.dismissed) what.dismissed();
}

} // namespace

struct ViewPresenter::Impl {
    // A popover that is open: its content, and where it is drawn, a popup of the host or the window's tree.
    struct Popover {
        std::uint64_t node = 0;
        What what;
        std::shared_ptr<Components::HostingView> view;
        Components::DismissAction dismiss;
        std::unique_ptr<Platform::PopoverHost> popup;
        std::unique_ptr<Platform::MenuHost> menus;   // over the popup
        Rect anchor{};
        Size size{};
        bool programs = false;   // the program ended it, not the person
        // In the tree.
        std::unique_ptr<Components::PopoverLayers> layers;
        std::unique_ptr<Components::ContentsLayer> shadow;
        std::string shadowKey;
        Render::Layer root;
        Components::PopoverPlacement placement{};
        std::vector<std::array<float, 4>> outline;
        double opened = 0.0;
        std::optional<double> closing;
        bool gone = false, pressed = false;
    };

    // A sheet or an alert: the window's content under it has no events.
    struct Sheet {
        std::uint64_t node = 0;
        What what;
        Components::AlertContent alert;   // the buttons end it after their action
        std::unique_ptr<Components::HostingView> view;
        Components::DismissAction dismiss;
        // A popover's view asked for it: the popover has ended, and its views stay as long as what they present.
        std::shared_ptr<Components::HostingView> from;
        Components::ControlLayers dim;     // over what is under it
        Components::ControlLayers glass;   // the window's, under the content
        Components::MenuOverlay menus;
        ViewPresenter over;   // what its own views present
        Render::Layer root, panel;
        Rect frame{};
        Size size{};
        double opened = 0.0;
        std::optional<double> closing;
        bool programs = false, menusReady = false;
        bool IsAlert() const { return what->kind == PresentationKind::Alert; }
    };

    // A search field's suggestions: under the field, on glass, the field keeping the keys.
    struct Suggestions {
        std::uint64_t node = 0;
        What what;
        std::unique_ptr<Components::HostingView> view;
        Components::GlassGroupLayer glass;
        Render::Layer root;
        Rect field{}, frame{};
        bool inside = false, pressed = false;
        bool Has(Point point) const { return point.x >= frame.x && point.x < frame.x + frame.width && point.y >= frame.y && point.y < frame.y + frame.height; }
    };

    // What the asynchronous calls hold: nothing is done once the presenter is gone.
    std::shared_ptr<Impl*> self = std::make_shared<Impl*>(this);
    Platform::WindowHost* host = nullptr;
    std::function<void()> wake;
    std::function<void(const Platform::PointerEvent&)> popoverPointer;
    std::function<std::optional<std::vector<PresentationAt>>()> describe;
    std::filesystem::path font, resources;
    Components::HostingEnvironment environment;
    std::unique_ptr<Popover> popover;
    std::unique_ptr<Sheet> modal;
    std::unique_ptr<Suggestions> offers;
    // Ended by the person: shown again only when its view asks again.
    std::vector<What> ended;
    Components::MenuOverlay menus;   // the tree's popover's
    bool menusReady = false;
    Size body{};
    double top = 0.0;   // the title bar's height

    ~Impl() { *self = nullptr; }

    void Later(std::function<void(Impl&)> run);
    void Frame();
    void Invalidate();

    bool Follow(const ViewPresenter::Frame& frame, const std::vector<PresentationAt>& wanted, std::string* error);
    bool Asks(const PresentationAt& at) const;
    void FollowPopover(const std::vector<PresentationAt>& wanted);
    void Catch();
    void Open(const PresentationAt& at);
    void OpenPopup();
    void ClosePopover(bool programs);
    void PopoverGone();
    void Measure(Popover& shown, Appearance appearance);
    Render::Layer* PopupLayers(Platform::WindowRenderer& renderer, const Rect& content, Appearance scheme, double scale, std::string* error);
    bool TreeLayers(const ViewPresenter::Frame& frame, std::string* error);
    void PopoverPointer(const Platform::PointerEvent& event);
    void AskedMenu();
    void OpenModal(const PresentationAt& at);
    void TakeModal();
    void Describe(Sheet& shown);
    void FollowModal(const std::vector<PresentationAt>& wanted);
    void CloseModal(bool programs);
    void ModalGone();
    bool ModalLayers(const ViewPresenter::Frame& frame, std::string* error);
    void ModalPointer(const Platform::PointerEvent& event);
    void ModalKey(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers);
    std::vector<PresentationAt> ModalPresents() const;
    Components::HostingEnvironment ModalEnvironment() const;
    bool FollowSuggestions(const ViewPresenter::Frame& frame, const std::vector<PresentationAt>& wanted, std::string* error);
    bool SuggestionsPointer(const Platform::PointerEvent& event);
    bool InTree() const { return popover && !popover->popup; }
};

//@own: run on the window's thread and not inside a frame, while the presenter is there
void ViewPresenter::Impl::Later(std::function<void(Impl&)> run) {
    if (host == nullptr) return;
    host->Perform([held = std::weak_ptr<Impl*>(self), run = std::move(run)] {
        const std::shared_ptr<Impl*> there = held.lock();
        if (there && *there) run(**there);
    });
}

//@own: the window drawn again
void ViewPresenter::Impl::Frame() {
    if (wake) wake();
}

//@own: the open popover drawn again
void ViewPresenter::Impl::Invalidate() {
    if (!popover) return;
    if (popover->popup) popover->popup->Invalidate();
    else Frame();
}

//@own: the content laid out for its size
void ViewPresenter::Impl::Measure(Popover& shown, Appearance appearance) {
    Components::HostingEnvironment with = environment;
    with.appearance = appearance;
    with.dismiss = shown.dismiss, with.rightToLeft = RightToLeft(*shown.what);
    shown.view->Layout(shown.size, with);
    const std::map<std::string, Rect> frames = shown.view->Frames();
    if (const auto at = frames.find(kContent); at != frames.end()) shown.size = {std::ceil(at->second.width), std::ceil(at->second.height)};
}

//@own: a popover made for the view that asks for one; its popup is shown between two messages
void ViewPresenter::Impl::Open(const PresentationAt& at) {
    popover = std::make_unique<Popover>();
    popover->node = at.node, popover->what = at.what, popover->anchor = at.frame;
    popover->view = std::make_shared<Components::HostingView>(Whole(*at.what), std::function<Rect(Size)>{}, at.what->environment);
    popover->dismiss.run = std::make_shared<const std::function<void()>>([held = std::weak_ptr<Impl*>(self)] {
        if (const std::shared_ptr<Impl*> there = held.lock(); there && *there) (*there)->ClosePopover(false);
    });
    Measure(*popover, environment.appearance);
    popover->opened = Now();
    if (host == nullptr || !Platform::WindowHost::HasPopups()) return;
    popover->popup = std::make_unique<Platform::PopoverHost>(*host);
    popover->menus = std::make_unique<Platform::MenuHost>(*host, font, resources);
    // Another thread's state asks for a frame through the wake.
    popover->view->SetWake([this, held = std::weak_ptr<Impl*>(self)] {
        if (held.lock()) Later([](Impl& impl) { impl.Invalidate(); });
    });
    Later([](Impl& impl) { impl.OpenPopup(); });
}

//@own: the popup over the window
void ViewPresenter::Impl::OpenPopup() {
    if (!popover || !popover->popup || popover->popup->Open()) return;
    Platform::PopoverRequest request;
    request.positioning = popover->anchor, request.content = popover->size, request.preferred = ArrowSide(*popover->what);
    request.layers = [this](Platform::WindowRenderer& renderer, const Rect& content, Appearance scheme, double scale, std::string* error) {
        return PopupLayers(renderer, content, scheme, scale, error);
    };
    request.pointer = [this](const Platform::PointerEvent& event) { PopoverPointer(event); };
    request.wheel = [this](Point position, double lines) {
        Runtime::ScrollEvent event;
        event.position = position, event.lines = lines;
        if (popover && popover->view->OnScroll(event, Now())) Invalidate();
    };
    request.windowKeys = true;
    request.moving = [this] { return popover && popover->view->NeedsFrame(); };
    request.wake = [this] { return popover ? popover->view->NextBlink() : std::nullopt; };
    request.closed = [this] { PopoverGone(); };
    std::string error;
    if (popover->popup->Show(std::move(request), environment.appearance, [](const std::function<void()>& run) { run(); }, &error)) return;
    std::fprintf(stderr, "popover: %s\n", error.c_str());
}

//@own: the content on the popup's renderer
Render::Layer* ViewPresenter::Impl::PopupLayers(Platform::WindowRenderer& renderer, const Rect& content, Appearance scheme, double scale, std::string* error) {
    if (!popover || !popover->view->PrepareLayers(renderer.Context(), font, resources, error)) return nullptr;
    Catch();
    const Size had = popover->size;
    environment.displayScale = scale;
    Measure(*popover, scheme);
    TakeModal();
    popover->view->UpdateLayers(renderer.Layers(), {content.width, content.height}, scale, Now());
    Components::SetLayerFrame(popover->root, content);
    Render::Layer* const inside[] = {&popover->view->Root()};
    Components::ArrangeSublayers(popover->root, inside);
    // A content of another size: the popup is placed again once this frame is over.
    if (had.width != popover->size.width || had.height != popover->size.height)
        Later([](Impl& impl) {
            if (impl.popover && impl.popover->popup) impl.popover->popup->Resize(impl.popover->size);
        });
    return &popover->root;
}

//@own: the popover's end begun
void ViewPresenter::Impl::ClosePopover(bool programs) {
    if (!popover || popover->closing) return;
    popover->programs = popover->programs || programs;
    if (popover->popup) {
        // One whose popup has not come yet does not come.
        if (!popover->popup->Open()) return PopoverGone();
        popover->popup->Close();
        return;
    }
    popover->closing = Now();
    Frame();
}

//@own: the binding and the view's owner told, what it was drawn with given back
void ViewPresenter::Impl::PopoverGone() {
    if (!popover || popover->gone) return;
    popover->gone = true;
    if (popover->menus) popover->menus->Release();
    popover->view->ReleaseLayers();
    if (!popover->programs) ended.push_back(popover->what);
    const What what = popover->what;
    const bool programs = popover->programs;
    // Its popup is still in the call that ended it.
    if (popover->popup)
        Later([gone = std::shared_ptr<Popover>(std::move(popover))](Impl&) mutable { gone.reset(); });
    popover.reset();
    if (!programs) Dismiss(*what);
    Frame();
}

//@own: whether a view asks for what the person has not ended
bool ViewPresenter::Impl::Asks(const PresentationAt& at) const { return at.what->asked && std::find(ended.begin(), ended.end(), at.what) == ended.end(); }

//@own: the open popover brought to what its view describes now, its content, its place or its end
void ViewPresenter::Impl::FollowPopover(const std::vector<PresentationAt>& wanted) {
    std::erase_if(ended, [&](const What& what) { return std::none_of(wanted.begin(), wanted.end(), [&](const PresentationAt& at) { return at.what == what && at.what->asked; }); });
    if (popover && !popover->closing) {
        const auto at = std::find_if(wanted.begin(), wanted.end(), [&](const PresentationAt& one) { return one.node == popover->node && one.what->kind == PresentationKind::Popover && Asks(one); });
        if (at == wanted.end()) {
            Later([](Impl& impl) { impl.ClosePopover(true); });
            if (InTree()) ClosePopover(true);
        } else {
            if (at->what != popover->what) {
                popover->what = at->what;
                popover->view->Show(Whole(*at->what));
                Later([](Impl& impl) { impl.Invalidate(); });
            }
            const Rect& to = at->frame;
            Rect& was = popover->anchor;
            if (was.x != to.x || was.y != to.y || was.width != to.width || was.height != to.height) {
                was = to;
                Later([](Impl& impl) {
                    if (impl.popover && impl.popover->popup) impl.popover->popup->Move(impl.popover->anchor);
                });
            }
        }
    }
}

//@own: what was written since the window's last frame described before a popup is drawn
void ViewPresenter::Impl::Catch() {
    if (!describe) return;
    if (const std::optional<std::vector<PresentationAt>> now = describe()) FollowPopover(*now), FollowModal(*now), Frame();
}

//@own: the popover that is open brought to what its view asks, or the next one opened
bool ViewPresenter::Impl::Follow(const ViewPresenter::Frame& frame, const std::vector<PresentationAt>& wanted, std::string* error) {
    environment = frame.environment, font = frame.font, resources = frame.resources, body = frame.body, top = frame.top;
    FollowPopover(wanted);
    if (!popover)
        for (const PresentationAt& at : wanted)
            if (at.what->kind == PresentationKind::Popover && Asks(at)) {
                Open(at);
                break;
            }
    if (!FollowSuggestions(frame, wanted, error)) return false;
    if (InTree() && !TreeLayers(frame, error)) return false;
    FollowModal(wanted);
    if (!modal)
        for (const PresentationAt& at : wanted)
            if (IsModal(at) && Asks(at)) {
                OpenModal(at);
                break;
            }
    return !modal || ModalLayers(frame, error);
}

// No motion: AppKit orders the list's window in and out.
//@own: the list under the field that asks for it, as tall as its rows or as the room under the field
bool ViewPresenter::Impl::FollowSuggestions(const ViewPresenter::Frame& frame, const std::vector<PresentationAt>& wanted, std::string* error) {
    const auto at = std::ranges::find_if(wanted, [](const PresentationAt& one) { return one.what->kind == PresentationKind::Suggestions && one.what->asked && one.what->content; });
    if (at == wanted.end()) {
        if (offers) offers->view->ReleaseLayers(), offers.reset();
        return true;
    }
    if (!offers || offers->node != at->node) {
        if (offers) offers->view->ReleaseLayers();
        offers = std::make_unique<Suggestions>();
        offers->node = at->node;
    }
    Suggestions& shown = *offers;
    const auto content = [&] { return Runtime::Element(*at->what->content).Id(kContent); };
    if (!shown.view) {
        shown.view = std::make_unique<Components::HostingView>(content(), std::function<Rect(Size)>{}, at->what->environment);
        shown.view->SetWake(wake);
    } else if (shown.what != at->what) {
        shown.view->Show(content());
    }
    shown.what = at->what, shown.field = at->frame;
    if (!shown.view->PrepareLayers(frame.renderer.Context(), font, resources, error)) return false;
    Components::HostingEnvironment with = environment;
    with.rightToLeft = RightToLeft(*shown.what);
    const Components::SuggestionsPlace place = Components::PlaceSuggestions(shown.field, frame.body);
    shown.view->Layout({place.width, place.room}, with);
    const std::map<std::string, Rect> frames = shown.view->Frames();
    const auto list = frames.find(kContent);
    const Size size{place.width, list == frames.end() ? 0.0 : std::ceil(list->second.height)};
    if (size.height != place.room) shown.view->Layout(size, with);
    const auto snapped = [&](double points) { return std::lround(points * frame.scale) / frame.scale; };
    shown.frame = {snapped(place.x), snapped(place.y), size.width, size.height};
    Components::SetLayerFrame(shown.root, shown.frame);
    shown.glass.Update(frame.renderer.Layers(), {{Components::MenuGlass(size, {0.0, 0.0}, environment.appearance, frame.scale, Components::SuggestionsCornerRadius)}, std::nullopt}, size);
    shown.view->UpdateLayers(frame.renderer.Layers(), size, frame.scale, frame.now);
    Render::Layer* const inside[] = {&shown.glass.Root(), &shown.view->Root()};
    Components::ArrangeSublayers(shown.root, inside);
    return true;
}

//@own: what a sheet or an alert shows, its description the view's now
void ViewPresenter::Impl::Describe(Sheet& shown) {
    const auto show = [&](Runtime::Element content) {
        if (shown.view) shown.view->Show(std::move(content));
        else shown.view = std::make_unique<Components::HostingView>(std::move(content), std::function<Rect(Size)>{}, shown.what->environment);
    };
    if (!shown.IsAlert()) return show(Whole(*shown.what).Environment<Components::InSheetKey>(true));
    shown.alert = shown.what->alert;
    if (!shown.alert.icon) {
        static const std::shared_ptr<const Image> icon = OwnIcon();
        shown.alert.icon = icon, shown.alert.iconKey = "program icon";
    }
    // Every button ends the alert, then does its own.
    for (Components::AlertButton& button : shown.alert.buttons)
        button.action = [this, held = std::weak_ptr<Impl*>(self), action = std::move(button.action)] {
            if (const std::shared_ptr<Impl*> there = held.lock(); there && *there) CloseModal(false);
            if (action) action();
        };
    show(Components::Alert(shown.alert).Id(kContent));
}

//@own: a sheet or an alert made for the view that asks for one, the window's popover ended first
void ViewPresenter::Impl::OpenModal(const PresentationAt& at) {
    modal = std::make_unique<Sheet>();
    Sheet& shown = *modal;
    shown.node = at.node, shown.what = at.what, shown.opened = Now();
    Describe(shown);
    shown.dismiss.run = std::make_shared<const std::function<void()>>([held = std::weak_ptr<Impl*>(self)] {
        if (const std::shared_ptr<Impl*> there = held.lock(); there && *there) (*there)->CloseModal(false);
    });
    shown.view->SetWake(wake);
    shown.over.SetWake(wake);
    shown.over.SetHost(host);
    shown.over.SetPopoverPointer(popoverPointer);
    // Its views are described by the window's, and then its own.
    shown.over.SetDescribe([this]() -> std::optional<std::vector<PresentationAt>> {
        if (!modal) return std::nullopt;
        if (describe)
            if (const std::optional<std::vector<PresentationAt>> now = describe()) FollowModal(*now);
        if (!modal || !modal->view->Stale()) return std::nullopt;
        modal->view->Layout(modal->size, ModalEnvironment());
        return ModalPresents();
    });
}

//@own: a sheet or an alert the popover's own views ask for is the window's, and the popover ends for it
void ViewPresenter::Impl::TakeModal() {
    if (modal || !popover || popover->closing) return;
    for (const PresentationAt& at : Components::PresentationsOf(popover->view->List(), {}))
        if (IsModal(at) && at.what->asked) {
            OpenModal(at);
            modal->from = popover->view;
            return ClosePopover(false);
        }
}

//@own: the window's, its dismiss the sheet's end
Components::HostingEnvironment ViewPresenter::Impl::ModalEnvironment() const {
    Components::HostingEnvironment with = environment;
    with.dismiss = modal->dismiss, with.rightToLeft = RightToLeft(*modal->what);
    return with;
}

//@own: what the views of the sheet present, where they are in the window
std::vector<PresentationAt> ViewPresenter::Impl::ModalPresents() const {
    const Point origin = modal->view->Origin();
    return Components::PresentationsOf(modal->view->List(), {origin.x + modal->frame.x, origin.y + modal->frame.y});
}

//@own: the sheet brought to what its view describes now, or to its end
void ViewPresenter::Impl::FollowModal(const std::vector<PresentationAt>& wanted) {
    if (!modal || modal->closing) return;
    if (modal->from && modal->from->Stale()) modal->from->Layout(modal->size, environment);
    const std::vector<PresentationAt> own = modal->from ? Components::PresentationsOf(modal->from->List(), {}) : wanted;
    const auto at = std::ranges::find_if(own, [&](const PresentationAt& one) { return one.node == modal->node && one.what->kind == modal->what->kind && Asks(one); });
    if (at == own.end()) return CloseModal(true);
    if (at->what == modal->what) return;
    modal->what = at->what;
    Describe(*modal);
}

//@own: its end begun; the binding is told now, so that its view may ask again
void ViewPresenter::Impl::CloseModal(bool programs) {
    if (!modal || modal->closing) return;
    modal->closing = Now();
    const What what = modal->what;
    if (!programs) ended.push_back(what);
    if (!programs && what->shown.Get()) what->shown.Set(false);
    Frame();
}

//@own: gone from the window, its owner told
void ViewPresenter::Impl::ModalGone() {
    const std::unique_ptr<Sheet> gone = std::move(modal);
    gone->over.Release();
    gone->view->ReleaseLayers();
    if (gone->what->dismissed) gone->what->dismissed();
    Frame();
}

//@own: what is under it dimmed, the panel on its glass at its place in the motion, what it presents and its menus
bool ViewPresenter::Impl::ModalLayers(const ViewPresenter::Frame& frame, std::string* error) {
    Sheet& shown = *modal;
    const bool still = host == nullptr;   // a picture has no clock
    const Components::SheetStyle style = shown.IsAlert() ? Components::SheetStyle::Alert : Components::SheetStyle::Sheet;
    const Components::SheetMotion motion = shown.closing ? Components::SheetCloseMotion(frame.now - *shown.closing, style, SystemReduceMotion())
                                                         : Components::SheetShowMotion(still ? 1.0e9 : frame.now - shown.opened, style);
    if (shown.closing && (motion.done || still)) return ModalGone(), true;
    Render::Context& context = frame.renderer.Context();
    Render::LayerContext& layers = frame.renderer.Layers();
    if (!shown.view->PrepareLayers(context, font, resources, error)) return false;
    if (!shown.menusReady && !shown.menus.Prepare(context, font, resources, error)) return false;
    shown.menusReady = true;
    shown.view->Layout(shown.size, ModalEnvironment());
    const std::map<std::string, Rect> frames = shown.view->Frames();
    if (const auto at = frames.find(kContent); at != frames.end()) shown.size = {std::ceil(at->second.width), std::ceil(at->second.height)};
    shown.frame = Components::PlaceSheet(shown.size, frame.body, shown.what->toolbar ? std::max(frame.top, UnifiedToolbarHeight()) : frame.top);
    const auto snapped = [&](double at) { return std::lround(at * frame.scale) / frame.scale; };
    shown.frame.x = snapped(shown.frame.x), shown.frame.y = snapped(shown.frame.y);

    const Size size{shown.frame.width, shown.frame.height};
    if (shown.IsAlert()) shown.glass.Update(layers, {}, std::vector<Components::ControlGlass>{{Components::WindowGlass(size, Components::AlertCornerRadius, environment.appearance, frame.scale), std::nullopt}}, size, frame.scale);
    else shown.glass.Update(layers, Components::SheetWindow(size, environment.appearance, frame.scale), {}, size, frame.scale);
    shown.view->UpdateLayers(layers, size, frame.scale, frame.now);
    Render::Layer* const inside[] = {&shown.glass.Root(), &shown.view->Root()};
    Components::ArrangeSublayers(shown.panel, inside);
    Components::SetLayerFrame(shown.panel, {shown.frame.x, shown.frame.y - motion.rise, size.width, size.height});
    ScaleAbout(shown.panel, {shown.frame.width * 0.5, shown.frame.height * 0.5}, motion.scale, motion.alpha);

    const Rect room{0.0, 0.0, frame.body.width, frame.body.height};
    shown.dim.Update(layers, Components::SheetUnderlay(frame.sheet.value_or(room), frame.sheet ? Components::SheetCornerRadius : 0.0, environment.appearance), {}, frame.body, frame.scale);
    shown.dim.Root().SetOpacity(static_cast<float>(motion.dimming));
    if (std::optional<Components::MenuRequest> asked = shown.view->TakeMenu()) {
        asked->at.x += shown.frame.x, asked->at.y += shown.frame.y;
        if (asked->below) asked->below->x += shown.frame.x, asked->below->y += shown.frame.y;
        shown.menus.Show(std::move(*asked), *environment.measure, room, environment.appearance, frame.scale, frame.now);
    }
    shown.menus.Step(frame.now);
    shown.menus.Update(layers, frame.body, frame.scale);
    ViewPresenter::Frame over = frame;
    over.environment = ModalEnvironment();
    if (!shown.IsAlert()) over.sheet = shown.frame;
    if (!shown.over.Update(over, shown.closing ? std::vector<PresentationAt>{} : ModalPresents(), error)) return false;
    std::vector<Render::Layer*> order{&shown.dim.Root(), &shown.panel};
    std::ranges::copy(shown.over.Layers(), std::back_inserter(order));
    order.push_back(&shown.menus.Root());
    Components::ArrangeSublayers(shown.root, order);
    Components::SetLayerFrame(shown.root, room);
    return true;
}

namespace {

//@own: an event to a view at a point of its own; the other button's press asks for its context menu
bool Told(Components::HostingView& view, const Platform::PointerEvent& event, Point at) {
    if (!Platform::OtherButton(event)) return view.OnPointer(Platform::PhaseOf(event.type), at, event.clicks, event.modifiers, Now());
    return event.button == 1 && event.type == Platform::PointerEvent::Type::Down && view.OnSecondaryPress(at);
}

} // namespace

// A press on the field leaves them there: it is where the caret goes.
//@own: the events over the list, and the end of it for a press elsewhere, which goes on to the window
bool ViewPresenter::Impl::SuggestionsPointer(const Platform::PointerEvent& event) {
    if (!offers) return false;
    using Type = Platform::PointerEvent::Type;
    Suggestions& shown = *offers;
    const bool inside = shown.Has(event.position) && event.type != Type::Leave, had = shown.inside;
    shown.inside = inside;
    Platform::PointerEvent local = event;
    local.position = {event.position.x - shown.frame.x, event.position.y - shown.frame.y};
    if (inside || shown.pressed) {
        shown.pressed = event.type == Type::Down || (shown.pressed && event.type != Type::Up && event.type != Type::Cancel);
        // What it runs may end the list.
        Told(*shown.view, local, local.position);
        Frame();
        return true;
    }
    if (had) {
        local.type = Type::Leave;
        Told(*shown.view, local, local.position);
        Frame();
    }
    const Rect& field = shown.field;
    const bool onField = event.position.x >= field.x && event.position.x < field.x + field.width && event.position.y >= field.y && event.position.y < field.y + field.height;
    if (event.type == Type::Down && !onField) shown.what->shown.Set(false), Frame();
    return false;
}

//@own: what it presents, its menu, then its own controls
void ViewPresenter::Impl::ModalPointer(const Platform::PointerEvent& event) {
    Sheet& shown = *modal;
    if (shown.closing) return;
    if (shown.over.Pointer(event)) return;
    if (shown.menus.Open()) return shown.menus.OnPointer(Platform::PhaseOf(event.type), event.position, Now());
    Told(*shown.view, event, {event.position.x - shown.frame.x, event.position.y - shown.frame.y});
}

//@own: what it presents, its menu, an alert's buttons by their keys, its controls, and Escape's end of a sheet
void ViewPresenter::Impl::ModalKey(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers) {
    Sheet& shown = *modal;
    if (shown.closing) return;
    if (shown.over.TakesKeys()) return shown.over.Key(key, phase, modifiers);
    if (shown.menus.Open()) return shown.menus.OnKey(key, phase, Now());
    if (shown.IsAlert())
        if (const std::optional<std::size_t> button = Components::AlertButtonFor(shown.alert, key, modifiers)) {
            // The content may be another once the action has run.
            if (const std::function<void()> action = shown.alert.buttons[*button].action; phase == Runtime::KeyPhase::Down) action();
            return;
        }
    if (shown.view->OnKey(key, phase, modifiers) || shown.IsAlert()) return;
    if (key == Runtime::Key::Escape && phase == Runtime::KeyPhase::Down) CloseModal(false);
}

//@own: the popover in the window's own tree, its glass over what the window shows, cut by the window's edges
bool ViewPresenter::Impl::TreeLayers(const ViewPresenter::Frame& frame, std::string* error) {
    const Components::PopoverMotion motion = popover->closing ? Components::PopoverCloseMotion(frame.now - *popover->closing) : Components::PopoverShowMotion(host ? frame.now - popover->opened : 1.0e9);
    if (popover->closing && motion.done) return PopoverGone(), true;
    Render::Context& context = frame.renderer.Context();
    if (!popover->view->PrepareLayers(context, font, resources, error)) return false;
    if (!menusReady && !menus.Prepare(context, font, resources, error)) return false;
    menusReady = true;
    if (!popover->layers) popover->layers = Components::PopoverLayers::Create(context), popover->shadow = std::make_unique<Components::ContentsLayer>(context);
    Measure(*popover, popover->layers->Adapted().value_or(environment.appearance));
    const Rect room{0.0, 0.0, frame.body.width, frame.body.height};
    Components::PopoverPlacement& placed = popover->placement;
    placed = Components::PlacePopover(popover->anchor, popover->size, ArrowSide(*popover->what), room, room);
    const auto snapped = [&](double at) { return std::lround(at * frame.scale) / frame.scale; };
    placed.frame.x = snapped(placed.frame.x), placed.frame.y = snapped(placed.frame.y);
    popover->outline = Render::FlattenPath(Material::PopoverPath({0.0, 0.0, placed.frame.width, placed.frame.height}, placed.edge, placed.position), frame.scale);
    const Rect content = placed.Content(), inFrame{content.x - placed.frame.x, content.y - placed.frame.y, content.width, content.height};
    TakeModal();
    popover->view->UpdateLayers(frame.renderer.Layers(), {content.width, content.height}, frame.scale, frame.now);
    Components::SetLayerFrame(popover->view->Root(), inFrame);
    if (!popover->layers->Update(frame.renderer.Layers(), placed, {}, {}, environment.appearance, frame.scale, &popover->view->Root(), frame.now, error)) return false;
    const std::string key = "popover shadow " + std::to_string(placed.frame.width) + " " + std::to_string(placed.frame.height) + " " + std::to_string(static_cast<int>(placed.edge)) + " " +
                            std::to_string(placed.position) + " " + std::to_string(static_cast<int>(environment.appearance)) + " " + std::to_string(frame.scale);
    if (key != popover->shadowKey) {
        popover->shadowKey = key;
        const Components::PopoverShadow shadow = Components::PopoverShadowOf(placed, environment.appearance, ActiveState::Active, frame.scale);
        popover->shadow->Show(key, shadow.image, static_cast<int>(-shadow.marginPx.left), static_cast<int>(-shadow.marginPx.top), frame.scale);
    }
    Render::Layer* const inside[] = {&popover->shadow->Root(), &popover->layers->Root()};
    Components::ArrangeSublayers(popover->root, inside);
    Components::SetLayerFrame(popover->root, placed.frame);
    ScaleAbout(popover->root, placed.pivot, motion.scale, motion.alpha);
    if (std::optional<Components::MenuRequest> asked = popover->view->TakeMenu()) {
        // The view's points are the content's.
        asked->at.x += content.x, asked->at.y += content.y;
        if (asked->below) asked->below->x += content.x, asked->below->y += content.y;
        menus.Show(std::move(*asked), *environment.measure, room, environment.appearance, frame.scale, frame.now);
    }
    menus.Step(frame.now);
    menus.Update(frame.renderer.Layers(), frame.body, frame.scale);
    return true;
}

//@own: a pointer event in the content's points
void ViewPresenter::Impl::PopoverPointer(const Platform::PointerEvent& event) {
    if (!popover) return;
    const bool wanted = Told(*popover->view, event, event.position);
    AskedMenu();
    if (wanted || (popover && popover->view->NeedsFrame())) Invalidate();
    const std::optional<Rect> content = popover && popover->popup ? popover->popup->Content() : std::nullopt;
    if (!content || !popoverPointer) return;
    Platform::PointerEvent at = event;
    at.position = {event.position.x + content->x, event.position.y + content->y};
    popoverPointer(at);
}

//@own: a menu a control of the popup's content asked for, over the popup
void ViewPresenter::Impl::AskedMenu() {
    if (!popover || !popover->popup) return;
    std::optional<Components::MenuRequest> asked = popover->view->TakeMenu();
    const std::optional<Rect> content = popover->popup->Content();
    if (!asked || !content || !environment.measure) return;
    asked->at.x += content->x, asked->at.y += content->y;
    if (asked->below) asked->below->x += content->x, asked->below->y += content->y;
    std::string error;
    const auto perform = [this, held = std::weak_ptr<Impl*>(self)](const std::function<void()>& run) {
        run();
        if (held.lock()) Invalidate();
    };
    if (!popover->menus->Show(std::move(*asked), *environment.measure, environment.appearance, perform, &error, 1)) std::fprintf(stderr, "menu: %s\n", error.c_str());
}

//@own: nothing presented
ViewPresenter::ViewPresenter() : impl_(std::make_unique<Impl>()) {}
//@own: what is open goes with it
ViewPresenter::~ViewPresenter() = default;

//@own: the window popups are of
void ViewPresenter::SetHost(Platform::WindowHost* host) {
    if (host == nullptr) impl_->popover.reset();
    if (impl_->modal) impl_->modal->over.SetHost(host);
    impl_->host = host;
}

//@own: see the header
void ViewPresenter::SetWake(std::function<void()> wake) { impl_->wake = std::move(wake); }

//@own: see the header
void ViewPresenter::SetDescribe(std::function<std::optional<std::vector<PresentationAt>>()> describe) { impl_->describe = std::move(describe); }

//@own: see the header
bool ViewPresenter::Update(const Frame& frame, const std::vector<PresentationAt>& wanted, std::string* error) { return impl_->Follow(frame, wanted, error); }

//@own: the tree's popover and its menus, the sheet over them
std::vector<Render::Layer*> ViewPresenter::Layers() {
    std::vector<Render::Layer*> out;
    if (impl_->offers) out.push_back(&impl_->offers->root);
    if (impl_->InTree()) out.push_back(&impl_->popover->root), out.push_back(&impl_->menus.Root());
    if (impl_->modal) out.push_back(&impl_->modal->root);
    return out;
}

//@own: see the header
bool ViewPresenter::Modal() const { return impl_->modal != nullptr; }

//@own: a popup's pointer comes by the popup
bool ViewPresenter::TakesPointer() const { return impl_->modal || (impl_->InTree() && !impl_->popover->closing); }

//@own: see the header
bool ViewPresenter::TakesPointer(Point point) const { return TakesPointer() || (impl_->offers && (impl_->offers->pressed || impl_->offers->Has(point))); }

//@own: a sheet leaves the title bar over it to the window
bool ViewPresenter::Covers(Point point) const {
    const Impl& impl = *impl_;
    if (!impl.modal) return TakesPointer(point);
    if (point.y >= impl.top || impl.modal->menus.Open()) return true;
    const Rect& frame = impl.modal->frame;
    return point.y >= frame.y && point.x >= frame.x && point.x < frame.x + frame.width;
}

//@own: see the header
bool ViewPresenter::LeavesToolbar() const {
    const Impl::Sheet* const modal = impl_->modal.get();
    return modal && !modal->closing && modal->what->toolbar && !modal->menus.Open();
}
//@own: see the header
bool ViewPresenter::LeavesToolbar(Point point, double height) const {
    if (!LeavesToolbar() || point.y >= height) return false;
    const Rect& frame = impl_->modal->frame;
    return !(point.y >= frame.y && point.x >= frame.x && point.x < frame.x + frame.width);
}

//@own: a sheet's, or an open popover's
bool ViewPresenter::TakesKeys() const { return impl_->modal || (impl_->popover && !impl_->popover->closing); }

//@own: a menu's, the popover's inside it, and its end for a press outside
bool ViewPresenter::Pointer(const Platform::PointerEvent& event) {
    Impl& impl = *impl_;
    if (impl.modal) return impl.ModalPointer(event), impl.Frame(), true;
    if (!impl.InTree() || impl.popover->closing) return impl.SuggestionsPointer(event);
    using Type = Platform::PointerEvent::Type;
    impl.Frame();
    if (impl.menus.Open()) return impl.menus.OnPointer(Platform::PhaseOf(event.type), event.position, Now()), true;
    Impl::Popover& shown = *impl.popover;
    const Point in{event.position.x - shown.placement.frame.x, event.position.y - shown.placement.frame.y};
    const bool inside = Render::PathWinding(shown.outline, in) != 0;
    if (event.type == Type::Down && !inside) return impl.ClosePopover(false), true;
    if (event.type == Type::Down) shown.pressed = true;
    Platform::PointerEvent local = event;
    const Rect content = shown.placement.Content();
    local.position = {event.position.x - content.x, event.position.y - content.y};
    if (!inside && !shown.pressed && event.type == Type::Move) local.type = Type::Leave;
    if (event.type == Type::Up || event.type == Type::Cancel) shown.pressed = false;
    impl.PopoverPointer(local);
    return true;
}

//@own: a menu's, the content's, and Escape's end of a popover
void ViewPresenter::Key(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers) {
    Impl& impl = *impl_;
    if (impl.modal) return impl.ModalKey(key, phase, modifiers), impl.Frame();
    if (!impl.popover) return;
    if (impl.InTree() && impl.menus.Open()) return impl.menus.OnKey(key, phase, Now()), impl.Frame();
    const bool taken = impl.popover->view->OnKey(key, phase, modifiers);
    impl.AskedMenu();
    if (!taken && key == Runtime::Key::Escape && phase == Runtime::KeyPhase::Down) return impl.ClosePopover(false);
    if (taken) impl.Invalidate();
}

//@own: typed into the content
void ViewPresenter::Text(const std::string& utf8) {
    if (Impl::Sheet* const modal = impl_->modal.get()) {
        if (modal->over.TakesKeys()) modal->over.Text(utf8);
        else if (!modal->closing && !modal->menus.Open()) modal->view->Input().Text(utf8);
        return impl_->Frame();
    }
    if (impl_->popover && impl_->popover->view->Input().Text(utf8)) impl_->Invalidate();
}

//@own: composed in the content
void ViewPresenter::Compose(const std::string& utf8, std::size_t caret) {
    if (Impl::Sheet* const modal = impl_->modal.get()) {
        if (modal->over.TakesKeys()) modal->over.Compose(utf8, caret);
        else if (!modal->closing) modal->view->Input().Composition(utf8, caret);
        return impl_->Frame();
    }
    if (impl_->popover && impl_->popover->view->Input().Composition(utf8, caret)) impl_->Invalidate();
}

//@own: the content's caret in the body's points
std::optional<Rect> ViewPresenter::Caret() const {
    const Impl& impl = *impl_;
    if (impl.modal) {
        if (impl.modal->over.TakesKeys()) return impl.modal->over.Caret();
        std::optional<Rect> caret = impl.modal->menus.Open() ? std::nullopt : impl.modal->view->Input().Caret();
        if (caret) caret->x += impl.modal->frame.x, caret->y += impl.modal->frame.y;
        return caret;
    }
    if (!impl.popover) return std::nullopt;
    std::optional<Rect> caret = impl.popover->view->Input().Caret();
    const std::optional<Rect> content = impl.popover->popup ? impl.popover->popup->Content() : impl.popover->placement.Content();
    if (!caret || !content) return std::nullopt;
    caret->x += content->x, caret->y += content->y;
    return caret;
}

//@own: a menu's, else the content's
bool ViewPresenter::Scroll(const Platform::ScrollEvent& event) {
    Impl& impl = *impl_;
    if (impl.modal) {
        Impl::Sheet& shown = *impl.modal;
        impl.Frame();
        if (shown.over.Scroll(event)) return true;
        if (shown.menus.Open()) return shown.menus.OnWheel(event.position, event.lines, Now()), true;
        Platform::ScrollEvent local = event;
        local.position = {event.position.x - shown.frame.x, event.position.y - shown.frame.y};
        shown.view->OnScroll(local, Now());
        return true;
    }
    if (!impl.InTree() || impl.popover->closing) {
        if (!impl.offers || !impl.offers->Has(event.position)) return false;
        Platform::ScrollEvent local = event;
        local.position = {event.position.x - impl.offers->frame.x, event.position.y - impl.offers->frame.y};
        impl.offers->view->OnScroll(local, Now());
        return impl.Frame(), true;
    }
    impl.Frame();
    if (impl.menus.Open()) return impl.menus.OnWheel(event.position, event.lines, Now()), true;
    Platform::ScrollEvent local = event;
    const Rect content = impl.popover->placement.Content();
    local.position = {event.position.x - content.x, event.position.y - content.y};
    impl.popover->view->OnScroll(local, Now());
    return true;
}

//@own: as Scroll goes
std::optional<Runtime::TouchTarget> ViewPresenter::Touched(Point point) {
    Impl& impl = *impl_;
    const auto in = [&](Components::HostingView& view, const Rect& frame) { return view.Touched({point.x - frame.x, point.y - frame.y}); };
    if (impl.modal) {
        Impl::Sheet& shown = *impl.modal;
        if (const std::optional<Runtime::TouchTarget> over = shown.over.Touched(point)) return over;
        return shown.menus.Open() ? Runtime::TouchTarget{} : in(*shown.view, shown.frame);
    }
    if (!impl.InTree() || impl.popover->closing) return impl.offers && impl.offers->Has(point) ? std::optional(in(*impl.offers->view, impl.offers->frame)) : std::nullopt;
    return impl.menus.Open() ? Runtime::TouchTarget{} : in(*impl.popover->view, impl.popover->placement.Content());
}

//@own: two fingers over what is presented; true when they are not for what is under it
bool ViewPresenter::Transform(const Runtime::TransformEvent& event) {
    Impl& impl = *impl_;
    Components::HostingView* view = nullptr;
    Rect frame{};
    if (impl.modal) {
        if (impl.modal->over.Transform(event)) return true;
        view = impl.modal->view.get(), frame = impl.modal->frame;
    } else if (impl.InTree() && !impl.popover->closing) view = impl.popover->view.get(), frame = impl.popover->placement.Content();
    if (view == nullptr) return false;
    Runtime::TransformEvent local = event;
    local.center = {event.center.x - frame.x, event.center.y - frame.y};
    view->OnTransform(local, Now());
    return impl.Frame(), true;
}

//@own: one that goes is no longer there
void ViewPresenter::Accessibility(std::vector<Runtime::AccessibilityNode>& tree, std::uint64_t space) {
    Impl& impl = *impl_;
    const auto over = [&](std::vector<Runtime::AccessibilityNode> menus) {
        if (menus.empty()) return;
        Runtime::Unfocus(tree);
        std::ranges::move(menus, std::back_inserter(tree));
    };
    if (impl.modal && !impl.modal->closing) {
        Impl::Sheet& shown = *impl.modal;
        Runtime::AccessibilityNode dialog;
        dialog.id = {space, shown.node, 0}, dialog.role = Runtime::AccessibilityRole::Dialog, dialog.modal = true, dialog.frame = shown.frame;
        if (shown.IsAlert()) dialog.label = shown.alert.message;
        else dialog.cancel = [&impl] { impl.CloseModal(false); };
        dialog.children = shown.view->Accessibility(space + 1, {shown.frame.x, shown.frame.y});
        tree.clear();
        tree.push_back(std::move(dialog));
        shown.over.Accessibility(tree, space + 8);
        return over(shown.menus.Accessibility(space + 2, Now()));
    }
    if (impl.offers) {
        Runtime::AccessibilityNode list;
        list.id = {space + 6, impl.offers->node, 0}, list.role = Runtime::AccessibilityRole::List, list.frame = impl.offers->frame;
        list.children = impl.offers->view->Accessibility(space + 7, {impl.offers->frame.x, impl.offers->frame.y});
        tree.push_back(std::move(list));
    }
    if (!impl.popover || impl.popover->closing || impl.popover->gone) return;
    Impl::Popover& shown = *impl.popover;
    const std::optional<Rect> content = shown.popup ? shown.popup->Content() : shown.placement.Content();
    if (!content) return;
    Runtime::AccessibilityNode popover;
    popover.id = {space + 3, shown.node, 0}, popover.role = Runtime::AccessibilityRole::Dialog, popover.frame = *content;
    popover.cancel = [&impl] { impl.ClosePopover(false); };
    popover.children = shown.view->Accessibility(space + 4, {content->x, content->y});
    Runtime::Unfocus(tree);
    tree.push_back(std::move(popover));
    over(shown.menus ? shown.menus->Accessibility(space + 5) : impl.menus.Accessibility(space + 5, Now()));
}

//@own: a popup is drawn apart from the window's frames
void ViewPresenter::Acted() {
    impl_->AskedMenu();
    impl_->Invalidate();
}

//@own: see the header
Components::HostingView* ViewPresenter::ModalView(Point* corner) const {
    const Impl::Sheet* const modal = impl_->modal.get();
    if (!modal || modal->closing || modal->menus.Open()) return nullptr;
    if (modal->over.TakesPointer()) return modal->over.ModalView(corner);
    *corner = {modal->frame.x, modal->frame.y};
    return modal->view.get();
}

//@own: see the header
void ViewPresenter::SetPopoverPointer(std::function<void(const Platform::PointerEvent&)> told) { impl_->popoverPointer = std::move(told); }

//@own: see the header
Components::HostingView* ViewPresenter::PopoverView(Point* corner) const {
    if (const Impl::Sheet* const modal = impl_->modal.get()) return modal->closing ? nullptr : modal->over.PopoverView(corner);
    if (!impl_->popover || impl_->popover->closing) return nullptr;
    if (impl_->InTree() && impl_->menus.Open()) return nullptr;
    const std::optional<Rect> content = impl_->popover->popup ? impl_->popover->popup->Content() : std::optional(impl_->popover->placement.Content());
    if (!content) return nullptr;
    *corner = {content->x, content->y};
    return impl_->popover->view.get();
}

//@own: see the header
std::optional<Runtime::InputRouter::HelpAt> ViewPresenter::Help(Point point) const {
    const Impl::Sheet* const modal = impl_->modal.get();
    if (!modal && impl_->InTree()) {
        Point corner{};
        Components::HostingView* const view = PopoverView(&corner);
        return view ? view->Input().Help({point.x - corner.x, point.y - corner.y}) : std::nullopt;
    }
    if (!modal || modal->closing || modal->menus.Open()) return std::nullopt;
    if (modal->over.TakesPointer()) return modal->over.Help(point);
    return modal->view->Input().Help({point.x - modal->frame.x, point.y - modal->frame.y});
}

//@own: text of the content under the pointer
bool ViewPresenter::OverText(Point point) const {
    if (const Impl::Sheet* const modal = impl_->modal.get()) {
        if (modal->over.TakesPointer()) return modal->over.OverText(point);
        return !modal->menus.Open() && modal->view->Input().OverText({point.x - modal->frame.x, point.y - modal->frame.y});
    }
    if (!impl_->InTree() || impl_->menus.Open()) return false;
    const Rect content = impl_->popover->placement.Content();
    return impl_->popover->view->Input().OverText({point.x - content.x, point.y - content.y});
}

//@own: an edge of the content under the pointer
std::optional<Runtime::ResizeCursor> ViewPresenter::Resizes(Point point) const {
    if (const Impl::Sheet* const modal = impl_->modal.get()) {
        if (modal->over.TakesPointer()) return modal->over.Resizes(point);
        return modal->menus.Open() ? std::nullopt : modal->view->Input().Resizes({point.x - modal->frame.x, point.y - modal->frame.y});
    }
    if (!impl_->InTree() || impl_->menus.Open()) return std::nullopt;
    const Rect content = impl_->popover->placement.Content();
    return impl_->popover->view->Input().Resizes({point.x - content.x, point.y - content.y});
}

//@own: a popup draws itself
bool ViewPresenter::Moving() const {
    const Impl& impl = *impl_;
    if (impl.host == nullptr) return false;
    if (impl.offers && impl.offers->view->NeedsFrame()) return true;
    if (const Impl::Sheet* const modal = impl.modal.get())
        if (modal->closing || Now() - modal->opened < Components::SheetSeconds + 0.05 || modal->view->NeedsFrame() || modal->menus.NeedsFrame() || modal->over.Moving()) return true;
    if (!impl.InTree()) return false;
    const bool coming = !Components::PopoverShowMotion(Now() - impl.popover->opened).done;
    return coming || impl.popover->closing || impl.popover->view->NeedsFrame() || impl.menus.NeedsFrame() || (impl.popover->layers && impl.popover->layers->Adapting());
}

//@own: the caret's blink in the tree
std::optional<double> ViewPresenter::Wake() const {
    if (impl_->modal) {
        const std::optional<double> own = impl_->modal->view->NextBlink(), over = impl_->modal->over.Wake();
        return own && over ? std::min(*own, *over) : own ? own : over;
    }
    return impl_->InTree() ? impl_->popover->view->NextBlink() : std::nullopt;
}

//@own: the window's renderer goes, and its popups'
void ViewPresenter::Release() {
    Impl& impl = *impl_;
    if (impl.offers) impl.offers->view->ReleaseLayers(), impl.offers.reset();
    if (impl.popover) {
        impl.popover->view->ReleaseLayers();
        if (impl.popover->popup) impl.popover->popup->Release();
        if (impl.popover->menus) impl.popover->menus->Release();
        impl.popover->layers.reset(), impl.popover->shadow.reset(), impl.popover->shadowKey.clear();
        Components::ArrangeSublayers(impl.popover->root, {});
    }
    if (Impl::Sheet* const modal = impl.modal.get()) {
        modal->view->ReleaseLayers();
        modal->dim.Release(), modal->glass.Release(), modal->menus.Release(), modal->over.Release();
        modal->menusReady = false;
        Components::ArrangeSublayers(modal->panel, {}), Components::ArrangeSublayers(modal->root, {});
    }
    impl.menus.Release();
    impl.menusReady = false;
}

} // namespace Glassier::App
