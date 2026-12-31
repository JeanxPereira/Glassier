#pragma once

// An image made smaller before it is drawn, for a layer whose minification filter is Lanczos's (Glassier-Evidence
// Notes/QuartzCore/NinePartRect26B131.md, R7): halved by a kernel of six taps while its scale is at most a half, then resampled to twice
// what is wanted and halved once more.

namespace Glassier::Render {

class Frame;
class Texture;
struct Surface;

// texture_filter's number for kCAFilterLanczos, and the layer's (image_filter_atoms).
inline constexpr unsigned kTextureFilterLanczos = 11;
inline constexpr int kImageFilterLanczos = 4;

struct DownsampledImage {
    Surface* surface = nullptr;   // the context's
    float width = 0.0f, height = 0.0f;   // the image's in it, from its corner
};

// Whether an image drawn at these scales is made smaller first: both below 0.999 and the lesser below 0.75. Between, it is drawn linear.
bool DownsamplesAt(double scaleX, double scaleY);
// The texture, uploaded, at these scales. The context keeps it for the next frames, as it keeps the halved image that every scale begins with:
// an image that only moves is made once, and one that grows makes its last passes alone.
DownsampledImage DownsampleImage(Frame& frame, Texture* texture, double scaleX, double scaleY);

} // namespace Glassier::Render
