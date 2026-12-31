#include <Glassier/Window/FrameKit.h>

#include <Glassier/Runtime/Parallel.h>

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <vector>

namespace Glassier::Window {

namespace {

//@own: one tile drawn into `out`, its piece stretched with nearest-pixel sampling; a row whose source row is the one above's is a copy of that row, and a piece as wide as its tile gives its rows whole (a monitor-sized body or layer is mostly rows that repeat)
void DrawTile(Image& out, const Image& piece, const KitTile& tile) {
    if (tile.width <= 0 || tile.height <= 0) return;
    const std::size_t rowBytes = static_cast<std::size_t>(tile.width) * 4 * sizeof(float);
    std::vector<int> columns;
    if (piece.width != tile.width) {
        columns.resize(static_cast<std::size_t>(tile.width));
        for (int x = 0; x < tile.width; ++x) columns[static_cast<std::size_t>(x)] = x * piece.width / tile.width;
    }
    // The rows in bands on the pool's threads (a monitor-sized tile is 30 MB of floats); a band's first row is made from the
    // piece, so every row has the same pixels whatever the bands.
    const std::size_t pixels = static_cast<std::size_t>(tile.width) * static_cast<std::size_t>(tile.height);
    const int bands = static_cast<int>(std::clamp<std::size_t>(pixels / 65536, 1, static_cast<std::size_t>(std::min(tile.height, ParallelWidth()))));
    const int rows = (tile.height + bands - 1) / bands;
    ParallelBands(bands, [&](int band) {
        int last = -1;
        for (int y = band * rows; y < std::min(tile.height, (band + 1) * rows); ++y) {
            const int sy = y * piece.height / tile.height;
            float* row = out.Pixel(tile.x, tile.y + y);
            if (sy == last) {
                std::memcpy(row, out.Pixel(tile.x, tile.y + y - 1), rowBytes);
            } else if (columns.empty()) {
                std::memcpy(row, piece.Pixel(0, sy), rowBytes);
            } else {
                for (int x = 0; x < tile.width; ++x)
                    std::memcpy(row + 4 * static_cast<std::size_t>(x), piece.Pixel(columns[static_cast<std::size_t>(x)], sy), 4 * sizeof(float));
            }
            last = sy;
        }
    });
}

//@own: a copy of a rectangle of an image
Image Crop(const Image& source, int x, int y, int width, int height) {
    Image out = Image::Make(width, height);
    for (int row = 0; row < height; ++row) {
        std::memcpy(out.Pixel(0, row), source.Pixel(x, y + row), static_cast<std::size_t>(width) * 4 * sizeof(float));
    }
    return out;
}

//@own: whether two pixels hold the same four floats
bool SamePixel(const float* a, const float* b) {
    return std::memcmp(a, b, 4 * sizeof(float)) == 0;
}

//@own: whether a pixel is fully transparent
bool ClearPixel(const float* p) {
    return p[0] == 0.0f && p[1] == 0.0f && p[2] == 0.0f && p[3] == 0.0f;
}

//@own: a refusal naming the piece and the first pixel that is not what the stretch assumes
bool NotConstant(std::string* error, const char* piece, int x, int y) {
    if (error != nullptr) {
        char text[160];
        std::snprintf(text, sizeof(text), "NOT VERIFIED: the %s of the frame is not constant along its stretch axis (first difference at %d, %d)", piece, x, y);
        *error = text;
    }
    return false;
}

//@own: whether column `x` of a rectangle equals column `other` on every row of [y0, y1)
bool SameColumn(const Image& image, int x, int other, int y0, int y1) {
    for (int y = y0; y < y1; ++y) {
        if (!SamePixel(image.Pixel(x, y), image.Pixel(other, y))) return false;
    }
    return true;
}

//@own: whether row `y` equals row `other` on every column of [x0, x1)
bool SameRow(const Image& image, int y, int other, int x0, int x1) {
    for (int x = x0; x < x1; ++x) {
        if (!SamePixel(image.Pixel(x, y), image.Pixel(x, other))) return false;
    }
    return true;
}

//@own: `out` made width x height and transparent, as Image::Make makes it, in the storage it holds (Image::Reshape), the rows cleared in bands on the pool's threads (a monitor-sized image is 33 MB of floats)
void Cleared(Image& out, int width, int height) {
    // Reshape's values past the ones the storage held are made zero (std::vector::resize), all of them when it takes new storage:
    // only the values held before are cleared here.
    const std::size_t size = 4 * static_cast<std::size_t>(std::max(width, 0)) * static_cast<std::size_t>(std::max(height, 0));
    const std::size_t held = out.rgba.capacity() >= size ? std::min(out.rgba.size(), size) : 0;
    out.Reshape(width, height);
    if (held == 0) return;
    const std::size_t chunks = std::clamp<std::size_t>(held / 262144, 1, static_cast<std::size_t>(ParallelWidth()));
    const std::size_t each = (held + chunks - 1) / chunks;
    ParallelBands(static_cast<int>(chunks), [&](int band) {
        const std::size_t from = static_cast<std::size_t>(band) * each, to = std::min(held, from + each);
        if (to > from) std::fill_n(out.rgba.data() + from, to - from, 0.0f);
    });
}

} // namespace

//@own: the nine pieces of a layer, each stretched region compared pixel by pixel with the piece that stands for it
bool MakeNinePatch(const Image& reference, int capLeft, int capTop, int capRight, int capBottom, NinePatch* out, std::string* error) {
    const int w = reference.width, h = reference.height;
    if (capLeft < 0 || capTop < 0 || capRight < 0 || capBottom < 0 || w < capLeft + capRight + 1 || h < capTop + capBottom + 1) {
        if (error != nullptr) *error = "NOT VERIFIED: the reference layer is smaller than its corners together";
        return false;
    }
    const int sx0 = capLeft, sx1 = w - capRight; // the stretched columns [sx0, sx1)
    const int sy0 = capTop, sy1 = h - capBottom;
    // Top and bottom edges: every column of the stretched range equals the first, on the rows of the edge.
    for (int x = sx0 + 1; x < sx1; ++x) {
        if (!SameColumn(reference, x, sx0, 0, capTop)) return NotConstant(error, "top edge", x, 0);
        if (!SameColumn(reference, x, sx0, sy1, h)) return NotConstant(error, "bottom edge", x, sy1);
    }
    for (int y = sy0 + 1; y < sy1; ++y) {
        if (!SameRow(reference, y, sy0, 0, capLeft)) return NotConstant(error, "left edge", 0, y);
        if (!SameRow(reference, y, sy0, sx1, w)) return NotConstant(error, "right edge", sx1, y);
    }
    // The centre: every pixel equals the first.
    for (int y = sy0; y < sy1; ++y) {
        for (int x = sx0; x < sx1; ++x) {
            if (!SamePixel(reference.Pixel(x, y), reference.Pixel(sx0, sy0))) return NotConstant(error, "centre", x, y);
        }
    }
    out->capLeft = capLeft;
    out->capTop = capTop;
    out->capRight = capRight;
    out->capBottom = capBottom;
    out->pieces[0] = Crop(reference, 0, 0, capLeft, capTop);
    out->pieces[1] = Crop(reference, sx1, 0, capRight, capTop);
    out->pieces[2] = Crop(reference, 0, sy1, capLeft, capBottom);
    out->pieces[3] = Crop(reference, sx1, sy1, capRight, capBottom);
    out->pieces[4] = Crop(reference, sx0, 0, 1, capTop);
    out->pieces[5] = Crop(reference, sx0, sy1, 1, capBottom);
    out->pieces[6] = Crop(reference, 0, sy0, capLeft, 1);
    out->pieces[7] = Crop(reference, sx1, sy0, capRight, 1);
    out->pieces[8] = Crop(reference, sx0, sy0, 1, 1);
    // A piece with no area, or only transparent pixels, is not shown.
    for (Image& piece : out->pieces) {
        if (piece.width == 0 || piece.height == 0) {
            piece = Image{};
            continue;
        }
        bool clear = true;
        for (std::size_t i = 0; i < piece.rgba.size() && clear; i += 4) clear = ClearPixel(piece.rgba.data() + i);
        if (clear) piece = Image{};
    }
    return true;
}

//@own: the smallest corner sizes of the shadow layer that leave each stretched region constant, found from the reference itself
bool MakeShadowPatch(const Image& referenceShadow, NinePatch* out, std::string* error) {
    const int w = referenceShadow.width, h = referenceShadow.height;
    if (w < 8 || h < 8) {
        if (error != nullptr) *error = "NOT VERIFIED: the reference shadow is too small";
        return false;
    }
    const int midX = w / 2, midY = h / 2;
    // From the left: the first column from which every column up to the middle equals the middle one.
    int left = midX;
    while (left > 0 && SameColumn(referenceShadow, left - 1, midX, 0, h)) --left;
    int right = midX; // the last column of the constant range
    while (right < w - 1 && SameColumn(referenceShadow, right + 1, midX, 0, h)) ++right;
    int top = midY;
    while (top > 0 && SameRow(referenceShadow, top - 1, midY, 0, w)) --top;
    int bottom = midY;
    while (bottom < h - 1 && SameRow(referenceShadow, bottom + 1, midY, 0, w)) ++bottom;
    return MakeNinePatch(referenceShadow, left, top, w - 1 - right, h - 1 - bottom, out, error);
}

//@own: the tiles of a layer, the corners at their own size and the edges and centre stretched between them
std::vector<KitTile> LayoutNinePatch(const NinePatch& patch, int width, int height) {
    const int a = patch.capLeft, b = patch.capRight, c = patch.capTop, d = patch.capBottom;
    if (width < a + b || height < c + d) return {};
    const int sw = width - a - b, sh = height - c - d;
    std::vector<KitTile> tiles;
    const auto add = [&](int piece, int x, int y, int w, int h) {
        if (patch.pieces[static_cast<std::size_t>(piece)].width == 0 || w <= 0 || h <= 0) return;
        tiles.push_back({piece, x, y, w, h});
    };
    add(0, 0, 0, a, c);
    add(1, width - b, 0, b, c);
    add(2, 0, height - d, a, d);
    add(3, width - b, height - d, b, d);
    add(4, a, 0, sw, c);
    add(5, a, height - d, sw, d);
    add(6, 0, c, a, sh);
    add(7, width - b, c, b, sh);
    add(8, a, c, sw, sh);
    return tiles;
}

//@own: the layer as one image, the tiles stretched with nearest-pixel sampling
Image ComposeNinePatch(const NinePatch& patch, int width, int height) {
    Image out;
    ComposeNinePatch(out, patch, width, height);
    return out;
}

//@own: the layer as one image, the tiles stretched with nearest-pixel sampling, in the storage `out` holds
void ComposeNinePatch(Image& out, const NinePatch& patch, int width, int height) {
    Cleared(out, width, height);
    for (const KitTile& tile : LayoutNinePatch(patch, width, height)) DrawTile(out, patch.pieces[static_cast<std::size_t>(tile.piece)], tile);
}

} // namespace Glassier::Window
