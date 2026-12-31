#include <Glassier/Components/Menu.h>

#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Material/RoundedCorners.h>
#include <Glassier/Runtime/KeyBindings.h>
#include <Glassier/Symbol/Name.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace Glassier::Components {

namespace {

// Regular, small, mini, large: NSControlSize's order.
//@own: the index of a size in AppKit's order; an extra large menu is a large one (its font is above 14)
std::size_t SizeIndex(ControlSize size) {
    switch (size) {
    case ControlSize::Small: return 1;
    case ControlSize::Mini: return 2;
    case ControlSize::Large:
    case ControlSize::ExtraLarge: return 3;
    default: return 0;
    }
}

constexpr double kPadding = 5.0;          // _paddingOnEdge:, _selectionLayerFrameForView:
constexpr double kSeparatorHeight = 11.0; // _optimalSizeForMenuItemAtIndex:
constexpr double ImageTrailingMargin = 6.0; // -[NSMenuItemView _imageViewTrailingMargin]

// A palette's row: its symbols' size, the room each has beside and the row's over it (+[NSInlineMenuItemView preferredSizeForMenu:
// horizontalOffset:height:maximumAdditionalWidth:]), and the selection's inset in a cell (-[NSHorizontalMenuImpl _selectionLayerFrameForView:]).
//@re D AppKit _NSConfigureGreenButtonPaletteMenuItem
constexpr double kPaletteImage = 30.0, kPalettePoint = 17.0;
//@re D AppKit +[NSInlineMenuItemView preferredSizeForMenu:horizontalOffset:height:maximumAdditionalWidth:]
constexpr double kPaletteBeside = 16.0, kPaletteOver = 14.0, kPaletteEnds = 6.0 - 16.0, kPaletteMore = 48.0;
//@re D AppKit -[NSHorizontalMenuImpl _selectionLayerFrameForView:]
constexpr double kPaletteInset = 4.0;

//@re D AppKit +[NSInlineMenuItemView preferredSizeForMenu:horizontalOffset:height:maximumAdditionalWidth:]
double PaletteWidth(std::size_t cells, double offset) { return 2.0 * offset + static_cast<double>(cells) * (kPaletteImage + kPaletteBeside) + kPaletteEnds; }

// A submenu's arrow: the font's size less 4, at least 9.
//@own: the width an item's arrow takes in the key equivalents' column
double ArrowWidth(double pointSize) { return std::max(pointSize - 4.0, 9.0); }

//@re D AppKit _NSMenuItemSectionHeaderFontForFont
double HeaderSize(double pointSize) { return pointSize > 14.0 ? std::floor(pointSize * (11.0 / 13.0)) : 11.0; }

} // namespace

//@own: the command's keys before the item's own
std::optional<Runtime::KeyboardShortcut> MenuItem::Keys() const {
    if (!command.empty()) return Runtime::ProgramKeyBindings().Get().Of(command);
    return shortcut;
}

//@own: see the header
std::string MenuItem::KeyText() const {
    if (!keyEquivalent.empty()) return keyEquivalent;
    const std::optional<Runtime::KeyboardShortcut> keys = Keys();
    return keys ? Runtime::ShortcutText(*keys, Runtime::CurrentKeyboardSettings()) : std::string();
}

//@own: see the header
const MenuItem* ItemWithKeys(const std::vector<MenuItem>& items, const Runtime::KeyboardShortcut& pressed) {
    for (const MenuItem& item : items) {
        if (!item.enabled || item.separator) continue;
        if (item.HasSubmenu()) {
            if (const MenuItem* const inside = ItemWithKeys(item.submenu, pressed)) return inside;
        } else if (item.action && item.Keys() == pressed) {
            return &item;
        }
    }
    return nullptr;
}

//@re D AppKit -[NSContextMenuImpl lineHeight]
double MenuLineHeight(ControlSize size) {
    constexpr double heights[] = {24.0, 22.0, 19.0, 26.0};
    return heights[SizeIndex(size)];
}

//@re D AppKit -[NSContextMenuImpl _themeStateOuterPadding]
double MenuOuterPadding(ControlSize size) {
    constexpr double paddings[] = {16.0, 14.0, 12.0, 16.0};
    return paddings[SizeIndex(size)];
}

// The state column is the mark's width and 3, and 9 more when an item has one (_targetWidth, _markWidthForIndentationLevel:); the title
// starts 5 further in (drawRect:'s separator starts with it).
//@re D AppKit -[NSContextMenuImpl _optimalSizeForMenuItemAtIndex:]
Menu::Menu(MenuRequest request, const LabelMeasure& measure, double scale) : request_(std::move(request)) {
    constexpr double marks[] = {12.0, 10.0, 8.0, 12.0};
    const ControlSize size = request_.controlSize;
    pointSize_ = GlassButtonLabelFontSize(size);
    const double outer = MenuOuterPadding(size);
    const bool marked = std::any_of(request_.items.begin(), request_.items.end(), [](const MenuItem& item) { return item.Marked(); });
    line_ = MenuLineHeight(size);
    markWidth_ = marked ? marks[SizeIndex(size)] : 0.0;
    titleX_ = marked ? markWidth_ + 3.0 + 9.0 + 5.0 : outer;
    std::vector<std::string> seams;
    double titles = 0.0, keys = 0.0;
    for (const MenuItem& item : request_.items) {
        if (item.palette) {
            titles_.emplace_back(), keyTexts_.emplace_back(), keys_.emplace_back(), images_.emplace_back();
            continue;
        }
        titles_.push_back(item.separator ? Size{} : measure.Measure(item.title, item.header ? HeaderSize(pointSize_) : pointSize_, scale, seams));
        keyTexts_.push_back(item.KeyText());
        keys_.push_back(keyTexts_.back().empty() ? Size{} : measure.Measure(keyTexts_.back(), pointSize_, scale, seams));
        // The image: the symbol at the font's size, semibold, small (_defaultImageScale in a glass menu), 16 x 16 when it has no size.
        Size image{};
        if (!item.separator && !item.symbol.empty()) {
            image = measure.MeasureSymbolAt(item.symbol, pointSize_, scale, Symbol::SmallSemiboldScalars).value_or(Size{});
            if (image.width <= 0.0 || image.height <= 0.0) image = {16.0, 16.0};
        }
        if (item.picture) image = {16.0, 16.0};
        images_.push_back(image);
        sharedImage_ = std::max(sharedImage_, image.width);
        keys = std::max(keys, !item.HasSubmenu() ? std::ceil(keys_.back().width) : ArrowWidth(pointSize_));
    }
    // Every image's column is the widest symbol and _imageViewTrailingMargin (6); a section's other titles take it too when the
    // section has more items with a symbol than without (additionalTitleOffsetForItem:).
    indents_.assign(request_.items.size(), 0.0);
    for (std::size_t first = 0; first < request_.items.size();) {
        std::size_t last = first, with = 0, without = 0;
        for (; last < request_.items.size() && !request_.items[last].separator; ++last) (images_[last].width > 0.0 ? with : without) += 1;
        for (std::size_t i = first; i < last; ++i)
            if (images_[i].width > 0.0 || (with > without && sharedImage_ > 0.0)) indents_[i] = sharedImage_ + ImageTrailingMargin;
        first = last + 1;
    }
    // Once an item has an image, every item without one is measured as if its title came after the images' column, wherever it is drawn
    // (_performSharedImageSizePassIfNeeded... measures them all again).
    const double column = sharedImage_ > 0.0 ? std::floor(sharedImage_ + ImageTrailingMargin) : 0.0;
    for (std::size_t i = 0; i < request_.items.size(); ++i)
        if (!request_.items[i].separator && !request_.items[i].palette) titles = std::max(titles, (images_[i].width > 0.0 ? indents_[i] : column) + titles_[i].width);
    double width = std::max(std::ceil(titleX_ + titles) + (keys > 2.0 ? keys + 22.0 : 0.0) + outer, request_.minWidth);
    // How many a palette that starts at an item shows side by side, its alternates in the places of others.
    const auto cells = [&](std::size_t first) {
        std::size_t count = 0;
        for (std::size_t i = first; i < request_.items.size() && request_.items[i].palette; ++i) count += i == first || !request_.items[i].alternate;
        return count;
    };
    const auto starts = [&](std::size_t i) { return request_.items[i].palette && (i == 0 || !request_.items[i - 1].palette); };
    for (std::size_t i = 0; i < request_.items.size(); ++i)
        if (starts(i)) width = std::max(width, PaletteWidth(cells(i), 12.0 + column) + (marked ? markWidth_ + 3.0 + 9.0 : 0.0));
    // Alternates lie on the row they share, as wide as the widest of them whichever shows (seam MenuAlternateWidth: whether AppKit narrows the menu).
    hidden_.assign(request_.items.size(), false);
    double y = kPadding;
    for (std::size_t i = 0; i < request_.items.size(); ++i) {
        if (i > 0 && request_.items[i].alternate) {
            rows_.push_back(rows_.back());
            continue;
        }
        if (request_.items[i].palette) {
            // The stack is the row less 3 before the titles' start at each end, no narrower than its items ask for; past 48 more between
            // each two it is what they ask for. They share it alike
            // (-[NSInlineMenuItemView _titleFieldFrameRect]).
            if (!starts(i)) {
                const Rect& before = rows_.back();
                rows_.push_back({before.x + before.width, before.y, before.width, before.height});
                continue;
            }
            const std::size_t count = cells(i);
            const double left = titleX_ - 3.0, height = kPaletteImage + kPaletteOver;
            const double natural = PaletteWidth(count, titleX_) - 2.0 * left, given = std::max(natural, width - 2.0 * left);
            const double stack = given <= natural + kPaletteMore * static_cast<double>(count - 1) ? given : natural;
            rows_.push_back({left, y, stack / static_cast<double>(count), height});
            y += height;
            continue;
        }
        const double height = request_.items[i].separator ? kSeparatorHeight : std::max(std::ceil(std::max(titles_[i].height, images_[i].height)) + 6.0, MenuLineHeight(size));
        rows_.push_back({0.0, y, width, height});
        y += height;
    }
    size_ = {width, y + kPadding};
    Hold({});
    natural_ = frame_ = {0.0, 0.0, size_.width, size_.height};
    if (request_.positioned && *request_.positioned < rows_.size() && Selectable(*request_.positioned)) highlighted_ = request_.positioned;
}

// The item placed over the point, the frame then moved into the screen: past the right edge it ends there, past the left it starts there;
// the same down and up. A pull-down menu is a point under its button and 5 to its left; a submenu laps its parent by 5 with its first row
// level with the item, on the other side when the screen ends.
//@re D AppKit -[NSPopupMenuWindow updateWindowFrameTo:offset:animated:completion:]
Rect Menu::Place(const Rect& available) const {
    if (request_.rightToLeft) {
        // As the mirror at the screen's middle has it.
        const double twice = 2.0 * available.x + available.width;
        const auto mirrored = [&](Rect r) { return Rect{twice - r.x - r.width, r.y, r.width, r.height}; };
        const auto over = [&](const std::optional<Rect>& r) { return r ? std::optional(mirrored(*r)) : std::nullopt; };
        return mirrored(PlaceFrom(available, {twice - request_.at.x, request_.at.y}, over(request_.below), over(request_.beside)));
    }
    return PlaceFrom(available, request_.at, request_.below, request_.beside);
}

//@re D AppKit -[NSPopupMenuWindow updateWindowFrameTo:offset:animated:completion:]
Rect Menu::PlaceFrom(const Rect& available, Point at, const std::optional<Rect>& below, const std::optional<Rect>& beside) const {
    const double right = available.x + available.width, bottom = available.y + available.height;
    Rect frame{at.x, at.y, size_.width, size_.height};
    if (beside) {
        const Rect& item = *beside;
        frame.x = item.x + item.width - 5.0;
        if (frame.x + frame.width > right && item.x + 5.0 - frame.width >= available.x) frame.x = item.x + 5.0 - frame.width;
        frame.y = item.y - kPadding;
    } else if (below) {
        const Rect& button = *below;
        frame.x = button.x - 5.0;
        if (frame.x + frame.width > right) frame.x = button.x + button.width - frame.width;
        frame.y = button.y + button.height + 1.0;
    } else if (request_.positioned && *request_.positioned < rows_.size()) {
        const Rect& row = rows_[*request_.positioned];
        frame.x -= TitleX(*request_.positioned);
        frame.y -= row.y + row.height * 0.5;
    }
    frame.x = std::max(std::min(frame.x, right - frame.width), available.x);
    if (frame.height <= available.height) {
        frame.y = std::max(std::min(frame.y, bottom - frame.height), available.y);
    } else {
        // Too tall for the screen: at least four lines of it show.
        const double least = std::min(4.0 * line_, frame.height);
        frame.y = std::max(std::min(frame.y, std::max(bottom - least, available.y)), available.y + least - frame.height);
    }
    return frame;
}

// The tallest window leaves 6 points of the screen (_maximumSizeForScreen:), 3 at each end here.
//@own: the menu placed and cut to the screen
void Menu::Open(const Rect& available) {
    available_ = available;
    natural_ = Place(available);
    if (natural_.height > available.height - 6.0 && available.height > 6.0) available_ = {available.x, available.y + 3.0, available.width, available.height - 6.0};
    Cut();
}

//@own: the window's frame: what of the menu is on the screen
void Menu::Cut() {
    const double top = std::max(natural_.y, available_.y), bottom = std::min(natural_.y + natural_.height, available_.y + available_.height);
    frame_ = {natural_.x, top, natural_.width, std::max(bottom - top, 0.0)};
}

//@own: the menu moved under its window, up to its ends
bool Menu::Scroll(double points) {
    const double before = natural_.y;
    if (points > 0.0 && HiddenBelow()) natural_.y = std::max(natural_.y - points, available_.y + available_.height - natural_.height);
    if (points < 0.0 && HiddenAbove()) natural_.y = std::min(natural_.y - points, available_.y);
    if (natural_.y == before) return false;
    Cut();
    return true;
}

//@own: the item under a point of the window; the rows under the arrows are no item's
std::optional<std::size_t> Menu::ItemAt(Point p) const {
    if (p.x < 0.0 || p.x >= frame_.width) return std::nullopt;
    if (p.y < (HiddenAbove() ? line_ : 0.0) || p.y >= frame_.height - (HiddenBelow() ? line_ : 0.0)) return std::nullopt;
    if (request_.rightToLeft) p.x = size_.width - p.x;
    const double y = p.y + frame_.y - natural_.y;
    for (std::size_t i = 0; i < rows_.size(); ++i)
        if (!hidden_[i] && y >= rows_[i].y && y < rows_[i].y + rows_[i].height && p.x >= rows_[i].x && p.x < rows_[i].x + rows_[i].width) return i;
    return std::nullopt;
}

//@own: a row where it is on the screen
Rect Menu::RowFrame(std::size_t item) const {
    const Rect& row = rows_[item];
    return {natural_.x + (request_.rightToLeft ? size_.width - row.x - row.width : row.x), natural_.y + row.y, row.width, row.height};
}

// Of a group the item whose modifiers are all held and are the most; with none, the one that asks for the fewest. A highlighted item that goes
// leaves its highlight to the one in its place (_updateModifierFlagsTo:groupingUpdates: 0x18ABB6638).
//@re D AppKit -[NSCocoaMenuImpl _displayAlternateItemsInMenu:withModifiers:startIndex:endIndex:changeArray:]
bool Menu::Hold(Runtime::KeyModifiers held) {
    bool changed = false;
    const auto count = [](const Runtime::KeyModifiers& m) { return int{m.shift} + int{m.control} + int{m.option}; };
    for (std::size_t first = 0; first < request_.items.size();) {
        std::size_t last = first + 1;
        while (last < request_.items.size() && request_.items[last].alternate) ++last;
        std::optional<std::size_t> best;
        std::size_t least = first;
        for (std::size_t i = first; i < last; ++i) {
            const Runtime::KeyModifiers& asks = request_.items[i].modifiers;
            if (count(asks) < count(request_.items[least].modifiers)) least = i;
            if ((asks.shift && !held.shift) || (asks.control && !held.control) || (asks.option && !held.option)) continue;
            if (!best || count(asks) > count(request_.items[*best].modifiers)) best = i;
        }
        const std::size_t shows = best.value_or(least);
        const bool lit = highlighted_ && *highlighted_ >= first && *highlighted_ < last && *highlighted_ != shows;
        for (std::size_t i = first; i < last; ++i)
            if (hidden_[i] != (i != shows)) hidden_[i] = i != shows, changed = true;
        if (lit) highlighted_.reset(), Highlight(shows);
        first = last;
    }
    return changed;
}

//@own: another highlighted item, or none
bool Menu::Highlight(std::optional<std::size_t> item) {
    if (item && !Selectable(*item)) item.reset();
    if (item == highlighted_) return false;
    highlighted_ = item;
    return true;
}

//@own: the next item that can be chosen, around the ends, and the menu scrolled until it shows
void Menu::Step(bool forward) {
    const std::size_t count = request_.items.size();
    if (count == 0) return;
    std::size_t at = highlighted_.value_or(forward ? count - 1 : 0);
    // A palette is one step, taken at its first item.
    const auto beside = [&](std::size_t a, std::size_t b) { return request_.items[a].palette && request_.items[b].palette && rows_[a].y == rows_[b].y; };
    const std::optional<std::size_t> from = highlighted_;
    for (std::size_t tried = 0; tried < count; ++tried) {
        at = forward ? (at + 1) % count : (at + count - 1) % count;
        if (!Selectable(at) || (from && beside(*from, at))) continue;
        for (std::size_t i = 0; i < at; ++i)
            if (beside(i, at) && Selectable(i)) at = i;
        highlighted_ = at;
        for (std::size_t turns = 0; turns <= count; ++turns) {
            const Rect row = RowFrame(at);
            const double top = frame_.y + (HiddenAbove() ? line_ : 0.0), bottom = frame_.y + frame_.height - (HiddenBelow() ? line_ : 0.0);
            if (row.y < top - 0.5 ? !Scroll(row.y - top) : row.y + row.height > bottom + 0.5 ? !Scroll(row.y + row.height - bottom) : true) break;
        }
        return;
    }
}

//@own: the next of a palette's items along its row, up to its ends
bool Menu::StepAcross(bool forward) {
    if (!highlighted_ || !request_.items[*highlighted_].palette) return false;
    const double y = rows_[*highlighted_].y;
    for (std::size_t i = *highlighted_; forward ? ++i < rows_.size() : i-- > 0;) {
        if (!request_.items[i].palette || rows_[i].y != y) break;
        if (!Selectable(i)) continue;
        highlighted_ = i;
        break;
    }
    return true;
}

// The selection is the row inset by 5 with corners of 7 (_selectionLayerFrameForView:, _NSMenuSetupVisualEffectViewForSelection). The
// separator is CoreUI's MenuItemSeparator, one point: black at 26/255, in dark white at 36/255 (Aqua.car, DarkAqua.car: 0, 26 and 36, 36,
// taken as premultiplied grey and alpha).
//@re D AppKit -[NSContextMenuItemView drawRect:]
std::vector<ControlOverlay> Menu::Parts(Appearance appearance) const {
    std::vector<ControlOverlay> parts;
    const double outer = MenuOuterPadding(request_.controlSize);
    const bool dark = appearance == Appearance::Dark;
    const double offset = natural_.y - frame_.y;
    const auto placed = [&](std::size_t i) { return Rect{rows_[i].x, rows_[i].y + offset, rows_[i].width, rows_[i].height}; };
    if (highlighted_) {
        const Rect row = placed(*highlighted_);
        const Rect lit = request_.items[*highlighted_].palette
                             ? Rect{row.x + kPaletteInset, row.y + kPaletteInset, row.width - 2.0 * kPaletteInset, row.height - 2.0 * kPaletteInset}
                             : Rect{kPadding, row.y, size_.width - 2.0 * kPadding, row.height};
        parts.push_back({lit, 7.0, request_.selection ? request_.selection->fill : request_.tint ? *request_.tint : AccentColor(appearance), 1.0, {}});
    }
    for (std::size_t i = 0; i < request_.items.size(); ++i) {
        const MenuItem& item = request_.items[i];
        if (hidden_[i]) continue;
        const Rect row = placed(i);
        if (row.y + row.height <= 0.0 || row.y >= frame_.height) continue;
        if (item.separator) {
            const float grey = dark ? 1.0f : 0.0f;
            parts.push_back({{titleX_, row.y + 5.0, size_.width - titleX_ - outer, 1.0}, 0.0, {grey, grey, grey, (dark ? 36.0f : 26.0f) / 255.0f}, 1.0, {}});
            continue;
        }
        const Color color = highlighted_ == i ? (request_.selection ? request_.selection->content : LitMenuItemColor(request_.tint ? *request_.tint : AccentColor(appearance)))
                                              : HierarchicalColor(item.enabled ? HierarchicalLevel::Primary : HierarchicalLevel::Tertiary, appearance);
        if (item.palette) {
            ControlOverlay image;
            image.frame = row, image.color = color, image.symbol = item.symbol, image.hierarchical = item.hierarchical;
            image.pointSize = kPalettePoint, image.weight = Symbol::MediumMediumScalars;
            parts.push_back(std::move(image));
            continue;
        }
        if (item.checked) {
            ControlOverlay mark;
            // Beside an image the mark ends 5 before it (the image's x less 2, the mark, less 3). Without one it is 1 to the right in a menu from right to left.
            mark.frame = {titleX_ - (images_[i].width > 0.0 || request_.rightToLeft ? 4.0 : 3.0) - markWidth_, row.y, markWidth_, row.height};
            mark.color = color, mark.symbol = "checkmark"_symbol, mark.pointSize = pointSize_, mark.weight = Symbol::SmallSemiboldScalars;
            parts.push_back(std::move(mark));
        } else if (item.mark) {
            // An image that is no symbol keeps its size, in the middle of the marks' column.
            ControlOverlay mark;
            const double right = titleX_ - (images_[i].width > 0.0 ? 4.0 : 3.0);
            mark.frame = {right - (markWidth_ + item.markSize.width) * 0.5, row.y + (row.height - item.markSize.height) * 0.5, item.markSize.width, item.markSize.height};
            mark.multiply = color, mark.picture = item.mark, mark.pictureKey = item.markKey;
            parts.push_back(std::move(mark));
        }
        const auto line = [&](const std::string& text, const Size& size, double x, Color textColor) {
            ControlOverlay part;
            part.frame = {x, row.y + (row.height - size.height) * 0.5, size.width, size.height};
            part.color = textColor, part.text = text, part.pointSize = item.header ? HeaderSize(pointSize_) : pointSize_, part.semibold = item.header;
            parts.push_back(std::move(part));
        };
        // The image view: a point past the offset, the shared width, the row's height; the symbol in its middle, in the title's colour.
        if (images_[i].width > 0.0) {
            ControlOverlay image;
            image.frame = {titleX_ + 1.0, row.y, sharedImage_, row.height};
            image.color = color, image.symbol = item.symbol, image.pointSize = pointSize_, image.weight = Symbol::SmallSemiboldScalars;
            if (item.picture) {
                image.symbol.clear(), image.picture = item.picture(), image.pictureKey = item.pictureKey;
                image.frame = {titleX_ + 1.0 + (sharedImage_ - 16.0) * 0.5, row.y + (row.height - 16.0) * 0.5, 16.0, 16.0};
                // One that is not square keeps its shape in it.
                if (const auto& p = image.picture; p && p->width > 0 && p->height > 0 && p->width != p->height) {
                    const double k = 16.0 / std::max(p->width, p->height), w = p->width * k, h = p->height * k;
                    image.frame = {image.frame.x + (16.0 - w) * 0.5, image.frame.y + (16.0 - h) * 0.5, w, h};
                }
            }
            if (!item.picture || image.picture) parts.push_back(std::move(image));
        }
        line(item.title, titles_[i], TitleX(i), color);
        if (item.HasSubmenu()) {
            ControlOverlay arrow;
            arrow.frame = {size_.width - outer - ArrowWidth(pointSize_), row.y, ArrowWidth(pointSize_), row.height};
            arrow.color = color, arrow.symbol = request_.rightToLeft ? "chevron.left"_symbol : "chevron.right"_symbol, arrow.pointSize = pointSize_, arrow.weight = Symbol::SmallRegularScalars;
            parts.push_back(std::move(arrow));
        } else if (!keyTexts_[i].empty()) {
            const Color keys = highlighted_ == i ? color : HierarchicalColor(item.enabled ? HierarchicalLevel::Secondary : HierarchicalLevel::Tertiary, appearance);
            line(keyTexts_[i], keys_[i], size_.width - outer - keys_[i].width, keys);
        }
    }
    // A cut menu: the rows end at the arrows, each in a line of its own (createScrollPositionIndicators).
    const bool above = HiddenAbove(), below = HiddenBelow();
    if (above || below) {
        const Rect clip{0.0, above ? line_ : 0.0, frame_.width, std::max(frame_.height - (above ? line_ : 0.0) - (below ? line_ : 0.0), 0.0)};
        for (ControlOverlay& part : parts) part.clip = clip;
        const auto arrow = [&](const char* name, double y) {
            ControlOverlay part;
            part.frame = {0.0, y, frame_.width, line_};
            part.color = HierarchicalColor(HierarchicalLevel::Primary, appearance);
            part.symbol = name, part.pointSize = pointSize_, part.weight = Symbol::SmallRegularScalars;
            parts.push_back(std::move(part));
        };
        if (above) arrow("chevron.up"_symbol, 0.0);
        if (below) arrow("chevron.down"_symbol, frame_.height - line_);
    }
    if (request_.rightToLeft)
        for (ControlOverlay& part : parts) MirrorPart(part, size_.width);
    return parts;
}

//@own: the layers made over a window's context
bool MenuLayers::Prepare(Render::Context& context, const std::filesystem::path& font, const std::filesystem::path& symbols, std::string* error) {
    if (parts_) return true;
    auto parts = std::make_unique<ControlLayers>();
    if (!parts->SetFonts(context, font, symbols, error)) return false;
    behind_ = std::make_unique<ContentsLayer>(context);
    glass_ = std::make_unique<GlassGroupLayer>();
    parts_ = std::move(parts);
    return true;
}

//@own: what Prepare made, given back before the context goes
void MenuLayers::Release() {
    ArrangeSublayers(root_, {});
    behind_.reset(), glass_.reset(), parts_.reset();
}

// NSGlassEffectView with a corner radius of 12 and the subvariant "menu".
//@re D AppKit -[NSContextMenuImpl loadView]
GlassShape MenuGlass(Size menu, Point origin, Appearance appearance, double scale, double radius) {
    GlassShape shape;
    shape.configuration.Variant = Material::Recipe::GlassVariant::Menu;
    shape.configuration.Appearance = appearance == Appearance::Dark ? Material::Recipe::GlassAppearance::Dark : Material::Recipe::GlassAppearance::Light;
    shape.configuration.Width = menu.width, shape.configuration.Height = menu.height;
    Material::SdfEffect::FixedRoundedRect rounded;
    rounded.width = menu.width, rounded.height = menu.height;
    rounded.cornerWidth = radius, rounded.cornerHeight = 0.0;
    rounded.kind = 0, rounded.style = 1;
    const Material::SdfEffect::RenderLayerCorners corners = Material::SdfEffect::CopyRenderLayerCorners(Material::SdfEffect::SetRoundedCorners(rounded));
    shape.configuration.CornerRadius = corners.cornerRadius;
    shape.configuration.CornerCurve = corners.cornerCurve;
    shape.x = origin.x * scale, shape.y = origin.y * scale, shape.scale = scale;
    return shape;
}

//@own: the glass over the picture behind it
void MenuLayers::UpdateGlass(Render::LayerContext& layers, Size menu, Size parent, Point origin, const Image& backdrop, const std::string& key,
                             Appearance appearance, double scale) {
    SetLayerFrame(root_, {0.0, 0.0, parent.width, parent.height});
    behind_->Show(key, backdrop, 0, 0, scale);
    GlassScene scene;
    scene.shapes = {MenuGlass(menu, origin, appearance, scale)};
    glass_->Update(layers, scene, parent);
    Render::Layer* const order[] = {&behind_->Root(), &glass_->Root()};
    ArrangeSublayers(root_, order);
}

//@own: the body behind, the glass and the parts over it
void MenuLayers::Update(Render::LayerContext& layers, const Menu& menu, const Image& backdrop, const std::string& key, Appearance appearance, double scale) {
    const Size window{menu.Frame().width, menu.Frame().height};
    UpdateGlass(layers, window, window, {0.0, 0.0}, backdrop, key, appearance, scale);
    parts_->Update(layers, menu.Parts(appearance), {}, window, scale);
    Render::Layer* const order[] = {&behind_->Root(), &glass_->Root(), &parts_->Root()};
    ArrangeSublayers(root_, order);
}

//@own: the body's pixels under a frame, over the screen's, or its edges repeated outside it
Image MenuBackdrop(const Image& body, const Rect& frame, double scale, const Image* screen) {
    const int width = static_cast<int>(std::lround(frame.width * scale)), height = static_cast<int>(std::lround(frame.height * scale));
    const int left = static_cast<int>(std::lround(frame.x * scale)), top = static_cast<int>(std::lround(frame.y * scale));
    Image out = Image::Make(width, height);
    if (body.width <= 0 || body.height <= 0) return out;
    const bool over = screen != nullptr && screen->width == width && screen->height == height;
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            float* to = out.Pixel(x, y);
            const bool inside = left + x >= 0 && top + y >= 0 && left + x < body.width && top + y < body.height;
            const float* from = inside || !over ? body.Pixel(std::clamp(left + x, 0, body.width - 1), std::clamp(top + y, 0, body.height - 1)) : nullptr;
            const float alpha = from != nullptr ? from[3] : 0.0f;
            for (int c = 0; c < 3; ++c) to[c] = (from != nullptr ? from[c] : 0.0f) + (over ? (1.0f - alpha) * screen->Pixel(x, y)[c] : 0.0f);
            to[3] = 1.0f;
        }
    return out;
}

//@own: any pixel of the frame the body does not cover whole
bool MenuLeavesBody(const Image& body, const Rect& frame, double scale) {
    const int left = static_cast<int>(std::lround(frame.x * scale)), top = static_cast<int>(std::lround(frame.y * scale));
    const int right = left + static_cast<int>(std::lround(frame.width * scale)) - 1, bottom = top + static_cast<int>(std::lround(frame.height * scale)) - 1;
    if (left < 0 || top < 0 || right >= body.width || bottom >= body.height) return true;
    for (const int x : {left, right})
        for (const int y : {top, bottom})
            if (body.Pixel(x, y)[3] < 1.0f) return true;
    return false;
}

} // namespace Glassier::Components
