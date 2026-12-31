#include <Glassier/Text/FontCascade.h>

#include <Glassier/Platform/Locale.h>
#include <Glassier/Text/SystemFont.h>

#include "FontFaceImpl.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <mutex>
#include <utility>

namespace Glassier::Text {

namespace {

// Of the nine classes, ultralight to black. PingFang's and Apple SD Gothic Neo's heaviest is their eighth.
constexpr std::array<const char*, 9> kStyles{"Ultralight", "Thin", "Light", "Regular", "Medium", "Semibold", "Bold", "Heavy", "Black"};
constexpr std::array<const char*, 9> kJapanese{"W0", "W1", "W2", "W4", "W5", "W5", "W6", "W7", "W8"};
constexpr std::array<const char*, 9> kKorean{"Thin", "UltraLight", "Light", "Regular", "Medium", "SemiBold", "Bold", "Heavy", "Heavy"};
constexpr std::array<const char*, 9> kThai{"Light", "Light", "Light", "Regular", "Bold", "Bold", "Bold", "Bold", "Bold"};

//@own: whether the language is `code`, with or without more after it
bool Is(const std::string& language, std::string_view code) { return language.starts_with(code) && (language.size() == code.size() || language[code.size()] == '-' || language[code.size()] == '_'); }

//@own: the language a font's glyphs are asked for in
const char* LanguageOf(CascadeFont font) {
    switch (font) {
    case CascadeFont::SimplifiedChinese: return "zh-Hans";
    case CascadeFont::TraditionalChinese: return "zh-Hant";
    case CascadeFont::HongKongChinese: return "zh-HK";
    case CascadeFont::MacaoChinese: return "zh-MO";
    case CascadeFont::Japanese: return "ja";
    case CascadeFont::Korean: return "ko";
    case CascadeFont::Arabic: return "ar";
    case CascadeFont::Hebrew: return "he";
    case CascadeFont::Thai: return "th";
    case CascadeFont::Devanagari: return "hi";
    }
    return "";
}

// What UseScripts set, its lock, and a number that each setting raises.
struct Chosen {
    std::mutex mutex;
    std::vector<FontCascade::File> files;
    std::atomic<unsigned> turn{0};
};
//@own: made at its first use
Chosen& TheChosen() {
    static Chosen chosen;
    return chosen;
}

} // namespace

//@own: the files every line's other scripts come from (see the header)
void UseScripts(std::vector<FontCascade::File> files) {
    Chosen& chosen = TheChosen();
    const std::lock_guard<std::mutex> lock(chosen.mutex);
    chosen.files = std::move(files);
    ++chosen.turn;
}

//@own: a cascade is one thread's, so each has its own of the same files, which are mapped once
FontCascade* FontCascade::Current() {
    thread_local std::unique_ptr<FontCascade> mine;
    thread_local unsigned turn = 0;
    Chosen& chosen = TheChosen();
    if (turn != chosen.turn.load()) {
        const std::lock_guard<std::mutex> lock(chosen.mutex);
        turn = chosen.turn.load();
        std::vector<std::string> languages = Platform::ProcessLanguages();
        if (languages.empty()) languages = Platform::UserLanguages();
        mine = chosen.files.empty() ? nullptr : std::make_unique<FontCascade>(chosen.files, languages);
    }
    return mine.get();
}

//@re D CoreText CreateOrderedLanguages
std::vector<CascadeFont> CascadeOrder(const std::vector<std::string>& languages) {
    std::vector<CascadeFont> order;
    const auto add = [&](CascadeFont font) {
        if (std::ranges::find(order, font) == order.end()) order.push_back(font);
    };
    for (const std::string& language : languages) {
        if (Is(language, "zh-HK") || Is(language, "zh-Hant-HK")) add(CascadeFont::HongKongChinese);
        else if (Is(language, "zh-MO") || Is(language, "zh-Hant-MO")) add(CascadeFont::MacaoChinese);
        else if (Is(language, "zh-Hant") || Is(language, "zh-TW")) add(CascadeFont::TraditionalChinese);
        else if (Is(language, "zh")) add(CascadeFont::SimplifiedChinese);
        else if (Is(language, "ja")) add(CascadeFont::Japanese);
        else if (Is(language, "ko")) add(CascadeFont::Korean);
        else if (Is(language, "ar")) add(CascadeFont::Arabic);
    }
    for (const CascadeFont font : {CascadeFont::SimplifiedChinese, CascadeFont::TraditionalChinese, CascadeFont::HongKongChinese, CascadeFont::MacaoChinese, CascadeFont::Japanese, CascadeFont::Korean,
                                   CascadeFont::Arabic, CascadeFont::Hebrew, CascadeFont::Thai, CascadeFont::Devanagari})
        add(font);
    return order;
}

//@re D CoreText TDescriptorSource::MakeSpliceDescriptor
std::string CascadeFontName(CascadeFont font, int weightClass) {
    const auto at = static_cast<std::size_t>(std::clamp(weightClass, 1, 9) - 1);
    const char* const heaviest = kStyles[std::min<std::size_t>(at, 7)];
    switch (font) {
    case CascadeFont::SimplifiedChinese: return std::string(".PingFangUITextSC-") + heaviest;
    case CascadeFont::TraditionalChinese: return std::string(".PingFangUITextTC-") + heaviest;
    case CascadeFont::HongKongChinese: return std::string(".PingFangUITextHK-") + heaviest;
    case CascadeFont::MacaoChinese: return std::string(".PingFangUITextMO-") + heaviest;
    case CascadeFont::Japanese: return std::string(".HiraKakuInterface-") + kJapanese[at];
    case CascadeFont::Korean: return std::string(".AppleSDGothicNeoI-") + kKorean[at];
    case CascadeFont::Arabic: return std::string(".SFArabic-") + kStyles[at];
    case CascadeFont::Hebrew: return std::string(".SFHebrew-") + kStyles[at];
    case CascadeFont::Thai: return std::string(".ThonburiUI-") + kThai[at];
    case CascadeFont::Devanagari: return std::string(".SFDevanagari-") + kStyles[at];
    }
    return {};
}

//@own: the nearest of the system font's named instances (.SFNS-Ultralight to .SFNS-Black, its fvar's)
int WeightClassOf(double weight) {
    constexpr std::array<double, 9> kWeights{30.925, 110.725, 274.315, 400.0, 510.0, 590.0, 700.0, 860.0, 1000.0};
    const auto nearest = std::ranges::min_element(kWeights, {}, [&](double one) { return std::fabs(one - weight); });
    return static_cast<int>(nearest - kWeights.begin()) + 1;
}

//@re D CoreText GetExuberatedGroupForLanguage
int TallnessOf(const std::string& language) {
    constexpr std::pair<const char*, int> kGroups[] = {{"Arab", 2}, {"Aran", 4}, {"Armn", 1}, {"Beng", 3}, {"Deva", 3}, {"Gujr", 3}, {"Guru", 3}, {"Laoo", 3}, {"Thai", 3}, {"Khmr", 4}, {"Knda", 4}, {"Mymr", 4}, {"Telu", 4}, {"Tibt", 4}, {"Mlym", 2}, {"Orya", 2}, {"Taml", 2}, {"Sinh", 1}};
    for (const char* const one : {"vi", "lut", "fla"})
        if (Is(language, one)) return 2;
    const std::string script = Platform::LikelyScript(language);
    const auto group = std::ranges::find(kGroups, script, [](const auto& one) { return std::string_view(one.first); });
    return group != std::end(kGroups) ? group->second : 0;
}

//@own: the files in the cascade's order
FontCascade::FontCascade(std::vector<File> files, const std::vector<std::string>& languages) {
    for (const CascadeFont font : CascadeOrder(languages))
        for (File& file : files)
            if (file.font == font) files_.push_back(std::move(file));
}

//@own: a font at a weight, read at its first asking; null for one that cannot be
std::shared_ptr<FontFace> FontCascade::Face(CascadeFont font, int weight) {
    if (const auto kept = faces_.find({font, weight}); kept != faces_.end()) return kept->second;
    std::shared_ptr<FontFace> face;
    if (const auto file = std::ranges::find(files_, font, &File::font); file != files_.end()) face = FontFace::Load(file->path, CascadeFontName(font, weight));
    return faces_[{font, weight}] = std::move(face);
}

//@re D CoreText CopyFontFallbacksForLanguages
FontCascade::Found FontCascade::For(char32_t character, double weight, double pointSize) {
    const int of = WeightClassOf(weight);
    for (const File& file : files_) {
        const std::shared_ptr<FontFace> face = Face(file.font, of);
        hb_codepoint_t glyph = 0;
        if (!face || hb_font_get_nominal_glyph(face->Handle().hbFont, character, &glyph) == 0) continue;
        const std::tuple key{file.font, of, pointSize};
        if (const auto kept = sized_.find(key); kept != sized_.end()) return kept->second;
        Found found{face, 0.0, LanguageOf(file.font)};
        // A font with an optical size is another face at each.
        const auto optical = std::ranges::find(face->Axes(), Tag('o', 'p', 's', 'z'), &AxisInfo::tag);
        if (optical != face->Axes().end()) {
            found.face = FontFace::Load(file.path, CascadeFontName(file.font, of));
            const AxisValue axes[] = {{Tag('w', 'g', 'h', 't'), face->Coordinate(Tag('w', 'g', 'h', 't'))}, {optical->tag, std::clamp(pointSize, optical->minimum, optical->maximum)}};
            if (!found.face || !found.face->SetVariation(axes)) continue;
        }
        found.trackingUnits = UnscaledTrackAmount(*found.face, 0.0, pointSize);
        if (sized_.size() >= 64) sized_.clear();
        return sized_.emplace(key, std::move(found)).first->second;
    }
    return {};
}

} // namespace Glassier::Text
