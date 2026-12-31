#pragma once

// The backdrop buffer of a backdrop layer (CA::OGL::BackdropBuffer) and capture_backdrop on the tree
// (BackdropCapture26B131.md, Capture; BackdropRegion26B131.md 1): the target's pixels under the layer copied into a
// surface kept between frames, whole or over the group's invalid shape, and the blur pyramid built from it.

#include <Glassier/Render/DrawRecords.h>
#include <Glassier/Render/Pyramid.h>
#include <Glassier/Render/Region.h>

#include <cstdint>
#include <memory>
#include <unordered_map>

namespace Glassier::Render {

class Context;
class Frame;
struct BackdropState;
struct LayerFields;
struct Surface;

inline constexpr std::uint32_t kCaptureSurfaceFlags = 0x100040F;
inline constexpr std::uint32_t kPyramidSurfaceFlags = 0x100060F;

struct BackdropBuffer {
    Surface* capture = nullptr;    // +32: "image-capture-backdrop"
    Surface* pyramid = nullptr;    // +48 after prepare_blur_mipmap: the surface LayerNode::retain_surface hands on
    float scale = 1.0f;            // +0x18
    float sampleScale = 1.0f;      // +0x1C
    bool baseSkipped = false;      // the pyramid's +0x9C bit 0x80
    std::uint32_t flags = 0;       // +0xE0: bit 2 a blur is wanted or the pyramid exists
    std::uint32_t seed = 0;        // +60: the update it was captured in
    std::uint32_t count = 0;       // +68: the captures made
    PyramidRequest request;        // the pyramid's last request
    // What filter_backdrop leaves (+48, "ImageFilterBackdrop") of a layer whose filters are a blur: the capture at `scale`, its matrices and the
    // blur, in a surface smaller still. A target pixel p is at (p * scale + offset) / factor of it.
    Surface* filtered = nullptr;
    Surface* reduced = nullptr;    // the capture at `scale` before its matrices and its blur: a partial capture draws only the invalid shape into it
    Bounds filteredRegion {};      // the capture's, at `scale`
    double filteredOffset[2] {};
    int filteredFactor[2] {1, 1};
};

// How a capture copied: kept (not stamped, or captured already), whole (a new surface or a new origin), partial (the
// group's invalid shape), or nothing to copy (partial with an empty invalid shape).
enum class CaptureCase { Kept, Whole, Partial, Nothing };

// The buffers of the backdrop states, kept while their state lives (own: Apple hangs them on the group per context
// slice; one slice here).
class BackdropStore {
public:
    BackdropBuffer& Of(const std::shared_ptr<BackdropState>& state);
    const BackdropBuffer* Find(const BackdropState* state) const;
    // The surfaces of states no longer alive released; all of them with `all`.
    void Sweep(Context& context, bool all = false);

private:
    struct Entry {
        std::weak_ptr<BackdropState> state;
        BackdropBuffer buffer;
    };
    std::unordered_map<const BackdropState*, Entry> entries_;
};

// Whether a backdrop layer's filters are its group's, drawn on the capture: a gaussianBlur, and no filter that displaces or varies.
// Seam BackdropWithoutContent: the Updater counts such a layer by its background colour or its sublayers (BackdropLayer::get_bounds is not read);
// with neither it is taken as empty.
bool FiltersBackdrop(const LayerFields& layer);

// The capture rectangle: the backdrop's bounds on the target, met with the clip (the update's bounds under the gstate's
// bit 0x100), rounded inwards for a displacing glass (round_inwards_clamped).
Bounds CaptureRegion(const Material::Filter::Rect& backdropOnTarget, const Bounds& clip);

// The case a capture of `region` takes for a stamped state with this buffer and invalid shape, which is in layer units: `integral` is
// Renderer+208, what takes it to pixels; at 0 (a fractional device scale, whose shape is not read) `scale` does, rounded outward.
CaptureCase CaptureCaseOf(const BackdropBuffer& buffer, const BackdropState& state, const Bounds& region, std::uint32_t seed, int integral = 1,
                          double scale = 1.0);

// capture_backdrop for a layer: copies the frame's current target into the buffer (whole or partial), then
// prepare_blur_mipmap builds the pyramid from the whole capture. `toTarget` maps the layer's space to the target; `scope` is the
// current gstate's transform prepare_blur_mipmap reads the scale from (GlassDrawSeams.md): the root gstate's, the Renderer's device
// transform, for a layer in the root's scope.
CaptureCase CaptureBackdrop(Frame& frame, BackdropBuffer& buffer, BackdropState& state, const LayerFields& layer,
                            const Material::Filter::Transform& toTarget, const Material::Filter::Transform& scope, const Bounds& clip,
                            std::uint32_t seed, double time, int integral = 1);

} // namespace Glassier::Render
