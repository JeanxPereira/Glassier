#include <GlassierApp/ToolTips.h>

#include <Glassier/Asset/Strings.h>
#include <Glassier/Components/Menu.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

namespace Glassier::App {

namespace {

// Over the levels a popover and its menus have.
constexpr std::size_t kLevel = 15;

// What is on the screen, as its popup has it.
struct Tip {
    std::uint64_t serial = 0;
    Components::ToolTipText text;
    Rect frame{};
    double opacity = 1.0;
    Appearance appearance = Appearance::Light;
    Image behind;
    std::string key;
};

} // namespace

struct ToolTips::Impl {
    std::shared_ptr<Impl*> self = std::make_shared<Impl*>(this);
    Platform::WindowHost* host = nullptr;
    Components::ToolTipSession session;
    std::optional<double> next;
    std::optional<Tip> tip;
    Components::ToolTipLayers layers;
    std::filesystem::path font, resources;
    bool ready = false, shown = false;
    bool covered = false;   // the window's own picture is not what is behind it

    ~Impl() { *self = nullptr; }
    bool Popup() const { return host != nullptr && Platform::WindowHost::HasPopups(); }
    void Sync();
    void Later();
    bool Show(std::string* error);
};

//@own: the popup brought to the session between two messages, as it reads the window's last picture
void ToolTips::Impl::Later() {
    host->Perform([held = std::weak_ptr<Impl*>(self)] {
        const std::shared_ptr<Impl*> there = held.lock();
        if (there && *there) (*there)->Sync();
    });
}

//@own: the popup shown, faded or gone
void ToolTips::Impl::Sync() {
    if (!host) return;
    if (!tip) {
        if (std::exchange(shown, false)) host->ClosePopups(kLevel, 0.0);
        return;
    }
    std::string error;
    if (tip->key.empty() ? !Show(&error) : !host->SetPopupEffect(kLevel, {}, 1.0, tip->opacity, &error)) {
        std::fprintf(stderr, "tool tip: %s\n", error.c_str());
        host->ClosePopups(kLevel, 0.0);
        shown = false;
    }
}

//@own: the popup of a tip, as large as its shadow
bool ToolTips::Impl::Show(std::string* error) {
    const double scale = host->Scale();
    const auto snapped = [&](double at) { return std::lround(at * scale) / scale; };
    tip->frame.x = snapped(tip->frame.x), tip->frame.y = snapped(tip->frame.y);
    Image body, screen;
    std::string why;
    if (!host->ReadBody(body, error)) return false;
    const bool leaves = (covered || Components::MenuLeavesBody(body, tip->frame, scale)) && host->ReadScreen(tip->frame, screen, &why);
    tip->behind = covered && leaves ? std::move(screen) : Components::MenuBackdrop(body, tip->frame, scale, leaves ? &screen : nullptr);
    tip->key = "tool tip " + std::to_string(tip->serial);
    Platform::WindowRenderer* const renderer = host->PopupRenderer(kLevel, error);
    if (!renderer || (!ready && !layers.SetFonts(renderer->Context(), font, resources, error))) return false;
    ready = true;
    constexpr double kMargin = Components::ToolTipLayers::Margin;
    Platform::PopupRequest popup;
    popup.frame = {tip->frame.x - kMargin, tip->frame.y - kMargin, tip->frame.width + 2.0 * kMargin, tip->frame.height + 2.0 * kMargin};
    popup.opacity = tip->opacity;
    popup.layers = [this](Platform::WindowRenderer& to, double scaleNow, std::string*) {
        if (!tip) return true;
        const Size whole{tip->frame.width + 2.0 * kMargin, tip->frame.height + 2.0 * kMargin};
        layers.Update(to.Layers(), tip->text, {kMargin, kMargin, tip->frame.width, tip->frame.height}, whole, tip->appearance, scaleNow, &tip->behind, tip->key, Asset::ProgramRightToLeft());
        to.Layers().SetRoot(&layers.Root());
        return true;
    };
    shown = true;
    return host->ShowPopup(kLevel, std::move(popup), error);
}

//@own: none over the window yet
ToolTips::ToolTips() : impl_(std::make_unique<Impl>()) {}
//@own: with what it holds
ToolTips::~ToolTips() = default;

//@own: the window the popup is of
void ToolTips::SetHost(Platform::WindowHost* host) { impl_->host = host; }

//@own: see the header
bool ToolTips::Over(const std::optional<Runtime::InputRouter::HelpAt>& help, Point pointer, double now, bool popover) {
    impl_->covered = popover;
    if (!impl_->session.Over(help ? std::optional(help->node) : std::nullopt, help ? help->text : std::string{}, pointer, now)) return false;
    impl_->next = impl_->session.Step(now);
    return true;
}

//@own: see the header
void ToolTips::Abort(double now) {
    impl_->session.Abort(now), impl_->next.reset();
    if (!std::exchange(impl_->tip, std::nullopt)) return;
    if (impl_->Popup()) impl_->Sync();
}

//@own: the session taken to the time, and the tip to the session
bool ToolTips::Update(Platform::WindowRenderer& renderer, Size body, double scale, double now, Appearance appearance, const std::shared_ptr<const Components::LabelMeasure>& measure,
                      const std::filesystem::path& font, const std::filesystem::path& resources, std::string* error) {
    Impl& impl = *impl_;
    impl.next = impl.session.Step(now);
    const std::optional<Components::ToolTipSession::Shown>& now_ = impl.session.Current();
    if (!now_ || !measure) {
        if (std::exchange(impl.tip, std::nullopt) && impl.Popup()) impl.Later();
        return true;
    }
    impl.font = font, impl.resources = resources;
    const bool fresh = !impl.tip || impl.tip->serial != now_->serial, faded = !fresh && impl.tip->opacity != now_->opacity;
    if (fresh) {
        impl.tip.emplace();
        impl.tip->serial = now_->serial, impl.tip->text = Components::LayOutToolTip(now_->text, *measure, scale), impl.tip->appearance = appearance;
        impl.tip->frame = Components::PlaceToolTip(now_->pointer, impl.tip->text.size, impl.Popup() ? impl.host->PopupArea() : Rect{0.0, 0.0, body.width, body.height}, Asset::ProgramRightToLeft());
    }
    impl.tip->opacity = now_->opacity;
    if (impl.Popup()) {
        if (fresh || faded) impl.Later();
        return true;
    }
    if (!impl.ready && !impl.layers.SetFonts(renderer.Context(), font, resources, error)) return false;
    impl.ready = true;
    const auto snapped = [&](double at) { return std::lround(at * scale) / scale; };
    const Rect& f = impl.tip->frame;
    impl.layers.Update(renderer.Layers(), impl.tip->text, {snapped(f.x), snapped(f.y), f.width, f.height}, body, appearance, scale, nullptr, {}, Asset::ProgramRightToLeft());
    impl.layers.Root().SetOpacity(static_cast<float>(impl.tip->opacity));
    return true;
}

//@own: see the header
std::vector<Render::Layer*> ToolTips::Layers() {
    if (!impl_->tip || impl_->Popup()) return {};
    return {&impl_->layers.Root()};
}

//@own: see the header
std::optional<double> ToolTips::Wake(double now) const { return impl_->next ? std::optional(std::max(*impl_->next - now, 0.0)) : std::nullopt; }

//@own: see the header
void ToolTips::Release() {
    impl_->tip.reset(), impl_->next.reset();
    impl_->layers.Release();
    impl_->ready = impl_->shown = false;
}

} // namespace Glassier::App
