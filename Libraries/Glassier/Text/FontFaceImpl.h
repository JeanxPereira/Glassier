#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include <Glassier/Platform/MappedFile.h>
#include <Glassier/Text/FontFace.h>

#include <ft2build.h>
#include FT_FREETYPE_H
#include <hb.h>

namespace Glassier::Text {

struct FontFace::Impl {
    std::shared_ptr<const Platform::MappedFile> file; // one mapping for every face over it
    FT_Library library{};
    FT_Face ftFace{};                      // null when `parts` is not empty
    hb_blob_t* blob{};
    hb_face_t* hbFace{};
    hb_font_t* hbFont{};
    std::vector<AxisInfo> axes;
    int unitsPerEm{};
    int ascender{}, descender{}, lineGap{};
    std::span<const std::uint8_t> parts;   // the `hvgl` table, for a font whose outlines are in it: FreeType has none of them
    std::shared_ptr<FontCascade> cascade;  // null for a face that stands alone
};

} // namespace Glassier::Text
