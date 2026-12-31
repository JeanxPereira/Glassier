#pragma once

#include <Glassier/Text/TextFace.h>

#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// The fonts of the machine and those a program brings, found in their files: what Font::Custom names and what a font panel lists.
namespace Glassier::Text {

// One face: a file's, one of a collection's, or a weight a variable font names.
struct InstalledFont {
    std::string family, style;   // "Inter", "Bold Italic"
    std::string name;            // the PostScript name of its face in the file: FontFace::Load takes it
    std::string fullName;        // "Inter Bold Italic"
    std::filesystem::path path;
    int weight = 400;            // from 100 to 900 as OpenType counts it, Regular 400 and Bold 700
    bool italic = false, monospaced = false;
    bool operator==(const InstalledFont&) const = default;
};
using InstalledFonts = std::vector<InstalledFont>;

// The faces in a font file, none in what is not one.
InstalledFonts FontsIn(const std::filesystem::path& file);
// Every font of the machine and of the program, by family and then by weight, the upright before the italic. The files are read at the first asking,
// which takes the time to open each of them; fonts installed later are not seen.
std::shared_ptr<const InstalledFonts> AllFonts();
// Their families, each once.
std::vector<std::string> FontFamilies();
// A program's own fonts: a file, or those in a folder. False when there is none in it. What was drawn without them stays as it is.
bool RegisterFonts(const std::filesystem::path& at);

// The face of a name: of a family, the one nearest a weight and with the slant where the family has it; else the face whose full or PostScript name
// it is, and where a heavier or a slanted one is asked for, that of its family. Null when no font has the name.
const InstalledFont* MatchFont(std::span<const InstalledFont> fonts, std::string_view name, FontWeight weight, bool italic);

// A name as a TextFace has it, the same for the same name for as long as the program runs; none for an empty one.
CustomFont FontNamed(std::string_view name);
// And the name.
std::string NameOf(CustomFont font);

} // namespace Glassier::Text
