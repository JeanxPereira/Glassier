// Addresses are UIKitCore's.
#include "PhoneRefresh.h"

#include <Glassier/Components/Button.h>
#include <Glassier/Components/Canvas.h>
#include <Glassier/Components/Idiom.h>
#include <Glassier/Components/Path.h>
#include <Glassier/Components/ScrollContainer.h>
#include <Glassier/Components/WindowActions.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <functional>
#include <memory>
#include <numbers>
#include <optional>

namespace Glassier::Components {

namespace {

// The half turn of the binary, which is not quite one: the turn is then taken the short way, always the same.
constexpr double kHalfTurn = 3.1315926535897933;
constexpr double kBloom = 0.05, kUnbloom = 0.15, kBloomed = 1.2, kBloomedOut = 2.0, kLeave = 0.3, kReturn = 0.3, kTick = 0.125, kSpunStep = 0.08;
constexpr Size kPetal{3.5, 10.0};
constexpr double kPetalOut = 10.0;

//@own: UIView's curve, eased in and out
double Eased(double part) { return Runtime::TimingCubic::Through(0.42, 0.0, 0.58, 1.0).At(std::clamp(part, 0.0, 1.0)); }

//@own: seconds of the clock the pull is timed by
double Seconds() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

} // namespace

//@re D UIKitCore -[_UIRefreshControlModernContentView maximumSnappingHeight]
double PhoneRefreshModel::Enough(double height) { return std::max(std::min(std::round(height * 0.5), 100.0 * 1.125 * std::max(height, 372.0) / 568.0), 1.0); }

//@re D UIKitCore -[UIRefreshControl _setVisibleHeight:]
bool PhoneRefreshModel::Tell(double visible, bool held, double height) {
    visible_ = std::max(visible, 0.0), enough_ = Enough(height);
    const double part = visible_ / enough_;
    switch (state_) {
    case State::Idle:
        if (held && visible_ > 0.0) state_ = State::Revealing;
        break;
    case State::Leaving:
    case State::LeavingHeld:
        if (visible_ <= 5.0) state_ = State::Idle;
        else if (held && state_ == State::Leaving && part <= 0.75) state_ = State::Revealing;
        else if (!held) state_ = State::Leaving;
        break;
    case State::Revealing:
        if (held && part >= 1.0) return state_ = State::Refreshing, true;
        if (!held && visible_ <= 5.0) state_ = State::Idle;
        break;
    case State::Refreshing: break;
    }
    return false;
}

//@re D UIKitCore -[UIRefreshControl _endRefreshingAnimated:]
void PhoneRefreshModel::End(bool held) {
    if (state_ == State::Refreshing) state_ = visible_ <= 0.0 ? State::Idle : held ? State::LeavingHeld : State::Leaving;
}

//@re D UIKitCore -[_UIRefreshControlModernContentView _currentTimeOffset]
double PhoneRefreshModel::Revealed() const { return std::clamp(visible_ / enough_, 0.0, 1.0); }

// An animation of a second that stands where the pull has it: each petal comes after the one before it.
//@re D UIKitCore -[_UIRefreshControlModernContentView _reveal]
PhoneRefreshLook PhoneRefreshRevealing(double revealed) {
    PhoneRefreshLook look;
    const double at = Eased(revealed);
    for (std::size_t i = 0; i < look.opacity.size(); ++i) look.opacity[i] = at * std::clamp(1.0 - static_cast<double>(i) * (1.0 - at), 0.0, 1.0);
    return look;
}

// It turns by half on a spring, goes on by an eighth each eighth of a second, and the petals grow out and back.
//@re D UIKitCore -[_UIRefreshControlModernContentView _spin]
PhoneRefreshLook PhoneRefreshSpinning(double since, double stiffness) {
    PhoneRefreshLook look;
    since = std::max(since, 0.0);
    const double rate = std::sqrt(stiffness), spun = 1.0 - std::exp(-rate * since) * (1.0 + rate * since);
    look.turned = kHalfTurn * spun + std::numbers::pi / 4.0 * (std::floor(since / kTick) + 1.0);
    for (std::size_t i = 0; i < look.opacity.size(); ++i) look.opacity[i] = std::clamp(1.0 - spun + static_cast<double>(i) * kSpunStep * spun, 0.0, 1.0);
    const double bloom = since < kBloom ? Eased(since / kBloom) : 1.0 - Eased((since - kBloom) / kUnbloom);
    look.seed = 1.0 + (kBloomed - 1.0) * bloom, look.out = kBloomedOut * bloom;
    return look;
}

//@re D UIKitCore -[_UIRefreshControlModernContentView _goAway]
PhoneRefreshLook PhoneRefreshLeaving(double since, double before, double stiffness) {
    PhoneRefreshLook look = PhoneRefreshSpinning(before, stiffness);
    const double part = Eased(since / kLeave);
    look.scale = 1.0 - 0.999 * part, look.turned += kHalfTurn * part;
    return look;
}

} // namespace Glassier::Components

namespace Glassier::Runtime {

namespace {

using namespace Components;

// Holds the scroll view's top while it is brought up to date.
struct RefreshWatch final : ScrollObserver, std::enable_shared_from_this<RefreshWatch> {
    std::function<void(std::function<void()>)> action;
    std::function<void()> changed;
    PhoneRefreshModel model;
    std::weak_ptr<ScrollModel> scroll;
    double stiffness = 5.0, spun = 0.0, left = 0.0, seen = 0.0, seenAt = 0.0, speed = 0.0;
    int asked = 0;

    //@own: the scroll view that tells
    void Scrolls(ScrollModel& now) override { scroll = now.weak_from_this(); }
    //@re D UIKitCore -[UIRefreshControl _update]
    void Tell(const ScrollGeometry& geometry, ScrollMotion motion) override {
        using State = PhoneRefreshModel::State;
        const std::shared_ptr<ScrollModel> view = scroll.lock();
        if (!view || geometry.content.width > geometry.container.width + 0.5) return;
        const bool held = motion == ScrollMotion::Interacting;
        const double visible = std::max(-geometry.offset.y, 0.0), now = Seconds();
        if (now > seenAt && visible != seen) speed = std::abs(visible - seen) / ((now - seenAt) * 1000.0);
        seenAt = now;
        const State was = model.Now();
        const double showed = std::exchange(seen, visible);
        const bool starts = model.Tell(visible, held, geometry.container.height);
        if (starts) {
            stiffness = std::clamp(speed * 48.33, 5.0, 150.0), spun = now;
            view->HoldTop(PhoneRefreshHeight);
            const int mine = ++asked;
            const std::weak_ptr<RefreshWatch> own = weak_from_this();
            const auto done = [own, mine] {
                if (const auto self = own.lock(); self && self->asked == mine) self->End();
            };
            if (action) action(done);
            else done();
        }
        if ((model.Now() != was || visible != showed) && changed) changed();
    }
    // Under a finger the room is gone at once and the pull is what is left; else the content goes back to its top.
    //@re D UIKitCore -[UIRefreshControl _endRefreshingAnimated:]
    void End() {
        const std::shared_ptr<ScrollModel> view = scroll.lock();
        model.End(view && view->Motion() == ScrollMotion::Interacting);
        left = Seconds();
        if (view) {
            if (model.Now() == PhoneRefreshModel::State::Leaving) view->ReleaseTop(kReturn, ValueAnimation::EaseInOut(kReturn));
            else view->HoldTop(0.0);
        }
        if (changed) changed();
    }
};

struct RefreshView {
    Element content;
    std::function<void(std::function<void()>)> action;
    Runtime::State<std::shared_ptr<RefreshWatch>> watch = std::make_shared<RefreshWatch>();
    Runtime::State<int> tick = 0;

    //@re D UIKitCore -[_UIRefreshControlModernContentView layoutSubviews]
    Element body() const {
        if (Env<InterfaceIdiomKey>() != InterfaceIdiom::Phone) return content;
        (void)*tick;
        const std::shared_ptr<RefreshWatch> own = *watch;
        own->action = action;
        own->changed = [tick = tick]() mutable { tick = *tick + 1; };
        NearestScroll nearest = Env<NearestScrollKey>();
        nearest.observers.push_back(own);
        // A pull is what it is for, however short the content.
        ScrollSettings settings = Env<ScrollSettingsKey>();
        settings.bounceDown = ScrollBounceBehavior::Always;
        Element page = Element(content).Environment<NearestScrollKey>(std::move(nearest)).Environment<ScrollSettingsKey>(std::move(settings)).Preference<PhoneRefreshesKey>(true);
        using State = PhoneRefreshModel::State;
        // The page keeps its place in the tree: it stays the same scroll view.
        if (own->model.Now() == State::Idle) return std::move(page).Overlay(Spacer(0.0).Frame(0.0, 0.0), Alignment::Top());
        const bool dark = Env<AppearanceKey>() == Appearance::Dark;
        const auto draw = [own, dark](GraphicsContext& context, Size size) {
            const double now = Seconds();
            const PhoneRefreshModel& model = own->model;
            const PhoneRefreshLook look = model.Now() == State::Revealing ? PhoneRefreshRevealing(model.Revealed())
                                        : model.Now() == State::Refreshing ? PhoneRefreshSpinning(now - own->spun, own->stiffness)
                                                                           : PhoneRefreshLeaving(now - own->left, own->left - own->spun, own->stiffness);
            // The label's second colour, laid over itself.
            const Color tint = dark ? Color{0.8493f, 0.8493f, 0.9254f, 0.6f} : Color{0.0554f, 0.0554f, 0.0690f, 0.6f};
            const Point middle{size.width * 0.5, size.height * 0.5};
            for (std::size_t i = 0; i < look.opacity.size(); ++i) {
                if (look.opacity[i] <= 0.0) continue;
                const double wide = kPetal.width * look.seed, high = kPetal.height * look.seed;
                Color color = tint;
                color.a *= static_cast<float>(look.opacity[i]);
                context.Fill(Path::RoundedRectangle({middle.x - wide * 0.5, middle.y - kPetalOut - look.out - high * 0.5, wide, high}, wide * 0.5, false)
                                 .Rotated((look.turned + static_cast<double>(i) * std::numbers::pi / 4.0) * 180.0 / std::numbers::pi, middle)
                                 .Scaled(look.scale, look.scale, middle),
                             color);
            }
        };
        // In the middle of the control, whose end goes down with the content.
        const double top = Env<SafeAreaInsetsKey>().top - Env<PhoneTitleRoomKey>(), visible = own->model.Visible();
        const double down = visible < PhoneRefreshHeight ? visible - PhoneRefreshHeight : (visible - PhoneRefreshHeight) * 0.5;
        return std::move(page).Overlay(Canvas(draw, {.animates = own->model.Now() != State::Revealing}).Frame(PhoneRefreshHeight, PhoneRefreshHeight).Offset(0.0, top + down).AllowsHitTesting(false)
                                           .Accessibility({.label = {}, .role = AccessibilityRole::Progress}), Alignment::Top());
    }
};

} // namespace

//@re D SwiftUI View.refreshable(action:)
Element Element::Refreshable(std::function<void(std::function<void()> done)> action) && {
    Element own = std::move(*this);
    return Element(RefreshView{own, std::move(action)}).Carrying(own);
}

} // namespace Glassier::Runtime
