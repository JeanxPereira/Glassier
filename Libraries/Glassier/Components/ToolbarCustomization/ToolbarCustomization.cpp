#include <Glassier/Components/ToolbarCustomization.h>

#include <Glassier/Components/Button.h>
#include <Glassier/Components/GroupBox.h>
#include <Glassier/Components/Presentation.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/PushButton.h>
#include <Glassier/Components/Text.h>
#include <Glassier/Components/WindowActions.h>
#include <GlassierWords/Strings.h>

#include <algorithm>
#include <functional>
#include <limits>
#include <memory>
#include <utility>

namespace Glassier::Components {

using namespace GlassierWords;

namespace {

constexpr double kWhole = std::numeric_limits<double>::infinity();
// The nib's sheet, the palette's cells (0x18acd95f8, 0x18acd9750) and the box of the default set.
constexpr double kSheet = 615.0, kMargin = 28.0, kPalette = 169.0, kCell = 100.0, kCellSpacing = 4.0, kCellTop = 4.0, kCellBottom = 20.0, kLabel = 28.0;
constexpr double kBoxWidth = 565.0, kBoxHeight = 78.0, kDone = 72.0;
constexpr double kBetween = 8.0, kEnds = 20.0;   // seam ToolbarPaletteLook

// What a drag of a customised toolbar carries: an item of the palette, one of the toolbar's own, or the default set.
struct Carried {
    std::shared_ptr<const int> toolbar;   // whose
    std::string id;
    std::optional<std::size_t> from = {};
    bool standard = false;
    std::shared_ptr<bool> taken = std::make_shared<bool>(false);
};

struct Moving {
    Carried what;
    std::optional<std::size_t> gap = {};   // before which of the shown ones
};

//@own: a toolbar's drag, none of another's
const Carried* CarriedOf(const Runtime::Transfer& transfer, const std::shared_ptr<const int>& toolbar) {
    const Carried* const carried = std::any_cast<Carried>(&transfer.value);
    return carried && carried->toolbar == toolbar ? carried : nullptr;
}

//@own: an item by its id, null when the program has none of it
const WindowToolbarItem* ItemOf(const std::vector<WindowToolbarItem>& items, const std::string& id) {
    const auto at = std::ranges::find(items, id, &WindowToolbarItem::id);
    return at == items.end() ? nullptr : &*at;
}

//@own: a space may be in the toolbar more than once
bool IsSpace(const WindowToolbarItem& item) { return item.spec.kind == Window::ToolbarItemSpec::Kind::FlexibleSpace; }

//@own: an item with its label under it
Runtime::Element Labelled(const WindowToolbarItem& item, bool dimmed) {
    const std::string label = item.menu ? item.menu->title : IsSpace(item) ? "Flexible Space"_localized : item.id;
    Runtime::Element art = IsSpace(item) ? Runtime::Element(Runtime::Spacer()).Frame(32.0, 32.0) : Runtime::Element(item.content).AllowsHitTesting(false);
    Runtime::Element words = Text(label).Font(Font::Subheadline()).ForegroundStyle(dimmed ? HierarchicalLevel::Tertiary : HierarchicalLevel::Primary).MultilineTextAlignment(TextAlignment::Center).LineLimit(3);
    return Runtime::VStack(Runtime::HorizontalAlignment::Center, kCellSpacing, std::move(art), std::move(words).Frame(Runtime::FlexFrameOptions{.minHeight = kLabel, .alignment = Runtime::Alignment::Top()}))
        .Environment<AppearsActiveKey>(!dimmed);
}

// The sheet: the items there may be, the default set, and Done.
struct Palette {
    ToolbarCustomization what;
    std::function<Runtime::Transfer(std::string, bool)> carries;

    //@re D AppKit -[NSToolbarConfigPanel _configureContentViewsAndInformEditedToolbar]
    Runtime::Element body() const {
        const std::vector<std::string> shown = what.shown.Get();
        std::vector<Runtime::Element> cells, set;
        for (const WindowToolbarItem& item : what.allowed) {
            const bool there = !IsSpace(item) && std::ranges::contains(shown, item.id);
            Runtime::Element cell = Labelled(item, there).Frame(Runtime::FlexFrameOptions{.minWidth = kCell}).ContentShape();
            if (!there) {
                Runtime::Gesture lift = Runtime::DragGesture();
                lift.lift = [carries = carries, id = item.id] { return carries(id, false); };
                cell = std::move(cell).Gesture(std::move(lift));
            }
            cells.push_back(std::move(cell).Id(item.id + (there ? " there" : "")));
        }
        for (const std::string& id : what.standard)
            if (const WindowToolbarItem* const item = ItemOf(what.allowed, id)) set.push_back(IsSpace(*item) ? Runtime::Element(Runtime::Spacer()) : Labelled(*item, false));
        Runtime::Gesture all = Runtime::DragGesture();
        all.lift = [carries = carries] { return carries({}, true); };
        const DismissAction done = Runtime::Env<DismissKey>();
        std::vector<Runtime::GridSection> sections(1);
        sections[0].cells = std::move(cells);
        const auto across = [](Runtime::Element view) { return std::move(view).Padding(Runtime::EdgeInsets{0.0, kMargin, 0.0, kMargin}); };
        return Runtime::VStack(Runtime::HorizontalAlignment::Leading, kBetween, across(Text("Drag your favorite items into the toolbar…"_localized)),
                               Runtime::ScrollView({}, Runtime::LazyVGrid({.columns = {Runtime::GridItem::Adaptive(kCell)}, .spacing = kCellSpacing}, std::move(sections))
                                                           .Padding(Runtime::EdgeInsets{kCellTop, kMargin, kCellBottom, kMargin}))
                                   .Frame(kSheet, kPalette),
                               across(Text("… or drag the default set into the toolbar."_localized)),
                               GroupBox({Runtime::HStack(Runtime::HStackOptions{Runtime::VerticalAlignment::Center, kCellSpacing}, std::move(set))
                                             .Frame(Runtime::FlexFrameOptions{.maxWidth = kWhole, .maxHeight = kWhole})
                                             .ContentShape()
                                             .Gesture(std::move(all))})
                                   .Frame(kBoxWidth, kBoxHeight)
                                   .Frame(kSheet, std::nullopt),
                               across(Divider()),
                               across(Runtime::HStack(Runtime::VerticalAlignment::Center, 0.0, Runtime::Spacer(), PushButton("Done"_localized, [done] { done(); }, true).Frame(kDone, std::nullopt))))
            .Padding(Runtime::EdgeInsets{kEnds, 0.0, kEnds, 0.0})
            .Frame(kSheet, std::nullopt);
    }
};

struct CustomizedView {
    Runtime::Element content;
    ToolbarCustomization what;
    Runtime::State<bool> open = false;
    Runtime::State<std::shared_ptr<const Moving>> moving = std::shared_ptr<const Moving>();
    Runtime::State<std::shared_ptr<const int>> own = std::make_shared<const int>(0);

    // The drag's end: an own item let go outside the toolbar is gone from it.
    //@re D AppKit -[NSToolbarView draggingSession:endedAtPoint:operation:]
    Runtime::Transfer Carry(Carried carried) const {
        Runtime::Transfer out;
        out.value = carried;
        out.slidesBack = false;
        out.ended = [moving = moving, shown = what.shown, carried](bool released) mutable {
            if (released && !*carried.taken && carried.from) {
                std::vector<std::string> left = shown.Get();
                if (*carried.from < left.size()) left.erase(left.begin() + static_cast<std::ptrdiff_t>(*carried.from)), shown.Set(std::move(left));
            }
            moving = nullptr;
        };
        return out;
    }

    //@re D AppKit -[NSToolbarView performDragOperation:]
    std::shared_ptr<const ToolbarEditing> Editing(const Runtime::Binding<bool>& opened) const {
        auto editing = std::make_shared<ToolbarEditing>();
        editing->open = opened.Get();
        editing->carries = [view = *this](std::size_t slot) mutable {
            const std::vector<std::string> shown = view.what.shown.Get();
            if (slot >= shown.size()) return Runtime::Transfer{};
            Carried carried{.toolbar = *view.own, .id = shown[slot], .from = slot};
            Runtime::Transfer out = view.Carry(carried);
            view.moving = std::make_shared<const Moving>(Moving{std::move(carried), slot});
            return out;
        };
        editing->menu = [opened, shown = what.shown](std::size_t slot) {
            std::vector<MenuItem> menu;
            menu.push_back({.title = "Remove Item"_localized, .action = [shown, slot] {
                                std::vector<std::string> left = shown.Get();
                                if (slot < left.size()) left.erase(left.begin() + static_cast<std::ptrdiff_t>(slot)), shown.Set(std::move(left));
                            }});
            menu.push_back({.title = "Customize Toolbar…"_localized, .action = [opened] { opened.Set(true); }});
            return menu;
        };
        editing->accepts = [own = *own](const Runtime::Transfer& transfer) { return CarriedOf(transfer, own) != nullptr; };
        // A move within the toolbar, a copy from the palette.
        editing->over = [own = *own, moving = moving](const Runtime::Transfer& transfer, std::optional<std::size_t> slot) mutable {
            const Carried* const carried = CarriedOf(transfer, own);
            if (!carried) return Runtime::DropOperation::None;
            const std::shared_ptr<const Moving> now = *moving;
            if (carried->standard) slot.reset();
            if (!now || now->gap != slot) moving = std::make_shared<const Moving>(Moving{*carried, slot});
            return carried->from ? Runtime::DropOperation::Move : Runtime::DropOperation::Copy;
        };
        editing->left = [moving = moving]() mutable {
            if (const std::shared_ptr<const Moving> now = *moving; now && now->gap) moving = std::make_shared<const Moving>(Moving{now->what, std::nullopt});
        };
        // -[NSToolbarView performDragOperation:]
        editing->dropped = [own = *own, what = what, moving = moving](const Runtime::Transfer& transfer, std::size_t slot) mutable {
            const Carried* const carried = CarriedOf(transfer, own);
            if (!carried) return false;
            moving = nullptr;
            *carried->taken = true;
            std::vector<std::string> shown = what.shown.Get();
            if (carried->standard) shown = what.standard;
            else if (carried->from) shown = ToolbarMoved(std::move(shown), *carried->from, slot);
            else shown.insert(shown.begin() + static_cast<std::ptrdiff_t>(std::min(slot, shown.size())), carried->id);
            if (shown != what.shown.Get()) what.shown.Set(std::move(shown));
            return true;
        };
        return editing;
    }

    // The items as they are shown, the dragged one taken out and a gap as wide where it would go.
    //@re D AppKit -[NSToolbarView draggingUpdated:]
    Runtime::Element body() const {
        const Runtime::Binding<bool> opened = what.customizing ? *what.customizing : Runtime::Binding<bool>([open = open] { return *open; }, [open = open](bool now) mutable { open = now; });
        const std::shared_ptr<const ToolbarEditing> editing = Editing(opened);
        const std::shared_ptr<const Moving> now = *moving;
        const std::vector<std::string> shown = what.shown.Get();
        std::vector<WindowToolbarItem> items;
        const auto gap = [&](std::size_t at) {
            if (!now || now->gap != at) return;
            const WindowToolbarItem* const item = ItemOf(what.allowed, now->what.id);
            if (!item) return;
            WindowToolbarItem empty{item->spec, Runtime::Element(Runtime::Spacer()).Id("gap")};
            empty.editing = editing, empty.gap = true;
            items.push_back(std::move(empty));
        };
        for (std::size_t i = 0; i < shown.size(); ++i) {
            gap(i);
            if (now && now->what.from == i) continue;
            const WindowToolbarItem* const item = ItemOf(what.allowed, shown[i]);
            if (!item) continue;
            items.push_back(*item);
            items.back().editing = editing, items.back().slot = i;
        }
        gap(shown.size());
        // An empty toolbar takes a drop too.
        if (items.empty()) items.push_back(ToolbarFlexibleSpace()), items.back().editing = editing, items.back().gap = true;

        Presentation presentation(PresentationKind::Sheet, opened);
        presentation.asked = opened.Get(), presentation.toolbar = true;
        presentation.content = Palette{what, [view = *this](std::string id, bool standard) mutable {
                                           Carried carried{.toolbar = *view.own, .id = std::move(id), .standard = standard};
                                           Runtime::Transfer out = view.Carry(carried);
                                           view.moving = std::make_shared<const Moving>(Moving{std::move(carried), std::nullopt});
                                           return out;
                                       }};
        return Presenting(Runtime::Element(content).WindowToolbar(std::move(items)), std::move(presentation));
    }
};

} // namespace

//@re D AppKit -[NSToolbarView _layoutOrderInsertionIndexForPoint:previousIndex:dragItem:]
std::size_t ToolbarSlotAt(std::span<const ToolbarSlot> slots, double x) {
    for (const ToolbarSlot& one : slots)
        if (x <= one.middle) return one.slot;
    return slots.empty() ? 0 : slots.back().slot + 1;
}

//@own: see the header
std::vector<std::string> ToolbarMoved(std::vector<std::string> shown, std::size_t from, std::size_t to) {
    if (from >= shown.size()) return shown;
    std::string id = std::move(shown[from]);
    shown.erase(shown.begin() + static_cast<std::ptrdiff_t>(from));
    if (to > from) --to;
    shown.insert(shown.begin() + static_cast<std::ptrdiff_t>(std::min(to, shown.size())), std::move(id));
    return shown;
}

} // namespace Glassier::Components

namespace Glassier::Runtime {

//@re D SwiftUI View.toolbar(id:content:)
Element Element::WindowToolbar(Components::ToolbarCustomization toolbar) && { return Components::CustomizedView{std::move(*this), std::move(toolbar)}; }

} // namespace Glassier::Runtime
