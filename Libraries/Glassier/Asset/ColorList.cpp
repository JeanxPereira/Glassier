#include <Glassier/Asset/ColorList.h>
#include <Glassier/Asset/PropertyList.h>

#include <charconv>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <span>

namespace Glassier::Asset {

namespace {

//@own: the object a UID names in the archive's $objects, or null
const Value* Object(const Value& objects, const Value* uid) {
    if (uid == nullptr || uid->kind != Value::Kind::Uid || uid->integer < 0 || static_cast<std::size_t>(uid->integer) >= objects.items.size()) return nullptr;
    return &objects.items[static_cast<std::size_t>(uid->integer)];
}

//@own: the numbers of an NSColor component string ("0.5 0.25 1 1", NUL-terminated or not)
std::vector<float> Numbers(const std::string& text) {
    std::vector<float> out;
    const char* at = text.data();
    const char* const end = text.data() + text.size();
    while (at < end) {
        while (at < end && (*at == ' ' || *at == '\0')) ++at;
        if (at >= end) break;
        float value = 0.0f;
        const auto [next, ec] = std::from_chars(at, end, value);
        if (ec != std::errc()) break;
        out.push_back(value), at = next;
    }
    return out;
}

//@own: an archived array's members (NS.objects)
std::vector<const Value*> Members(const Value& objects, const Value* array) {
    std::vector<const Value*> out;
    const Value* const list = array != nullptr ? array->Find("NS.objects") : nullptr;
    if (list == nullptr || list->kind != Value::Kind::Array) return out;
    for (const Value& uid : list->items) out.push_back(Object(objects, &uid));
    return out;
}

} // namespace

// The colours decoded by their NSColorSpace: 1 (RGB) from NSComponents when an NSCustomColorSpace goes with them (the lists'
// embedded ICC profile is sRGB IEC61966-2.1), else from NSRGB; 3 (white) from NSWhite; 6 (catalog) by name only.
//@own: NSKeyedArchiver's layout of NSColorList as its files hold it; NSColor's own initWithCoder: is not read
std::optional<ColorList> ReadColorList(const std::filesystem::path& clr, std::string* error) {
    const std::filesystem::path file = clr / clr.filename();
    std::ifstream in(file, std::ios::binary);
    const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const auto fail = [&](std::string why) -> std::optional<ColorList> {
        if (error != nullptr) *error = file.string() + ": " + why;
        return std::nullopt;
    };
    if (bytes.empty()) return fail("cannot be read");
    Value archive;
    if (!ReadPropertyList(std::span<const std::uint8_t>(bytes), &archive, error)) return std::nullopt;
    const Value* const objects = archive.Find("$objects");
    const Value* const top = archive.Find("$top");
    if (objects == nullptr || top == nullptr) return fail("not a keyed archive");
    const std::vector<const Value*> keys = Members(*objects, Object(*objects, top->Find("NSKeys")));
    const std::vector<const Value*> colors = Members(*objects, Object(*objects, top->Find("NSColors")));
    if (keys.size() != colors.size()) return fail("names and colours differ in count");
    ColorList list;
    list.name = clr.stem().string();
    for (std::size_t i = 0; i < keys.size(); ++i) {
        NamedColor named;
        if (keys[i] != nullptr && keys[i]->kind == Value::Kind::String) named.name = keys[i]->text;
        const Value* const c = colors[i];
        const Value* const space = c != nullptr ? c->Find("NSColorSpace") : nullptr;
        const std::int64_t model = space != nullptr && space->kind == Value::Kind::Integer ? space->integer : -1;
        const auto data = [&](const char* key) -> std::vector<float> {
            const Value* const v = c->Find(key);
            return v != nullptr && v->kind == Value::Kind::Data ? Numbers(v->text) : std::vector<float>{};
        };
        if (model == 1 || model == 2) {
            std::vector<float> rgb = c->Find("NSCustomColorSpace") != nullptr ? data("NSComponents") : std::vector<float>{};
            if (rgb.size() < 3) rgb = data("NSRGB");
            if (rgb.size() >= 3) named.color = Color{rgb[0], rgb[1], rgb[2], rgb.size() > 3 ? rgb[3] : 1.0f};
        } else if (model == 3 || model == 4) {
            const std::vector<float> white = data("NSWhite");
            if (!white.empty()) named.color = Color{white[0], white[0], white[0], white.size() > 1 ? white[1] : 1.0f};
        } else if (model == 6) {
            const auto text = [&](const char* key) {
                const Value* const v = Object(*objects, c->Find(key));
                return v != nullptr && v->kind == Value::Kind::String ? v->text : std::string();
            };
            named.catalog = text("NSCatalogName"), named.catalogColor = text("NSColorName");
        }
        list.colors.push_back(std::move(named));
    }
    return list;
}

} // namespace Glassier::Asset
