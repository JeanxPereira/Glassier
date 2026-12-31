#pragma once

// The fonts that stand in for the system font in the scripts it does not have, as CoreText's cascade orders and names them (Glassier-Evidence
// Notes/CoreText/ScriptCascade24K312.md): each at the weight of the text, with the optical size and the tracking of its own.
//
// Not here: the scripts whose fonts are not listed below, the fonts of symbols that stand beside a Chinese or a Japanese one, and what CoreText
// takes out of the system font for them (their own quotation marks and dashes).
#include <Glassier/Text/FontFace.h>

#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <tuple>
#include <vector>

namespace Glassier::Text {

enum class CascadeFont : std::uint8_t { SimplifiedChinese, TraditionalChinese, HongKongChinese, MacaoChinese, Japanese, Korean, Arabic, Hebrew, Thai, Devanagari };

class FontCascade {
public:
    struct File {
        CascadeFont font{};
        std::filesystem::path path;
    };
    struct Found {
        std::shared_ptr<FontFace> face;   // null: no font has the character
        double trackingUnits = 0.0;       // in the font's own units
        const char* language = "";
    };

    // `languages` the person's, best first: which font a character of Chinese is drawn with, for one, is theirs to say. A file that cannot be read
    // is passed over. One thread only, that of the faces it is set on.
    FontCascade(std::vector<File> files, const std::vector<std::string>& languages);

    // What UseScripts chose, for the calling thread; null without a choice.
    static FontCascade* Current();

    // The first font that has the character, at a weight of the system font's own axis.
    Found For(char32_t character, double weight, double pointSize);

private:
    std::shared_ptr<FontFace> Face(CascadeFont font, int weight);

    std::vector<File> files_;   // in the cascade's order
    std::map<std::pair<CascadeFont, int>, std::shared_ptr<FontFace>> faces_;
    std::map<std::tuple<CascadeFont, int, double>, Found> sized_;
};

// Every line of a face without a cascade of its own takes what its font does not have from these files from here on: called once, before the first
// text, for what is measured and drawn before it is kept as it was. The languages are the process's (Platform::ProcessLanguages) when a thread first
// draws. A file that is not there is passed over.
void UseScripts(std::vector<FontCascade::File> files);

// The fonts' order for a person's languages: theirs, then Chinese, Japanese, Korean and Arabic, then the scripts that are of one font.
std::vector<CascadeFont> CascadeOrder(const std::vector<std::string>& languages);

// The PostScript name of the font of a weight's class, 1 (ultralight) to 9 (black).
std::string CascadeFontName(CascadeFont font, int weightClass);
// The class of a weight of the system font's axis.
int WeightClassOf(double weight);

// How much taller than the system font's a language's lines are: 0 not at all, to 4. A text style has a line height for 2, 3 and 4 where its
// table gives one; 1 has none.
int TallnessOf(const std::string& language);

} // namespace Glassier::Text
