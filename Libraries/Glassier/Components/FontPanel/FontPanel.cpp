#include <Glassier/Components/FontPanel.h>

#include "Text/Fold.h"

#include <Glassier/Components/List.h>
#include <Glassier/Components/PopUpButton.h>
#include <Glassier/Components/PushButton.h>
#include <Glassier/Components/SearchField.h>
#include <Glassier/Components/Text.h>
#include <Glassier/Components/TextField.h>
#include <GlassierWords/Strings.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <limits>
#include <optional>
#include <utility>

namespace Glassier::Components {

using namespace GlassierWords;

namespace {

//@re D AppKit +[NSFontPanel _createFontPanelSizeRep]
constexpr std::array<int, 15> kSizes{9, 10, 11, 12, 13, 14, 18, 24, 36, 48, 64, 72, 96, 144, 288};

//@own: OpenType's weight as one of the nine
FontWeight WeightOf(const Text::InstalledFont& face) { return static_cast<FontWeight>(std::clamp((face.weight + 50) / 100, 1, 9) - 1); }

//@own: the machine's face a font is drawn with, null for the system's
const Text::InstalledFont* FaceOf(const Font& font) {
    if (font.face.custom == Text::CustomFont::None) return nullptr;
    return Text::MatchFont(*Text::AllFonts(), Text::NameOf(font.face.custom), font.face.weight, font.face.italic);
}

//@own: a size without the zeros after its point
std::string SizeText(double size) {
    std::array<char, 32> out;
    const auto [end, error] = std::to_chars(out.data(), out.data() + out.size(), std::round(size * 100.0) / 100.0);
    return error == std::errc() ? std::string(out.data(), end) : std::string();
}

struct FontPanelView {
    Runtime::Binding<Font> font;
    Runtime::State<std::string> search = std::string();
    Runtime::State<bool> fixed = false;
    Runtime::State<std::optional<std::string>> typed = std::optional<std::string>();   // the size while it is being written and is none

    //@own: a list under its name
    static Runtime::Element Column(const std::string& title, Runtime::Element list, double width) {
        return Runtime::VStack({Runtime::HorizontalAlignment::Leading, 4.0}, Text(title, 11.0, HierarchicalLevel::Secondary), std::move(list)).Frame({.width = width});
    }
    //@own: rows of words, known by the words
    static Runtime::Element Words(const std::vector<std::string>& words, Runtime::Binding<std::optional<std::string>> chosen) {
        std::vector<Runtime::LazySection> sections;
        sections.push_back(Runtime::ForEach(words, [](const std::string& word) { return word; }, [](const std::string& word) { return Text(word).LineLimit(1).ListRowSeparator(false); }));
        // It opens at the one chosen.
        return Runtime::ScrollViewReader([sections = std::move(sections), chosen = std::move(chosen)](const Runtime::ScrollViewProxy& proxy) {
            return List(sections, chosen, {.style = ListStyle::Bordered, .text = [](const std::string& id) { return id; }}).OnAppear([proxy, chosen] {
                if (const auto at = chosen.Get()) proxy.ScrollTo(*at, Runtime::UnitPoint::Center());
            });
        });
    }

    //@re D AppKit -[NSFontPanel _searchChanged:]
    std::vector<std::string> Families(const Text::InstalledFonts& fonts) const {
        std::vector<std::string> families;
        const std::u32string sought = Text::FoldedForSearch(*search);
        for (const Text::InstalledFont& face : fonts)
            if ((families.empty() || families.back() != face.family) && (!*fixed || face.monospaced) && Text::FoldedForSearch(face.family).contains(sought)) families.push_back(face.family);
        return families;
    }

    //@own: see the header
    Runtime::Element body() {
        const auto fonts = Text::AllFonts();
        const Font now = font.Get();
        const Text::InstalledFont* const face = FaceOf(now);
        const std::string family = face ? face->family : std::string(), style = face ? face->style : std::string();
        std::vector<std::string> styles, sizes;
        for (const Text::InstalledFont& one : *fonts)
            if (one.family == family && std::ranges::find(styles, one.style) == styles.end()) styles.push_back(one.style);
        for (const int size : kSizes) sizes.push_back(std::to_string(size));

        const Runtime::Binding<std::optional<std::string>> chosenFamily([family] { return family.empty() ? std::nullopt : std::optional(family); }, [font = font, fonts, now](const std::optional<std::string>& name) mutable {
            //@re D AppKit -[NSFontPanel _chooseBestMatchingFace]
            const Text::InstalledFont* const best = name ? Text::MatchFont(*fonts, *name, now.face.weight, now.face.italic) : nullptr;
            if (best) font.Set(FontOf(*fonts, *best, now.pointSize));
        });
        const Runtime::Binding<std::optional<std::string>> chosenStyle([style] { return style.empty() ? std::nullopt : std::optional(style); }, [font = font, fonts, now, family](const std::optional<std::string>& name) mutable {
            const auto at = std::ranges::find_if(*fonts, [&](const Text::InstalledFont& one) { return one.family == family && one.style == name; });
            if (at != fonts->end()) font.Set(FontOf(*fonts, *at, now.pointSize));
        });
        const auto resize = [font = font, now](double size) {
            Font changed = now;
            changed.pointSize = size, changed.style.reset();
            font.Set(changed);
        };
        const Runtime::Binding<std::optional<std::string>> chosenSize([size = SizeText(now.pointSize)] { return std::optional(size); }, [resize, typed = typed](const std::optional<std::string>& name) mutable {
            if (name) typed.Set(std::nullopt), resize(std::stod(*name));
        });
        const auto write = [resize, typed = typed](const std::string& text) {
            double size = 0.0;
            const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), size);
            const bool whole = error == std::errc() && end == text.data() + text.size() && size >= 1.0 && size <= 10000.0;
            typed.Set(text);
            if (whole) resize(size);
        };

        const Runtime::Element collection = PopUpButton({"All Fonts"_localized, "Fixed Width"_localized}, *fixed ? 1 : 0, [fixed = fixed](int which) { fixed.Set(which == 1); });
        return Runtime::VStack({Runtime::HorizontalAlignment::Leading, 10.0},
                               Text(FontName(now)).Font(now).LineLimit(1).Frame(Runtime::FlexFrameOptions{.maxWidth = std::numeric_limits<double>::infinity()}).Frame({.height = 44.0}).Clipped(),
                               Runtime::HStack({Runtime::VerticalAlignment::Center, 8.0}, collection, EditedSearchField("Search"_localized, search, false)),
                               Runtime::HStack({Runtime::VerticalAlignment::Top, 8.0}, Column("Family"_localized, Words(Families(*fonts), chosenFamily), 190.0), Column("Style"_localized, Words(styles, chosenStyle), 130.0),
                                               Column("Size"_localized,
                                                      Runtime::VStack({Runtime::HorizontalAlignment::Leading, 4.0}, TextField("Size"_localized, (*typed).value_or(SizeText(now.pointSize)), write), Words(sizes, chosenSize)), 70.0)))
            .Padding(12.0)
            .Frame({.width = 430.0, .height = 380.0});
    }
};

struct FontPickerView {
    Runtime::Binding<Font> font;
    Runtime::State<bool> shown = false;
    //@own: the font's name and its size, and the panel under them
    Runtime::Element body() {
        const Font now = font.Get();
        return PushButton(FontName(now) + " " + SizeText(now.pointSize), [shown = shown] { shown.Set(!*shown); }).Popover(shown, FontPanel(font));
    }
};

} // namespace

//@own: see the header
Font FontOf(std::span<const Text::InstalledFont> fonts, const Text::InstalledFont& face, double pointSize) {
    Font font = Font::Custom(face.family, pointSize);
    font.face.weight = WeightOf(face), font.face.italic = face.italic;
    const Text::InstalledFont* const met = Text::MatchFont(fonts, face.family, font.face.weight, face.italic);
    if (met == nullptr || *met != face) font.face.custom = Text::FontNamed(face.name);
    return font;
}

//@own: see the header
std::string FontName(const Font& font) {
    const Text::InstalledFont* const face = FaceOf(font);
    if (face == nullptr) return "System"_localized;
    return face->fullName.empty() ? face->family + " " + face->style : face->fullName;
}

//@own: see the header
Runtime::Element FontPanel(Runtime::Binding<Font> font) { return FontPanelView{std::move(font)}; }
//@own: see the header
Runtime::Element FontPicker(Runtime::Binding<Font> font) { return FontPickerView{std::move(font)}; }

} // namespace Glassier::Components
