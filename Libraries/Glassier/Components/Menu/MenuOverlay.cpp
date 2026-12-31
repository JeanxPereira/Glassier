#include <Glassier/Components/MenuOverlay.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace Glassier::Components {

//@own: what the levels are made with, when they are
bool MenuOverlay::Prepare(Render::Context& context, const std::filesystem::path& font, const std::filesystem::path& symbols, std::string* error) {
    if (context_ != nullptr) return true;
    ControlLayers probe;
    if (!probe.SetFonts(context, font, symbols, error)) return false;
    context_ = &context, font_ = font, symbols_ = symbols;
    return true;
}

//@own: the levels given back before the context goes
void MenuOverlay::Release() {
    ArrangeSublayers(root_, {});
    levels_.clear(), context_ = nullptr;
}

//@own: a session of its own, the one before it gone at once
void MenuOverlay::Show(MenuRequest request, const LabelMeasure& measure, const Rect& room, Appearance appearance, double scale, double now) {
    if (session_ && session_->Closed()) session_->Closed()();
    gone_.reset();
    session_ = std::make_unique<MenuSession>(std::move(request), measure, scale, room, now);
    appearance_ = appearance, opacity_ = 1.0, changed_ = true;
}

//@own: an event to the session, then its end
void MenuOverlay::OnPointer(Runtime::PointerPhase phase, Point point, double now) {
    if (session_) session_->OnPointer(phase, point, now), Follow(now);
}
//@own: the same for the wheel
void MenuOverlay::OnWheel(Point point, double lines, double now) {
    if (session_) session_->OnWheel(point, lines, now), Follow(now);
}
//@own: the same for a key
void MenuOverlay::OnKey(Runtime::Key key, Runtime::KeyPhase phase, double now) {
    if (session_) session_->OnKey(key, phase, now), Follow(now);
}

//@own: the same for the modifiers
void MenuOverlay::Hold(Runtime::KeyModifiers held, double now) {
    if (session_) session_->Hold(held), Follow(now);
}

//@own: an action goes the way of an event
std::vector<Runtime::AccessibilityNode> MenuOverlay::Accessibility(std::uint64_t space, double now) {
    if (!session_) return {};
    return session_->Accessibility(space, now, [this, now](const std::function<void(MenuSession&)>& run) {
        if (session_) run(*session_), Follow(now);
    });
}

//@own: the deepest menu with a highlight decides: Right on an item with a submenu, Left inside one
bool MenuOverlay::TakesSideways(Runtime::Key key) const {
    if (!session_) return false;
    const auto& levels = session_->Levels();
    std::size_t level = levels.size() - 1;
    while (level > 0 && !levels[level]->menu.Highlighted()) --level;
    if (key == Runtime::Key::Left) return level > 0;
    const std::optional<std::size_t> item = levels[level]->menu.Highlighted();
    return key == (levels[level]->menu.Request().rightToLeft ? Runtime::Key::Left : Runtime::Key::Right) && item && levels[level]->menu.Request().items[*item].HasSubmenu();
}

//@own: a session that ended fades, as a menu's window does (MenuFadeSeconds), its action done at once
void MenuOverlay::Follow(double now) {
    changed_ = true;
    if (!session_->Ended()) return;
    gone_ = std::move(session_), since_ = now;
    const std::function<void()> action = gone_->Action(), closed = gone_->Closed();
    if (action) action();
    if (closed) closed();
}

//@own: the session's times and the fade
void MenuOverlay::Step(double now) {
    changed_ = false;
    if (session_ && session_->Next() && *session_->Next() <= now) session_->Tick(now), Follow(now);
    if (!gone_) return;
    opacity_ = std::clamp(1.0 - (now - since_) / MenuFadeSeconds, 0.0, 1.0);
    if (opacity_ <= 0.0) gone_.reset();
}

//@own: whether something of it moves or waits for its time
bool MenuOverlay::NeedsFrame() const { return changed_ || gone_ || (session_ && session_->Next()); }

//@own: each level's glass and parts at its frame, whole pixels
void MenuOverlay::Update(Render::LayerContext& layers, Size parent, double scale) {
    SetLayerFrame(root_, {0.0, 0.0, parent.width, parent.height});
    std::vector<Render::Layer*> order;
    if (const MenuSession* const session = session_ ? session_.get() : gone_.get())
        for (std::size_t i = 0; i < session->Levels().size(); ++i) {
            if (levels_.size() <= i) {
                levels_.push_back(std::make_unique<Shown>());
                std::string error;
                if (!levels_.back()->parts.SetFonts(*context_, font_, symbols_, &error)) throw std::runtime_error("MenuOverlay: " + error);
            }
            Shown& level = *levels_[i];
            const Menu& menu = session->Levels()[i]->menu;
            const Rect frame{std::round(menu.Frame().x * scale) / scale, std::round(menu.Frame().y * scale) / scale, menu.Frame().width, menu.Frame().height};
            const Size size{frame.width, frame.height};
            SetLayerFrame(level.root, frame);
            level.glass.Update(layers, {{MenuGlass(size, {0.0, 0.0}, appearance_, scale)}, std::nullopt}, size);
            level.parts.Update(layers, menu.Parts(appearance_), {}, size, scale);
            // The level fades as one picture, as the menu's window does: a glass whose own layers fade apart turns light before it goes.
            level.root.SetOpacity(static_cast<float>(opacity_));
            Render::Layer* const parts[] = {&level.glass.Root(), &level.parts.Root()};
            ArrangeSublayers(level.root, parts);
            order.push_back(&level.root);
        }
    ArrangeSublayers(root_, order);
}

} // namespace Glassier::Components
