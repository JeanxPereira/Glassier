#include <Glassier/Text/FontFace.h>

#include "FontFaceImpl.h"

#include <cmath>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

#include FT_MULTIPLE_MASTERS_H
#include FT_TRUETYPE_TABLES_H
#include <hb-ot.h>

namespace Glassier::Text {

namespace {

//@own: FreeType 16.16 fixed point from a double, round to nearest
FT_Fixed ToFixed(double value) { return static_cast<FT_Fixed>(std::llround(value * 65536.0)); }

//@own: the 16.16 fixed point back to a double
double FromFixed(FT_Fixed value) { return static_cast<double>(value) / 65536.0; }

// Every component of a window holds a face of its own (its variation is its own), all over the same file, of which only the pages that
// are read come into memory: a font of Chinese is 61 MB.
//@own: a font file, shared by the faces alive over it, opened again once none is or the file has changed
std::shared_ptr<const Platform::MappedFile> SharedFile(const std::filesystem::path& path) {
    struct Entry {
        std::filesystem::file_time_type written;
        std::weak_ptr<const Platform::MappedFile> file;
    };
    static std::mutex mutex;
    static std::map<std::filesystem::path, Entry> files;
    std::error_code failed;
    const std::filesystem::file_time_type written = std::filesystem::last_write_time(path, failed);
    if (failed) return nullptr;
    std::lock_guard<std::mutex> lock(mutex);
    Entry& entry = files[path];
    if (auto held = entry.file.lock(); held && entry.written == written) return held;
    const std::shared_ptr<const Platform::MappedFile> read = Platform::MappedFile::Open(path, nullptr);
    if (!read || read->Bytes().empty()) return nullptr;
    entry = {written, read};
    return read;
}

//@own: whether FreeType has the face and varies it
bool Varies(FT_Face face) { return face != nullptr && FT_HAS_MULTIPLE_MASTERS(face); }

//@own: reads the fvar axes through FreeType, and through HarfBuzz for a font FreeType does not vary
std::vector<AxisInfo> ReadAxes(FT_Library library, FT_Face face, hb_face_t* shaped) {
    std::vector<AxisInfo> axes;
    FT_MM_Var* variations = nullptr;
    if (!Varies(face) || FT_Get_MM_Var(face, &variations) != 0) {
        std::vector<hb_ot_var_axis_info_t> infos(hb_ot_var_get_axis_count(shaped));
        unsigned count = static_cast<unsigned>(infos.size());
        hb_ot_var_get_axis_infos(shaped, 0, &count, infos.data());
        for (const hb_ot_var_axis_info_t& info : infos) axes.push_back({info.tag, info.min_value, info.default_value, info.max_value});
        return axes;
    }
    for (FT_UInt i = 0; i < variations->num_axis; ++i) {
        const FT_Var_Axis& axis = variations->axis[i];
        axes.push_back({static_cast<std::uint32_t>(axis.tag), FromFixed(axis.minimum),
                        FromFixed(axis.def), FromFixed(axis.maximum)});
    }
    FT_Done_MM_Var(library, variations);
    return axes;
}

} // namespace

//@own: the face is built only through Load
FontFace::FontFace() : impl_(std::make_unique<Impl>()) {}

//@own: releases the FreeType and HarfBuzz handles
FontFace::~FontFace() {
    if (impl_ == nullptr) return;
    if (impl_->hbFont != nullptr) hb_font_destroy(impl_->hbFont);
    if (impl_->hbFace != nullptr) hb_face_destroy(impl_->hbFace);
    if (impl_->blob != nullptr) hb_blob_destroy(impl_->blob);
    if (impl_->ftFace != nullptr) FT_Done_Face(impl_->ftFace);
    if (impl_->library != nullptr) FT_Done_FreeType(impl_->library);
}

//@own: a file's first face
std::unique_ptr<FontFace> FontFace::Load(const std::filesystem::path& path) { return Open(path, nullptr); }

//@own: a collection's face by its PostScript name, as CTFontCreateWithNameAndOptions names one
std::unique_ptr<FontFace> FontFace::Load(const std::filesystem::path& path, std::string_view postScriptName) { return Open(path, &postScriptName); }

namespace {

//@own: one of the font's names, in no language in particular
std::string NameOf(hb_face_t* face, hb_ot_name_id_t id) {
    char text[128];
    unsigned length = sizeof(text);
    hb_ot_name_get_utf8(face, id, HB_LANGUAGE_INVALID, &length, text);
    return {text, length};
}

// The place among a face's named instances of the one with a PostScript name of its own (fvar's postScriptNameID).
//@own: CoreText finds a variable font by any of its instances' names
std::optional<unsigned> NamedInstance(hb_face_t* face, std::string_view name) {
    for (unsigned i = 0; i < hb_ot_var_get_named_instance_count(face); ++i) {
        if (NameOf(face, hb_ot_var_named_instance_get_postscript_name_id(face, i)) == name) return i;
    }
    return std::nullopt;
}

} // namespace

//@own: loads a font file into FreeType and HarfBuzz, no Apple counterpart
std::unique_ptr<FontFace> FontFace::Open(const std::filesystem::path& path, const std::string_view* postScriptName) {
    std::unique_ptr<FontFace> face(new FontFace());
    Impl& impl = *face->impl_;
    impl.file = SharedFile(path);
    if (!impl.file) return nullptr;
    const std::span<const std::uint8_t> bytes = impl.file->Bytes();
    impl.blob = hb_blob_create(reinterpret_cast<const char*>(bytes.data()), static_cast<unsigned>(bytes.size()), HB_MEMORY_MODE_READONLY, nullptr, nullptr);
    const unsigned faces = hb_face_count(impl.blob);
    std::optional<unsigned> instance;
    unsigned index = 0;
    for (; postScriptName != nullptr && index < faces; ++index) {
        hb_face_t* const candidate = hb_face_create(impl.blob, index);
        const bool whole = NameOf(candidate, HB_OT_NAME_ID_POSTSCRIPT_NAME) == *postScriptName;
        if (!whole) instance = NamedInstance(candidate, *postScriptName);
        hb_face_destroy(candidate);
        if (whole || instance) break;
    }
    if (index >= faces) return nullptr;
    impl.hbFace = hb_face_create(impl.blob, index);
    hb_blob_t* const parts = hb_face_reference_table(impl.hbFace, HB_TAG('h', 'v', 'g', 'l'));
    unsigned length = 0;
    // A part of the file's own mapping, which the face keeps.
    if (const char* const data = hb_blob_get_data(parts, &length); length != 0) impl.parts = {reinterpret_cast<const std::uint8_t*>(data), length};
    hb_blob_destroy(parts);
    // FreeType refuses a font whose outlines are in `hvgl` alone.
    if (impl.parts.empty() && (FT_Init_FreeType(&impl.library) != 0 || FT_New_Memory_Face(impl.library, bytes.data(), static_cast<FT_Long>(bytes.size()), static_cast<FT_Long>(index), &impl.ftFace) != 0)) {
        impl.ftFace = nullptr;
        return nullptr;
    }
    impl.hbFont = hb_font_create(impl.hbFace);
    impl.unitsPerEm = static_cast<int>(hb_face_get_upem(impl.hbFace));
    // Font units: HarfBuzz scale equal to units per em, so every position is a font-unit integer.
    hb_font_set_scale(impl.hbFont, impl.unitsPerEm, impl.unitsPerEm);
    hb_position_t value = 0;
    hb_ot_metrics_get_position(impl.hbFont, HB_OT_METRICS_TAG_HORIZONTAL_ASCENDER, &value);
    impl.ascender = value;
    hb_ot_metrics_get_position(impl.hbFont, HB_OT_METRICS_TAG_HORIZONTAL_DESCENDER, &value);
    impl.descender = value;
    hb_ot_metrics_get_position(impl.hbFont, HB_OT_METRICS_TAG_HORIZONTAL_LINE_GAP, &value);
    impl.lineGap = value;
    impl.axes = ReadAxes(impl.library, impl.ftFace, impl.hbFace);
    if (instance) {
        const std::vector<double> place = face->NamedInstanceCoordinates()[*instance];
        std::vector<AxisValue> axes;
        for (std::size_t i = 0; i < impl.axes.size(); ++i) axes.push_back({impl.axes[i].tag, place[i]});
        if (!face->SetVariation(axes)) return nullptr;
    }
    return face;
}

//@own: sets the same design coordinates on FreeType and HarfBuzz
bool FontFace::SetVariation(std::span<const AxisValue> axes) {
    Impl& impl = *impl_;
    std::vector<FT_Fixed> coordinates;
    for (const AxisInfo& axis : impl.axes) coordinates.push_back(ToFixed(axis.defaultValue));
    for (const AxisValue& value : axes) {
        bool found = false;
        for (std::size_t i = 0; i < impl.axes.size(); ++i) {
            if (impl.axes[i].tag == value.tag) {
                coordinates[i] = ToFixed(value.value);
                found = true;
            }
        }
        if (!found) return false;
    }
    if (impl.axes.empty()) return true;
    if (Varies(impl.ftFace) && FT_Set_Var_Design_Coordinates(impl.ftFace, static_cast<FT_UInt>(coordinates.size()),
                                      coordinates.data()) != 0) {
        return false;
    }
    std::vector<hb_variation_t> variations;
    for (const AxisValue& value : axes) {
        variations.push_back({value.tag, static_cast<float>(value.value)});
    }
    hb_font_set_variations(impl.hbFont, variations.data(),
                           static_cast<unsigned>(variations.size()));
    return true;
}

//@own: the fvar axes read at load
const std::vector<AxisInfo>& FontFace::Axes() const { return impl_->axes; }

//@own: an axis's place, as FreeType holds it, or HarfBuzz for a font FreeType does not vary
double FontFace::Coordinate(std::uint32_t tag) const {
    if (!impl_->axes.empty() && !Varies(impl_->ftFace)) {
        unsigned count = 0;
        const float* const places = hb_font_get_var_coords_design(impl_->hbFont, &count);
        for (std::size_t i = 0; i < impl_->axes.size(); ++i)
            if (impl_->axes[i].tag == tag) return i < count ? places[i] : impl_->axes[i].defaultValue;
        return 0.0;
    }
    std::vector<FT_Fixed> coordinates(impl_->axes.size());
    if (coordinates.empty() || FT_Get_Var_Design_Coordinates(impl_->ftFace, static_cast<FT_UInt>(coordinates.size()), coordinates.data()) != 0) return 0.0;
    for (std::size_t i = 0; i < impl_->axes.size(); ++i)
        if (impl_->axes[i].tag == tag) return FromFixed(coordinates[i]);
    return 0.0;
}

//@own: named instance coordinates through FreeType's MM variation record, or HarfBuzz's for a font FreeType does not vary
std::vector<std::vector<double>> FontFace::NamedInstanceCoordinates() const {
    std::vector<std::vector<double>> result;
    if (!Varies(impl_->ftFace)) {
        for (unsigned i = 0; i < hb_ot_var_get_named_instance_count(impl_->hbFace); ++i) {
            std::vector<float> places(impl_->axes.size());
            unsigned count = static_cast<unsigned>(places.size());
            hb_ot_var_named_instance_get_design_coords(impl_->hbFace, i, &count, places.data());
            result.emplace_back(places.begin(), places.end());
        }
        return result;
    }
    FT_MM_Var* variations = nullptr;
    if (FT_Get_MM_Var(impl_->ftFace, &variations) != 0) return result;
    for (FT_UInt i = 0; i < variations->num_namedstyles; ++i) {
        std::vector<double> coordinates;
        for (FT_UInt axis = 0; axis < variations->num_axis; ++axis) {
            coordinates.push_back(FromFixed(variations->namedstyle[i].coords[axis]));
        }
        result.push_back(std::move(coordinates));
    }
    FT_Done_MM_Var(impl_->library, variations);
    return result;
}

//@own: units per em from head
int FontFace::UnitsPerEm() const { return impl_->unitsPerEm; }

//@own: hhea ascender in font units
int FontFace::Ascender() const { return impl_->ascender; }

//@own: hhea descender in font units
int FontFace::Descender() const { return impl_->descender; }

//@own: hhea line gap in font units
int FontFace::LineGap() const { return impl_->lineGap; }

//@re D CoreText TFont::GetStrikethroughPositionAndThickness
FontFace::LineRules FontFace::Rules() const {
    const auto metric = [&](hb_ot_metrics_tag_t tag) {
        hb_position_t value = 0;
        return hb_ot_metrics_get_position(impl_->hbFont, tag, &value) ? static_cast<double>(value) : 0.0;
    };
    const double high = metric(HB_OT_METRICS_TAG_X_HEIGHT);
    return {-metric(HB_OT_METRICS_TAG_UNDERLINE_OFFSET), high > 0.0 ? high * -0.5 : -metric(HB_OT_METRICS_TAG_STRIKEOUT_OFFSET), metric(HB_OT_METRICS_TAG_UNDERLINE_SIZE)};
}

//@own: font units scaled to a point size without rounding
double FontFace::ScaledAscender(double pointSize) const {
    return impl_->ascender * pointSize / impl_->unitsPerEm;
}

//@own: font units scaled to a point size without rounding
double FontFace::ScaledDescender(double pointSize) const {
    return impl_->descender * pointSize / impl_->unitsPerEm;
}

//@own: font units scaled to a point size without rounding
double FontFace::ScaledLineGap(double pointSize) const {
    return impl_->lineGap * pointSize / impl_->unitsPerEm;
}

//@own: HarfBuzz's own reading of the font's cmap
bool FontFace::Covers(std::string_view utf8) const {
    hb_buffer_t* const buffer = hb_buffer_create();
    hb_buffer_add_utf8(buffer, utf8.data(), static_cast<int>(utf8.size()), 0, static_cast<int>(utf8.size()));
    unsigned count = 0;
    const hb_glyph_info_t* const info = hb_buffer_get_glyph_infos(buffer, &count);
    bool all = true;
    for (unsigned i = 0; i < count && all; ++i) {
        hb_codepoint_t glyph = 0;
        all = hb_font_get_nominal_glyph(impl_->hbFont, info[i].codepoint, &glyph) != 0;
    }
    hb_buffer_destroy(buffer);
    return all;
}

//@own: what the shaper asks for what this face does not have
void FontFace::SetCascade(std::shared_ptr<FontCascade> cascade) { impl_->cascade = std::move(cascade); }

//@own: the fonts given
std::shared_ptr<FontCascade> FontFace::Cascade() const { return impl_->cascade; }

//@own: a copy of HarfBuzz's view of the table
std::vector<std::uint8_t> FontFace::CopyTable(std::uint32_t tag) const {
    hb_blob_t* const table = hb_face_reference_table(impl_->hbFace, tag);
    unsigned length = 0;
    const auto* const data = reinterpret_cast<const std::uint8_t*>(hb_blob_get_data(table, &length));
    std::vector<std::uint8_t> bytes(data, data + length);
    hb_blob_destroy(table);
    return bytes;
}

//@own: opaque handles for the shaper and the rasterizer
FontFace::Impl& FontFace::Handle() const { return *impl_; }

} // namespace Glassier::Text
