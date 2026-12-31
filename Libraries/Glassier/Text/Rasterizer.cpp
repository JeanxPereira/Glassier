#include <Glassier/Text/Rasterizer.h>

#include "EmojiFont.h"
#include "FontFaceImpl.h"
#include "GlyphCoverage.h"
#include "GlyphPath.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>

#include FT_GLYPH_H
#include FT_OUTLINE_H
#include FT_STROKER_H

namespace Glassier::Text {

namespace {

//@own: FreeType 26.6 from pixels, round to nearest
FT_Pos ToPixels26Dot6(double pixels) { return static_cast<FT_Pos>(std::llround(pixels * 64.0)); }

// Glyphs past this many pixels are filled as paths: no growth, no autohint.
constexpr int LargestBitmap = 1024;

// How many places a glyph has within a pixel, across and up, at a size in pixels.
//@re D CoreGraphics CGFontGetQuantizationLevelWithStyle
std::array<int, 2> QuantizationLevel(double pixelSize) {
    if (pixelSize == std::floor(pixelSize) && pixelSize >= 6.0 && pixelSize <= 24.0) {
        if (pixelSize <= 8.0) return {5, 2};
        return {pixelSize <= 11.0 ? 4 : pixelSize <= 16.0 ? 3 : 2, 1};
    }
    const auto level = [&](double step) { return static_cast<int>(std::clamp(std::ceil(1.0 / (pixelSize * step)), 1.0, 5.0)); };
    return {level(0.03), level(0.12)};
}

// Source over by the coverage, linear in the values the image holds.
//@re D CoreGraphics RGBAf_mark_constmask
void BlendMask(Image& image, const std::uint8_t* mask, int width, int height, int stride, int left, int top, const Color& color) {
    for (int row = 0; row < height; ++row) {
        const int y = top + row;
        if (y < 0 || y >= image.height) continue;
        for (int column = 0; column < width; ++column) {
            const int x = left + column;
            if (x < 0 || x >= image.width) continue;
            const float coverage = static_cast<float>(mask[row * stride + column]) / 255.0f;
            if (coverage == 0.0f) continue;
            const float alpha = coverage * color.a;
            float* pixel = image.Pixel(x, y);
            const float inverse = 1.0f - alpha;
            pixel[0] = color.r * alpha + pixel[0] * inverse;
            pixel[1] = color.g * alpha + pixel[1] * inverse;
            pixel[2] = color.b * alpha + pixel[2] * inverse;
            pixel[3] = alpha + pixel[3] * inverse;
        }
    }
}

} // namespace

// Each glyph at a place of its own within the pixel, grown by its colour's dilation and autohinted, then covered exactly; a stroked line is
// FreeType's.
//@re D CoreGraphics CGGlyphBuilderLockBitmaps
LineImage RasterizeLine(FontFace& face, const ShapedLine& line, const RasterOptions& options) {
    FontFace::Impl& impl = face.Handle();
    const double pixelSize = options.pointSize * options.scale;
    const double perUnit = pixelSize / impl.unitsPerEm;

    FT_Stroker stroker = nullptr;
    if (options.stroke > 0.0 && FT_Stroker_New(impl.ftFace->glyph->library, &stroker) == 0)
        FT_Stroker_Set(stroker, ToPixels26Dot6(options.stroke * options.scale * 0.5), FT_STROKER_LINECAP_ROUND, FT_STROKER_LINEJOIN_ROUND, 0);
    const int Pad = 2 + static_cast<int>(std::ceil(std::max(options.stroke, 0.0) * options.scale * 0.5));
    double above = face.ScaledAscender(options.pointSize), below = -face.ScaledDescender(options.pointSize);
    for (const ShapedGlyph& glyph : line.glyphs)
        if (glyph.face) above = std::max(above, glyph.face->ScaledAscender(options.pointSize)), below = std::max(below, -glyph.face->ScaledDescender(options.pointSize));
    const int ascent = static_cast<int>(std::ceil(above * options.scale)), descent = static_cast<int>(std::ceil(below * options.scale));
    LineImage result;
    result.origin = {Pad + options.subpixelOrigin.x, Pad + ascent + options.subpixelOrigin.y};
    const int width = static_cast<int>(std::ceil(options.subpixelOrigin.x + line.TotalAdvance() * perUnit)) + 2 * Pad + 1;
    const int height = ascent + descent + 2 * Pad + 1 + static_cast<int>(std::ceil(options.subpixelOrigin.y));
    result.image = Image::Make(width, height);

    const double dilation = FontDilation(options.color, pixelSize);
    const std::array<int, 2> levels = QuantizationLevel(pixelSize);
    std::optional<AutohintTransform> autohint, other;
    const FontFace* hinted = nullptr;   // the one `other` is of
    // The size in pixels in 26.6; head.flags bit 3 (integer ppem) is clear in the system font, so FreeType does not round it.
    if (stroker != nullptr) FT_Set_Char_Size(impl.ftFace, 0, ToPixels26Dot6(pixelSize), 72, 72);
    else autohint = MakeAutohintTransform(face, pixelSize, dilation);

    double pen = 0.0;
    for (const ShapedGlyph& glyph : line.glyphs) {
        const double x = result.origin.x + (pen + glyph.xOffset) * perUnit;
        const double y = result.origin.y - glyph.yOffset * perUnit;
        pen += glyph.advance;
        if (glyph.emoji) {
            if (const std::shared_ptr<const EmojiFont> emoji = EmojiFont::Current(); emoji && options.color.a > 0.0f) emoji->Draw(result.image, glyph.glyphId, options.pointSize, options.scale, x, y);
            continue;
        }
        FontFace& of = glyph.face ? *glyph.face : face;
        if (stroker != nullptr) {
            const FT_Face stroked = of.Handle().ftFace;
            // A font of parts has no outline of FreeType's to stroke (seam HierarchicalStroke).
            if (stroked == nullptr) continue;
            if (glyph.face) FT_Set_Char_Size(stroked, 0, ToPixels26Dot6(pixelSize), 72, 72);
            if (FT_Load_Glyph(stroked, glyph.glyphId, FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP) != 0) continue;
            FT_GlyphSlot slot = stroked->glyph;
            if (slot->format != FT_GLYPH_FORMAT_OUTLINE) continue;
            // FreeType's y axis points up: the image's y grows downward.
            FT_Outline_Translate(&slot->outline, ToPixels26Dot6(x), -ToPixels26Dot6(y));
            FT_Glyph outline = nullptr;
            if (FT_Get_Glyph(slot, &outline) != 0) continue;
            if (FT_Glyph_Stroke(&outline, stroker, 1) == 0 && FT_Glyph_To_Bitmap(&outline, FT_RENDER_MODE_NORMAL, nullptr, 1) == 0) {
                const FT_BitmapGlyph drawn = reinterpret_cast<FT_BitmapGlyph>(outline);
                BlendMask(result.image, drawn->bitmap.buffer, static_cast<int>(drawn->bitmap.width), static_cast<int>(drawn->bitmap.rows), drawn->bitmap.pitch, drawn->left, -drawn->top, options.color);
            }
            FT_Done_Glyph(outline);
            continue;
        }
        // The whole pixel and the place within it, y counted up as CoreGraphics' device space has it.
        const double left = x + 0.001, up = -y + 0.001;
        const double column = std::floor(left), row = std::floor(up);
        const int fx = static_cast<int>((left - column) * levels[0]), fy = static_cast<int>((up - row) * levels[1]);
        const GlyphPath outline = LoadGlyphPath(of, glyph.glyphId, pixelSize, {static_cast<double>(fx) / levels[0], static_cast<double>(fy) / levels[1]});
        GlyphPath drawn = DilateGlyphPath(OrientGlyphPath(outline), dilation, dilation);
        if (glyph.face && hinted != &of) other = MakeAutohintTransform(of, pixelSize, dilation), hinted = &of;
        if (const std::optional<AutohintTransform>& moves = glyph.face ? other : autohint; moves && fy == 0) AutohintGlyphPath(drawn, *moves);
        GlyphCoverage mask = CoverGlyphPath(drawn);
        if (std::max(mask.width, mask.height) > LargestBitmap) mask = CoverGlyphPath(outline);
        BlendMask(result.image, mask.bytes.data(), mask.width, mask.height, mask.width, static_cast<int>(column) + mask.left, -static_cast<int>(row) - mask.top, options.color);
    }
    if (stroker != nullptr) FT_Stroker_Done(stroker);
    return result;
}

} // namespace Glassier::Text
