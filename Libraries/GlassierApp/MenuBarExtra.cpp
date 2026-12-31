#include "OverlayLive.h"

#include <GlassierApp/App.h>
#include <GlassierApp/MenuBarExtra.h>
#include <GlassierApp/OverlayRun.h>

#include <Glassier/Asset/Locations.h>
#include <Glassier/Components/HostingView.h>
#include <Glassier/Components/LayerParts.h>
#include <Glassier/Components/MenuOverlay.h>
#include <Glassier/Runtime/Layout.h>
#include <Glassier/Symbol/Glyph.h>
#include <Glassier/Symbol/SymbolCatalog.h>
#include <Glassier/Window/OverlayHost.h>
#include <Glassier/Window/TrayIcon.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>
#include <utility>

namespace Glassier::App {

namespace {

constexpr const char* kContent = "extra";
constexpr double kShadow = 64.0;     // the room around the panel its shadow is drawn in
constexpr double kReopens = 1.0;     // a press on the picture that closed the panel ends within this, and does not open it again
constexpr double kMenuAcross = 10.0; // the menu's edge from the item's: NSPopUpMenuTitleOffset

//@own: seconds on the steady clock
double Now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

//@own: whether a point is in a rectangle
bool Has(const Rect& r, Point p) { return p.x >= r.x && p.y >= r.y && p.x < r.x + r.width && p.y < r.y + r.height; }

// The view at its own height, or offered the most the panel may have when that is less.
struct PanelLayout final : Runtime::LayoutSpec {
    double height = 0.0;   // 0: its own
    //@own: the width it is offered, and the least of its height and the room
    Size SizeThatFits(const Runtime::ProposedSize& proposal, std::span<Runtime::LayoutChild* const> children, const Runtime::LayoutContext&) const override {
        const double width = proposal.width.value_or(ExtraPanelWidth), most = proposal.height.value_or(std::numeric_limits<double>::infinity());
        const double own = height > 0.0 ? height : children[0]->SizeThatFits({width, std::nullopt}).height;
        return {width, std::min(own, most)};
    }
    //@own: over the whole panel
    std::vector<Runtime::Placement> Place(const Rect& bounds, const Runtime::ProposedSize&, std::span<Runtime::LayoutChild* const> children, const Runtime::LayoutContext&) const override {
        const Runtime::ProposedSize offered{bounds.width, bounds.height};
        const Size size = children[0]->SizeThatFits(offered);
        return {{{bounds.x + (bounds.width - size.width) * 0.5, bounds.y, size.width, size.height}, offered}};
    }
};

// What an extra opens, drawn over a surface that covers the screen: its menu, or its panel with the menus of its views.
class ExtraSurface {
public:
    ExtraSurface(std::filesystem::path resources, MenuBarExtra extra, MenuBarExtraHost::Program program)
        : resources_(std::move(resources)), font_(Asset::SystemFont(resources_)), extra_(std::move(extra)), program_(std::move(program)) {
        dismiss_.run = std::make_shared<const std::function<void()>>([this] {
            End();
            if (wake_) wake_();
        });
    }
    ExtraSurface(const ExtraSurface&) = delete;
    ExtraSurface& operator=(const ExtraSurface&) = delete;

    void SetWake(std::function<void()> wake) {
        wake_ = std::move(wake);
        if (view_) view_->SetWake(wake_);
    }

    //@own: opened with the next frame
    void Begin() { begins_ = true, open_ = true; }
    //@own: the panel gone, or the menu on its way
    void End() {
        if (extra_.content) open_ = false;
        else if (menus_.Open()) menus_.OnKey(Runtime::Key::Escape, Runtime::KeyPhase::Down, Now());
        else open_ = false;
    }
    // False once there is nothing of it to show.
    bool Open() const { return open_; }
    // The panel, with room for its shadow; none while all of the surface is in use.
    std::optional<Rect> Shows() const {
        if (!extra_.content || menus_.Open() || menus_.NeedsFrame()) return std::nullopt;
        return Rect{frame_.x - kShadow, frame_.y - kShadow, frame_.width + 2.0 * kShadow, frame_.height + 2.0 * kShadow};
    }
    std::optional<std::vector<Platform::OverlayShape>> Takes() const {
        if (!Shows()) return std::nullopt;
        return std::vector<Platform::OverlayShape>{{frame_, ExtraPanelRadius}};
    }

    //@own: what is open at this frame, its layers under `parent`; `work` and `item` in the surface's points
    bool Layers(Render::Context& context, Render::LayerContext& layers, Render::Layer& parent, Size body, const Rect& work, const Rect& item, double scale, Appearance appearance,
                std::string* error) {
        const double now = Now();
        if (!measure_) measure_ = Components::MakeSystemLabelMeasure(font_, error, resources_);
        if (!measure_ || !menus_.Prepare(context, font_, resources_, error)) return false;
        std::vector<Render::Layer*> order;
        const bool begins = std::exchange(begins_, false);
        if (extra_.content) {
            if (!Panel(context, layers, work, item, scale, appearance, now, error)) return false;
            order.push_back(&root_);
        } else if (begins) {
            OpenMenu(work, item, scale, appearance, now);
        }
        menus_.Step(now);
        if (!extra_.content && !menus_.Open() && !menus_.NeedsFrame()) open_ = false;
        menus_.Update(layers, body, scale);
        order.push_back(&menus_.Root());
        Components::ArrangeSublayers(parent, order);
        return true;
    }

    //@own: an open menu's, else the panel's
    bool Pointer(const Platform::PointerEvent& event) {
        if (menus_.Open()) return menus_.OnPointer(Platform::PhaseOf(event.type), event.position, Now()), true;
        if (!view_) return false;
        const Point at{event.position.x - frame_.x, event.position.y - frame_.y};
        if (!Platform::OtherButton(event)) return view_->OnPointer(Platform::PhaseOf(event.type), at, event.clicks, event.modifiers, Now());
        return event.button == 1 && event.type == Platform::PointerEvent::Type::Down && view_->OnSecondaryPress(at);
    }
    //@own: the same; Escape that nothing took closes the panel
    bool Key(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers) {
        if (menus_.Open()) return menus_.OnKey(key, phase, Now()), true;
        if (view_ && view_->OnKey(key, phase, modifiers)) return true;
        if (key != Runtime::Key::Escape || phase != Runtime::KeyPhase::Down) return false;
        return End(), true;
    }
    void Modifiers(Runtime::KeyModifiers held) {
        if (menus_.Open()) menus_.Hold(held, Now());
    }
    void Text(const std::string& utf8) {
        if (!menus_.Open() && view_) view_->Input().Text(utf8);
    }
    //@own: the wheel over the panel
    void Scroll(Platform::ScrollEvent event) {
        if (menus_.Open()) return menus_.OnWheel(event.position, event.lines, Now());
        if (!view_) return;
        event.position.x -= frame_.x, event.position.y -= frame_.y;
        view_->OnScroll(event, Now());
    }
    bool OverText(Point point) const { return !menus_.Open() && view_ && Has(frame_, point) && view_->Input().OverText({point.x - frame_.x, point.y - frame_.y}); }
    bool Moving() const { return menus_.NeedsFrame() || (view_ && view_->NeedsFrame()); }
    std::optional<double> Wake() const { return view_ ? view_->NextBlink() : std::nullopt; }
    void Release() {
        if (view_) view_->ReleaseLayers();
        glass_.reset();
        menus_.Release();
    }

private:
    //@own: the items as they are now, at the picture
    void OpenMenu(const Rect& work, const Rect& item, double scale, Appearance appearance, double now) {
        Components::MenuRequest request;
        if (extra_.menu) request.items = extra_.menu(program_.openWindow);
        if (request.items.empty()) return;
        request.pressed = false, request.tint = program_.accent;
        const Size size = Components::Menu(request, *measure_, scale).Extent();
        const Rect at = PlaceExtra({item.x - kMenuAcross, item.y, item.width + 2.0 * kMenuAcross, item.height}, size, work, 0.0);
        request.at = {at.x, at.y};
        menus_.Show(std::move(request), *measure_, work, appearance, scale, now);
    }

    //@own: the view laid out for its size, on the glass, and the menu it asks for
    bool Panel(Render::Context& context, Render::LayerContext& layers, const Rect& work, const Rect& item, double scale, Appearance appearance, double now, std::string* error) {
        if (!view_) {
            const auto layout = [&] {
                PanelLayout own;
                if (extra_.size) own.height = extra_.size->height;
                return own;
            };
            view_ = std::make_unique<Components::HostingView>(Runtime::CustomLayout(layout(), extra_.content()).Clipped(ExtraPanelRadius).Id(kContent));
            view_->SetWake(wake_);
        }
        if (!view_->PrepareLayers(context, font_, resources_, error)) return false;
        Components::HostingEnvironment environment;
        environment.appearance = appearance, environment.displayScale = scale, environment.measure = measure_, environment.clipboard = SystemClipboard();
        environment.accent = program_.accent, environment.openWindow = program_.openWindow, environment.dismiss = dismiss_;
        const double width = std::min(extra_.size ? extra_.size->width : ExtraPanelWidth, work.width);
        const double most = std::ceil(work.height / 3.0 * scale) / scale;
        view_->Layout({width, most}, environment);
        const std::map<std::string, Rect> frames = view_->Frames();
        const auto content = frames.find(kContent);
        const Size size{width, content == frames.end() ? most : std::ceil(content->second.height * scale) / scale};
        if (size.height != most) view_->Layout(size, environment);
        frame_ = PlaceExtra(item, size, work, ExtraPanelGap);
        frame_.x = std::round(frame_.x * scale) / scale, frame_.y = std::round(frame_.y * scale) / scale;
        if (!glass_) glass_ = std::make_unique<Components::GlassGroupLayer>();
        glass_->Update(layers, {{Components::MenuGlass(size, {0.0, 0.0}, appearance, scale, ExtraPanelRadius)}, std::nullopt}, size);
        view_->UpdateLayers(layers, size, scale, now);
        Components::SetLayerFrame(root_, frame_);
        Render::Layer* const inside[] = {&glass_->Root(), &view_->Root()};
        Components::ArrangeSublayers(root_, inside);
        if (std::optional<Components::MenuRequest> asked = view_->TakeMenu()) {
            asked->at.x += frame_.x, asked->at.y += frame_.y;
            if (asked->below) asked->below->x += frame_.x, asked->below->y += frame_.y;
            menus_.Show(std::move(*asked), *measure_, work, appearance, scale, now);
        }
        return true;
    }

    std::filesystem::path resources_, font_;
    MenuBarExtra extra_;
    MenuBarExtraHost::Program program_;
    Components::DismissAction dismiss_;
    std::function<void()> wake_;
    std::shared_ptr<const Components::LabelMeasure> measure_;
    std::unique_ptr<Components::HostingView> view_;
    std::unique_ptr<Components::GlassGroupLayer> glass_;
    Components::MenuOverlay menus_;
    Render::Layer root_;
    Rect frame_{};
    bool begins_ = false, open_ = false;
};

} // namespace

// The read rule from the item's window under a menu bar; a taskbar's item is a part of its bar, so the bar's own edge counts where it is nearer.
//@own: see the header
Rect PlaceExtra(const Rect& item, Size panel, const Rect& work, double gap) {
    const double right = work.x + work.width, bottom = work.y + work.height;
    double x = item.x + panel.width <= right ? item.x : item.x + item.width - panel.width;
    x = std::max(work.x, std::min(x, right - panel.width));
    const bool over = item.y + item.height * 0.5 > work.y + work.height * 0.5;
    double y = over ? std::min(item.y, bottom) - gap - panel.height : std::max(item.y + item.height, work.y) + gap;
    y = std::max(work.y, std::min(y, bottom - panel.height));
    return {x, y, panel.width, panel.height};
}

//@own: see the header
Image ExtraPicture(const std::filesystem::path& resources, const MenuBarExtra& extra, int pixels, bool dark) {
    if (pixels <= 0) return {};
    if (extra.picture) return extra.picture(pixels, dark);
    Symbol::SymbolOutline outline;
    Symbol::MixedGlyph glyph;
    std::string error;
    if (extra.symbol.empty() || !Symbol::LoadSymbol(resources, extra.symbol, &outline, &error) || !Symbol::MixGlyph(outline, Symbol::MediumRegularScalars, &glyph, &error)) return {};
    const Symbol::GlyphLayout unit = Symbol::LayoutGlyph(glyph, 1.0, 1.0);
    const double larger = std::max(unit.content.width, unit.content.height);
    if (!(larger > 0.0)) return {};
    const float level = dark ? 1.0f : 0.0f;
    // One pixel a point; the layout rounds its box to pixels, so one that comes out larger is made again a pixel smaller.
    Image drawn;
    for (int side = pixels; side > 0; --side) {
        const Symbol::GlyphLayout layout = Symbol::LayoutGlyph(glyph, 1.0, side / larger);
        drawn = Symbol::RasterizeGlyph(glyph, layout, 1.0, {level, level, level, 1.0f});
        if (drawn.width <= pixels && drawn.height <= pixels) break;
    }
    Image out = Image::Make(pixels, pixels);
    const int left = (pixels - drawn.width) / 2, top = (pixels - drawn.height) / 2;
    for (int y = 0; y < drawn.height; ++y) std::copy_n(&drawn.rgba[static_cast<std::size_t>(y) * drawn.width * 4], drawn.width * 4, &out.rgba[(static_cast<std::size_t>(y + top) * pixels + left) * 4]);
    return out;
}

//@own: the surface over a body, open from its first frame
WindowContent ExtraContent(std::filesystem::path resources, MenuBarExtra extra, Rect item) {
    const auto surface = std::make_shared<ExtraSurface>(std::move(resources), std::move(extra), MenuBarExtraHost::Program{});
    surface->Begin();
    WindowContent content;
    content.layers = [surface, item](Platform::WindowRenderer& renderer, Render::Layer& parent, Size body, double scale, Appearance appearance, std::string* error) {
        const double barHeight = item.height, low = item.y > body.height * 0.5 ? 0.0 : barHeight;
        return surface->Layers(renderer.Context(), renderer.Layers(), parent, body, {0.0, low, body.width, body.height - barHeight}, item, scale, appearance, error);
    };
    content.moving = [surface] { return surface->Moving(); };
    content.wake = [surface] { return surface->Wake(); };
    content.pointer = [surface](const Platform::PointerEvent& event) { return surface->Pointer(event); };
    content.key = [surface](Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers) { return surface->Key(key, phase, modifiers); };
    content.text = [surface](const std::string& utf8) { surface->Text(utf8); };
    content.scroll = [surface](const Platform::ScrollEvent& event) { surface->Scroll(event); };
    content.overText = [surface](Point point) { return surface->OverText(point); };
    content.wakes = [surface](std::function<void()> request) { surface->SetWake(std::move(request)); };
    content.released = [surface] { surface->Release(); };
    return content;
}

struct MenuBarExtraHost::Impl {
    std::shared_ptr<Impl*> self = std::make_shared<Impl*>(this);
    std::filesystem::path resources;
    MenuBarExtra extra;
    Program program;
    std::unique_ptr<Platform::TrayIcon> icon;
    std::unique_ptr<ExtraSurface> surface;
    std::unique_ptr<Platform::OverlayHost> overlay;   // made at the first press, kept for the next
    std::shared_ptr<void> viewers;
    Render::Layer root;    // the overlay's
    Rect work{};           // in the overlay's points
    std::optional<Rect> shows;   // what of it the overlay was last told
    bool up = false;
    double shut = -kReopens;   // when a press on the picture closed it

    ~Impl() {
        *self = nullptr;
        viewers.reset(), overlay.reset();
    }

    //@own: run between two events, while the extra is there
    void Later(std::function<void(Impl&)> run) {
        program.post([held = std::weak_ptr<Impl*>(self), run = std::move(run)] {
            if (const std::shared_ptr<Impl*> there = held.lock(); there && *there) run(**there);
        });
    }

    //@own: a press on the picture: what is open goes, else it comes
    void Pressed(std::optional<Rect> at) {
        if (up) return Close();
        if (Now() - shut < kReopens) return void(shut = -kReopens);
        std::string error;
        if (!overlay && !Make(&error)) return void(std::fprintf(stderr, "%s: the menu bar extra did not open: %s\n", program.name.c_str(), error.c_str()));
        up = true;
        surface->Begin();
        overlay->Bring(at ? at : icon->Frame());
    }

    //@own: hidden, and ready for the next press
    void Close() {
        if (!std::exchange(up, false)) return;
        surface->End();
        overlay->Close();
    }

    //@own: another window has the focus: a press on the picture that did it closes and no more
    void Left() {
        if (!up) return;
        surface->End();
        if (const std::optional<Rect> at = icon->Frame()) {
            const std::optional<Rect> beside = overlay->Beside();
            if (beside && Has(*beside, overlay->Mouse())) shut = Now();
        }
        if (!surface->Open()) Close();
    }

    //@own: the window over the screen, hidden
    bool Make(std::string* error) {
        surface = std::make_unique<ExtraSurface>(resources, extra, program);
        Platform::OverlayHost::Options options;
        options.stays = true, options.needsDesktop = false, options.live = OverlayRun{}.StartsLive();
        const std::u8string name(program.name.begin(), program.name.end());
        options.name = std::filesystem::path(name + u8".Extra").wstring();
        options.place = [this](Size area, const Rect& display) {
            work = {-display.x, -display.y, area.width, area.height};
            return display;
        };
        Platform::OverlayCallbacks callbacks;
        callbacks.layers = [this](Platform::WindowRenderer& renderer, const Platform::OverlayFrame& frame, std::string* why) {
            // Without a place told, the end of the top edge, where such pictures are on most desktops.
            const Rect item = overlay->Beside().value_or(Rect{work.x + work.width - ExtraPanelGap, work.y, 0.0, 0.0});
            renderer.Layers().SetRoot(&root);
            Components::SetLayerFrame(root, {0.0, 0.0, frame.size.width, frame.size.height});
            if (!surface->Layers(renderer.Context(), renderer.Layers(), root, frame.size, work, item, frame.scale, SavedAppearance().value_or(SystemAppearance()), why)) return false;
            // Told only of another part, which asks for a frame.
            const std::optional<Rect> now = surface->Shows();
            const auto same = [](const Rect& a, const Rect& b) { return a.x == b.x && a.y == b.y && a.width == b.width && a.height == b.height; };
            if (now.has_value() != shows.has_value() || (now && !same(*now, *shows))) shows = now, overlay->Show(now);
            overlay->Take(surface->Takes());
            if (!surface->Open()) Later([](Impl& impl) { impl.Close(); });
            return true;
        };
        callbacks.moving = [this] { return up && surface->Moving(); };
        callbacks.wake = [this] { return surface->Wake(); };
        callbacks.pointer = [this](const Platform::PointerEvent& event) { Told([&] { surface->Pointer(event); }); };
        callbacks.key = [this](Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers) {
            bool taken = false;
            Told([&] { taken = surface->Key(key, phase, modifiers); });
            return taken;
        };
        callbacks.modifiers = [this](Runtime::KeyModifiers held) { surface->Modifiers(held); };
        callbacks.text = [this](const std::string& utf8) { surface->Text(utf8); };
        callbacks.scroll = [this](const Platform::ScrollEvent& event) { surface->Scroll(event); };
        callbacks.overText = [this](Point point) { return surface->OverText(point); };
        callbacks.deactivated = [this] { Left(); };
        callbacks.released = [this] { surface->Release(); };
        callbacks.ended = [this](const std::string& why) {
            if (!why.empty()) std::fprintf(stderr, "%s: the menu bar extra ended: %s\n", program.name.c_str(), why.c_str());
            // Made again at the next press.
            Later([](Impl& impl) { impl.viewers.reset(), impl.overlay.reset(), impl.surface.reset(), impl.up = false; });
        };
        overlay = Platform::OverlayHost::Create(std::move(options), std::move(callbacks), error);
        if (!overlay) return surface.reset(), false;
        surface->SetWake([this, held = std::weak_ptr<Impl*>(self)] {
            if (held.lock()) overlay->RequestFrame();
        });
        viewers = FollowViewers(*overlay);
        return true;
    }

    //@own: an event, and the end it may be of what is open
    void Told(const std::function<void()>& run) {
        if (!up) return;
        run();
        if (!surface->Open()) Later([](Impl& impl) { impl.Close(); });
    }
};

//@own: defined where Impl is complete
MenuBarExtraHost::MenuBarExtraHost() : impl_(std::make_unique<Impl>()) {}
//@own: it leaves the bar
MenuBarExtraHost::~MenuBarExtraHost() = default;

//@own: see the header
std::unique_ptr<MenuBarExtraHost> MenuBarExtraHost::Create(std::filesystem::path resources, MenuBarExtra extra, Program program, std::string* error) {
    std::unique_ptr<MenuBarExtraHost> host(new MenuBarExtraHost());
    Impl& impl = *host->impl_;
    impl.resources = std::move(resources), impl.extra = std::move(extra), impl.program = std::move(program);
    Platform::TrayIcon::Options options;
    options.id = impl.program.name, options.title = impl.extra.title.empty() ? impl.program.name : impl.extra.title;
    options.picture = [&impl](int pixels, std::optional<bool> dark) { return ExtraPicture(impl.resources, impl.extra, pixels, dark.value_or(SystemAppearance() == Appearance::Dark)); };
    options.pressed = [&impl](std::optional<Rect> at) { impl.Later([at](Impl& there) { there.Pressed(at); }); };
    impl.icon = Platform::TrayIcon::Create(std::move(options), error);
    return impl.icon ? std::move(host) : nullptr;
}

} // namespace Glassier::App
