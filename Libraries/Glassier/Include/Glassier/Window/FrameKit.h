#pragma once

#include <Glassier/Types.h>

#include <array>
#include <cstddef>
#include <string>
#include <vector>

// The frame of the template window as retained pieces instead of one image per size. Both layers of a frame (the body, and the
// shadow with the rim) are a nine-part image: four corners that do not change with the size, four edges and a centre that are
// constant along the axis they stretch on, so they are kept one pixel thick. A piece is cut from an image the painters made, never
// drawn by other code, and a cut is accepted only after every pixel it stands for has been compared with the reference.
namespace Glassier::Window {

// A piece's place in a layer: where it goes and how large it is shown. The piece is shown whole, stretched with nearest-pixel
// sampling to (width, height); the edge pieces have a side of one pixel, the corners are shown at their own size.
struct KitTile {
    int piece;
    int x, y, width, height;
};

// Pieces by index: 0 top left, 1 top right, 2 bottom left, 3 bottom right, 4 top edge, 5 bottom edge, 6 left edge, 7 right edge,
// 8 centre. An empty image (width 0) is a piece that is transparent and not shown.
struct NinePatch {
    int capLeft = 0, capTop = 0, capRight = 0, capBottom = 0; // sizes of the corners
    std::array<Image, 9> pieces;
};

// Cuts the pieces of a layer from `reference` with the given corner sizes. The reference must be larger than the corners together by
// at least one pixel on each axis. False with *error when a stretched region of the reference is not constant along its stretch
// axis; *error then names the piece and the first pixel that differs.
bool MakeNinePatch(const Image& reference, int capLeft, int capTop, int capRight, int capBottom, NinePatch* out, std::string* error);

// The shadow layer of a frame (shadow and rim with the body cut out of it), whose corner sizes are the smallest ones that leave
// every stretched region constant.
bool MakeShadowPatch(const Image& referenceShadow, NinePatch* out, std::string* error);

// Where the pieces go in a layer of (width, height); empty when the layer is smaller than its corners together.
std::vector<KitTile> LayoutNinePatch(const NinePatch& patch, int width, int height);

// The layer as one image: the pieces at their tiles, nearest-pixel stretched. What a compositor shows of the tiles.
Image ComposeNinePatch(const NinePatch& patch, int width, int height);
// The same, into `out` in the storage it holds (Image::Reshape), whatever it held before.
void ComposeNinePatch(Image& out, const NinePatch& patch, int width, int height);

} // namespace Glassier::Window
