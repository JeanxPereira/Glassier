#include <Glassier/Components/ColorPicker.h>

#include <Glassier/Components/ColorPanelOwners.h>
#include <Glassier/Components/ColorWell.h>
#include <Glassier/Components/HostingView.h>
#include <Glassier/Components/PlainButton.h>

#include "ColorPopover.h"
#include "ColorWellStyles.h"

#include <cstdint>
#include <memory>
#include <utility>

namespace Glassier::Components {

namespace {

// The panel held for a well: a view that goes lets go of it.
struct PanelHold {
    PanelHold() = default;
    //@own: the well's view is gone (NSColorWell deactivates as it is deallocated)
    ~PanelHold() {
        if (owner != 0) ResignColorPanel(owner);
    }
    PanelHold(const PanelHold&) = delete;
    PanelHold& operator=(const PanelHold&) = delete;
    std::uint64_t owner = 0;
    std::optional<Color> shown;   // what the panel has: a colour that is not it was written by the program
};

struct ColorPickerView {
    Runtime::Binding<Color> selection;
    std::function<Runtime::Element(Color, bool)> look;
    ColorPickerOptions options;
    // 0 while the panel is not open for the well.
    Runtime::State<std::uint64_t> active = std::uint64_t{0};
    Runtime::State<std::shared_ptr<PanelHold>> hold = std::shared_ptr<PanelHold>();
    Runtime::State<bool> grid = false;   // the grid of colours is open under the well

    //@own: the well, or the program's look of it, over the panel
    Runtime::Element body() {
        const Color now = *selection;
        const std::shared_ptr<PanelHold> held = *hold;
        const bool open = *active != 0;
        if (open && held && held->shown && !(*held->shown == now)) {
            held->shown = now;
            ShowInColorPanel(held->owner, now);
        }
        const auto press = [self = *this, open, appearance = Runtime::Env<AppearanceKey>()](Runtime::KeyModifiers modifiers) {
            if (open) self.Resign();
            else self.Activate(!modifiers.shift, appearance);
        };
        if (look) return Dragged(PlainButton(look(now, open), [press] { press({}); }), now);
        if (options.style == ColorWellStyle::Default) {
            ColorWellView well;
            well.color = now, well.active = open, well.pressed = press;
            return Dragged(Runtime::Element(std::move(well)), now);
        }
        ColorWellPresses presses{.color = [self = *this, open, appearance = Runtime::Env<AppearanceKey>()](Runtime::KeyModifiers modifiers) { self.PressColor(modifiers, open, appearance); }, .button = press};
        const auto around = [self = *this, now, appearance = Runtime::Env<AppearanceKey>()](Runtime::Element colour) { return self.Dragged(std::move(colour).Popover(self.GridShown(), self.Grid(appearance), Runtime::Edge::Bottom), now); };
        return options.style == ColorWellStyle::Minimal ? MinimalColorWell(now, std::move(presses), around) : ExpandedColorWell(now, open, std::move(presses), around);
    }

    // A click opens the grid, the well active with no panel brought for it; with Shift held the well joins those active, or leaves them.
    //@re D AppKit -[NSColorWell _performActivationClickExclusive:]
    void PressColor(Runtime::KeyModifiers modifiers, bool open, Appearance appearance) const {
        if (modifiers.shift) return open ? Resign() : Activate(false, appearance);
        if (*grid) return;
        Activate(true, appearance, false);
        grid = true;
    }

    // An expanded well is no longer active once the grid is closed; a minimal one stays so.
    //@re D AppKit -[NSColorWell popoverDidClose:]
    Runtime::Binding<bool> GridShown() const {
        return {[grid = grid] { return grid.Get(); }, [self = *this](bool shown) {
                    self.grid = shown;
                    if (!shown && self.options.style == ColorWellStyle::Expanded) self.Resign();
                }};
    }

    //@re D AppKit -[NSColorPopoverController matrixColorPicker:selectedColor:dismiss:]
    Runtime::Element Grid(Appearance appearance) const {
        const auto shown = GridShown();
        ColorPopoverActions actions{.pick = [self = *this](Color color) { if (!(self.selection.Get() == color)) self.selection.Set(color); }, .close = [shown] { shown.Set(false); }, .showPanel = {}};
        if (options.style == ColorWellStyle::Minimal)
            actions.showPanel = [self = *this, shown, appearance] {
                shown.Set(false);
                self.Activate(true, appearance);
            };
        return ColorPopover(std::move(actions), options.opacity);
    }

    // A drop writes the colour and does not make the well active.
    //@re D AppKit -[NSColorWell performDragOperation:]
    Runtime::Element Dragged(Runtime::Element well, const Color& now) const {
        if (!Runtime::Env<IsEnabledKey>()) return well;
        return std::move(well).Draggable(now).DropDestination<Color>([selection = selection, opacity = options.opacity](const std::vector<Color>& colors, Point) {
            if (colors.empty()) return false;
            Color color = colors.front();
            if (!opacity) color.a = 1.0f;
            if (!(selection.Get() == color)) selection.Set(color);
            return true;
        });
    }

    // The panel's thread tells the colours: each is written on this view's own, as the binding may read what it writes to.
    //@own: the panel asked for, its answers brought to the view's thread by a State
    void Activate(bool alone, Appearance appearance, bool front = true) const {
        const auto held = std::make_shared<PanelHold>();
        const Color now = *selection;
        ColorPanelOwner owner;
        owner.opacity = options.opacity, owner.front = front;
        owner.changed = [state = active, held = std::weak_ptr(held), selection = selection](Color color) {
            state.Update([held, selection, color](std::uint64_t&) {
                if (const auto hold = held.lock()) hold->shown = color, selection.Set(color);
            });
        };
        owner.resigned = [state = active, held = std::weak_ptr(held)] {
            state.Update([held](std::uint64_t& is) {
                const auto hold = held.lock();
                if (!hold || is != hold->owner) return;
                is = 0, hold->owner = 0;
            });
        };
        held->shown = now;
        held->owner = ActivateColorPanel(now, std::move(owner), alone, appearance);
        hold = held;
        active = held->owner;
    }

    //@own: the panel stays open, for nobody
    void Resign() const {
        hold = std::shared_ptr<PanelHold>();
        active = std::uint64_t{0};
    }
};

} // namespace

//@own: ColorPicker's description
Runtime::Element ColorPicker(Runtime::Binding<Color> selection, ColorPickerOptions options) {
    return ColorPicker(std::move(selection), {}, options);
}

//@own: ColorPicker's description
Runtime::Element ColorPicker(Runtime::Binding<Color> selection, std::function<Runtime::Element(Color color, bool active)> look, ColorPickerOptions options) {
    return Runtime::Element(ColorPickerView{std::move(selection), std::move(look), options});
}

} // namespace Glassier::Components
