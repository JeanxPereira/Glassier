#include <Glassier/Text/Fonts.h>

#include "../Platform/FontFolders.h"

#include <Glassier/Platform/MappedFile.h>
#include <Glassier/Text/FontFace.h>

#include <hb-ot.h>
#include <hb.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <map>
#include <mutex>
#include <set>
#include <thread>
#include <tuple>
#include <utility>

namespace Glassier::Text {

namespace {

//@own: one of a face's names in English, empty when it has none
std::string Name(hb_face_t* face, hb_ot_name_id_t id) {
    char text[256];
    unsigned length = sizeof(text);
    hb_ot_name_get_utf8(face, id, HB_LANGUAGE_INVALID, &length, text);
    return {text, length};
}

//@own: the first of two names a face has
std::string Name(hb_face_t* face, hb_ot_name_id_t id, hb_ot_name_id_t otherwise) {
    std::string name = Name(face, id);
    return name.empty() ? Name(face, otherwise) : name;
}

//@own: a face's names and what its OS/2 and post tables say of it, one for each weight a variable font names
void Describe(hb_face_t* face, const std::filesystem::path& path, InstalledFonts& out) {
    InstalledFont font;
    font.family = Name(face, HB_OT_NAME_ID_TYPOGRAPHIC_FAMILY, HB_OT_NAME_ID_FONT_FAMILY), font.style = Name(face, HB_OT_NAME_ID_TYPOGRAPHIC_SUBFAMILY, HB_OT_NAME_ID_FONT_SUBFAMILY);
    font.name = Name(face, HB_OT_NAME_ID_POSTSCRIPT_NAME), font.fullName = Name(face, HB_OT_NAME_ID_FULL_NAME);
    // A name that begins with a dot is the system's own business.
    if (font.family.empty() || font.name.empty() || font.family.front() == '.') return;
    font.path = path;
    hb_font_t* const plain = hb_font_create(face);
    font.weight = std::clamp(static_cast<int>(std::lround(hb_style_get_value(plain, HB_STYLE_TAG_WEIGHT))), 1, 1000);
    font.italic = hb_style_get_value(plain, HB_STYLE_TAG_ITALIC) > 0.0f || hb_style_get_value(plain, HB_STYLE_TAG_SLANT_ANGLE) != 0.0f;
    hb_font_destroy(plain);
    hb_blob_t* const post = hb_face_reference_table(face, HB_TAG('p', 'o', 's', 't'));
    unsigned length = 0;
    const char* const bytes = hb_blob_get_data(post, &length);
    font.monospaced = length >= 16 && (bytes[12] | bytes[13] | bytes[14] | bytes[15]) != 0;
    hb_blob_destroy(post);

    unsigned axisCount = hb_ot_var_get_axis_count(face);
    std::vector<hb_ot_var_axis_info_t> axes(axisCount);
    hb_ot_var_get_axis_infos(face, 0, &axisCount, axes.data());
    const std::size_t before = out.size();
    for (unsigned i = 0; i < hb_ot_var_get_named_instance_count(face); ++i) {
        std::vector<float> place(axes.size());
        unsigned count = axisCount;
        hb_ot_var_named_instance_get_design_coords(face, i, &count, place.data());
        // Of another width or another optical size than the font's own it is not a weight of it.
        InstalledFont instance = font;
        bool weight = false, other = false;
        for (std::size_t a = 0; a < axes.size(); ++a) {
            if (axes[a].tag == HB_OT_TAG_VAR_AXIS_WEIGHT) instance.weight = static_cast<int>(std::lround(place[a])), weight = true;
            else if (axes[a].tag != HB_OT_TAG_VAR_AXIS_OPTICAL_SIZE) other = other || place[a] != axes[a].default_value;
        }
        if (!weight || other) continue;
        instance.style = Name(face, hb_ot_var_named_instance_get_subfamily_name_id(face, i));
        if (instance.style.empty()) continue;
        instance.fullName = instance.family + " " + instance.style;
        out.push_back(std::move(instance));
    }
    if (out.size() == before) out.push_back(std::move(font));
}

//@own: whether a file is an sfnt font's by its name
bool IsFont(const std::filesystem::path& path) {
    std::string extension = path.extension().string();
    for (char& c : extension) c = c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    return extension == ".ttf" || extension == ".otf" || extension == ".ttc" || extension == ".otc";
}

//@own: the font files in a folder and in those within it
std::vector<std::filesystem::path> FilesIn(const std::filesystem::path& folder) {
    std::vector<std::filesystem::path> files;
    std::error_code failed;
    for (auto at = std::filesystem::recursive_directory_iterator(folder, std::filesystem::directory_options::skip_permission_denied | std::filesystem::directory_options::follow_directory_symlink, failed);
         !failed && at != std::filesystem::recursive_directory_iterator(); at.increment(failed)) {
        std::error_code unread;
        if (IsFont(at->path()) && at->is_regular_file(unread)) files.push_back(at->path());
    }
    return files;
}

//@own: the faces of many files, read by a few threads
InstalledFonts FontsOf(const std::vector<std::filesystem::path>& files) {
    std::vector<InstalledFonts> read(files.size());
    std::atomic<std::size_t> next = 0;
    const auto work = [&] {
        for (std::size_t i = next++; i < files.size(); i = next++) read[i] = FontsIn(files[i]);
    };
    {
        std::vector<std::jthread> others;
        for (std::size_t i = 1; i < std::min<std::size_t>({4, files.size(), std::max(std::thread::hardware_concurrency(), 1u)}); ++i) others.emplace_back(work);
        work();
    }
    InstalledFonts fonts;
    for (InstalledFonts& one : read) std::ranges::move(one, std::back_inserter(fonts));
    return fonts;
}

//@own: by family, then by weight, the same face of two files once
void Order(InstalledFonts& fonts) {
    std::ranges::stable_sort(fonts, {}, [](const InstalledFont& f) { return std::tie(f.family, f.weight, f.italic, f.style); });
    const auto same = [](const InstalledFont& a, const InstalledFont& b) { return a.family == b.family && a.style == b.style && a.name == b.name; };
    fonts.erase(std::unique(fonts.begin(), fonts.end(), same), fonts.end());
}

struct Held {
    std::mutex mutex;
    std::shared_ptr<const InstalledFonts> fonts;   // null until they are asked for
    InstalledFonts own;                            // the program's, those registered before that too
    std::map<std::string, std::uint32_t, std::less<>> numbers;
    std::vector<std::string> names;
};
//@own: what the process knows of fonts
Held& Known() {
    static Held held;
    return held;
}

} // namespace

//@own: see the header
InstalledFonts FontsIn(const std::filesystem::path& file) {
    InstalledFonts fonts;
    const std::shared_ptr<const Platform::MappedFile> mapped = Platform::MappedFile::Open(file, nullptr);
    if (!mapped || mapped->Bytes().empty()) return fonts;
    const auto bytes = mapped->Bytes();
    hb_blob_t* const blob = hb_blob_create(reinterpret_cast<const char*>(bytes.data()), static_cast<unsigned>(bytes.size()), HB_MEMORY_MODE_READONLY, nullptr, nullptr);
    for (unsigned i = 0; i < hb_face_count(blob); ++i) {
        hb_face_t* const face = hb_face_create(blob, i);
        if (hb_face_get_glyph_count(face) > 0) Describe(face, file, fonts);
        hb_face_destroy(face);
    }
    hb_blob_destroy(blob);
    return fonts;
}

//@own: see the header
std::shared_ptr<const InstalledFonts> AllFonts() {
    Held& known = Known();
    const std::lock_guard<std::mutex> lock(known.mutex);
    if (known.fonts) return known.fonts;
    std::vector<std::filesystem::path> files;
    for (const std::filesystem::path& folder : Platform::FontFolders()) std::ranges::move(FilesIn(folder), std::back_inserter(files));
    InstalledFonts fonts = known.own;
    std::ranges::move(FontsOf(files), std::back_inserter(fonts));
    Order(fonts);
    return known.fonts = std::make_shared<const InstalledFonts>(std::move(fonts));
}

//@own: see the header
std::vector<std::string> FontFamilies() {
    std::vector<std::string> families;
    for (const InstalledFont& font : *AllFonts())
        if (families.empty() || families.back() != font.family) families.push_back(font.family);
    return families;
}

//@own: see the header
bool RegisterFonts(const std::filesystem::path& at) {
    std::error_code failed;
    InstalledFonts read = std::filesystem::is_directory(at, failed) ? FontsOf(FilesIn(at)) : FontsIn(at);
    if (read.empty()) return false;
    Held& known = Known();
    const std::lock_guard<std::mutex> lock(known.mutex);
    known.own.insert(known.own.end(), read.begin(), read.end());
    if (known.fonts) {
        // The program's come before the machine's of the same name.
        read.insert(read.end(), known.fonts->begin(), known.fonts->end());
        Order(read);
        known.fonts = std::make_shared<const InstalledFonts>(std::move(read));
    }
    return true;
}

// Of two as far from the weight, the heavier where a heavy one is asked for, else the lighter.
//@own: see the header
const InstalledFont* MatchFont(std::span<const InstalledFont> fonts, std::string_view name, FontWeight weight, bool italic) {
    const int asked = 100 * (static_cast<int>(weight) + 1);
    const auto nearest = [&](std::string_view family, int wanted) {
        const InstalledFont* best = nullptr;
        const auto cost = [&](const InstalledFont& font) {
            return std::tuple(font.italic != italic, std::abs(font.weight - wanted), wanted > 500 ? -font.weight : font.weight);
        };
        for (const InstalledFont& font : fonts)
            if (font.family == family && (best == nullptr || cost(font) < cost(*best))) best = &font;
        return best;
    };
    if (const InstalledFont* const found = nearest(name, asked)) return found;
    const auto named = std::ranges::find_if(fonts, [&](const InstalledFont& font) { return font.fullName == name || font.name == name; });
    if (named == fonts.end()) return nullptr;
    const bool heavier = weight != FontWeight::Regular && asked != named->weight, slanted = italic && !named->italic;
    if (!heavier && !slanted) return &*named;
    return nearest(named->family, heavier ? asked : named->weight);
}

//@own: see the header
CustomFont FontNamed(std::string_view name) {
    if (name.empty()) return CustomFont::None;
    Held& known = Known();
    const std::lock_guard<std::mutex> lock(known.mutex);
    if (const auto at = known.numbers.find(name); at != known.numbers.end()) return static_cast<CustomFont>(at->second);
    known.names.emplace_back(name);
    return static_cast<CustomFont>(known.numbers[std::string(name)] = static_cast<std::uint32_t>(known.names.size()));
}

//@own: see the header
std::string NameOf(CustomFont font) {
    Held& known = Known();
    const std::lock_guard<std::mutex> lock(known.mutex);
    const auto at = static_cast<std::size_t>(font);
    return at == 0 || at > known.names.size() ? std::string() : known.names[at - 1];
}

} // namespace Glassier::Text
