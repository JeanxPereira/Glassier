#pragma once

// CA::OGL::Renderer as CARenderer drives it (Glassier-Evidence Notes/QuartzCore/RenderUpdate26B131.md, Frame): one
// destination surface its owner keeps from frame to frame, and per update a frame that draws the layers again inside
// the damage only. The pixels outside the damage are the destination's from the frame before.

#include <Glassier/Material/Transform.h>
#include <Glassier/Render/Backdrop.h>
#include <Glassier/Render/Region.h>
#include "Render/Shadow.h"
#include <Glassier/Render/Types.h>

#include <memory>
#include <string>

namespace Glassier::Render {

class Context;
class Update;
struct Surface;

class Renderer {
public:
    static std::unique_ptr<Renderer> Create(Context& context);
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    // The surface drawn into; the caller keeps it alive (persistent) and its pixels between frames.
    void SetDestination(Surface* destination);

    // What lies under the window, as large as the destination: every backdrop's capture begins with it (Frame::SetUnder). Null for none.
    void SetUnder(Texture* under) { under_ = under; }

    // The context's feature byte +1025 bit 2 (0x400, which view_draw sets for a view that is not opaque): inside the damage,
    // the shape Update::Uncovered() leaves is cleared to (0, 0, 0, 0) before the roots draw.
    void SetClearsUncovered(bool clears) { clearsUncovered_ = clears; }
    bool ClearsUncovered() const { return clearsUncovered_; }

    // The update's layers drawn into the destination inside its damage, met with the destination's bounds, and the
    // frame submitted. No damage: nothing is recorded or submitted. False with `error` when the frame fails, and an exception when it
    // meets a path not read: either way nothing of the frame is submitted and the next one can begin.
    bool Render(Update& update, std::string* error);

    // Renderer::set_device_scale (0x18dd71df8, R5 of stage 4): the display's scale. When `scale` is not the one held, the root gstate's
    // transform becomes diag(scale, scale, 1, 1) (+56 = scale, +96 = scale, +136 = +176 = 1) with its own scale (+184) and reciprocal
    // (+192), its flag bit 3 set when the scale is not 1, the integral device scale (+208) the scale truncated when it is integral
    // else 0, and +212 whether that is above 1. The origin and size (+216..+236) are untouched. The layers are walked in their own
    // units (points) and the update's rectangle and damage are in those units; the destination is `size * scale` pixels.
    void SetDeviceScale(double scale);
    double DeviceScale() const { return scale_; }                                      // +48
    const Material::Filter::Transform& DeviceTransform() const { return transform_; }  // +56..+200: the root gstate's transform
    int IntegralDeviceScale() const { return integral_; }                              // +208
    bool IntegralAboveOne() const { return integralAboveOne_; }                        // +212
    // The clip Renderer::render makes of a damage shape in layer units (~252-363), in device pixels: unchanged at an integral scale
    // of 1; at a fractional scale (+208 == 0) its bounds times the scale rounded outward; else (+208 > 1) moved by (+216, +220) = (0, 0)
    // and scaled by +208. Not met with the destination: +236 bit 0 is clear for every driver this port has.
    Region DeviceClip(const Region& damage) const;

    // The backdrop layers' buffers (capture and pyramid), kept between frames.
    const BackdropStore& Backdrops() const { return backdrops_; }
    // update_backdrop_luma: the backdrops that track their luma and were captured again measured when their time has come (a frame of
    // its own, waited for), the sample left on their state.
    bool UpdateBackdropLuma(Update& update, std::string* error);
    // When a frame is wanted for the luma alone: the time of a measurement put off to its grid line, or the update's own time after a
    // sample that differs (its owner reads it at the next frame); infinity when none. What wakes CoreAnimation's render server for a
    // deferred measurement is not read (seam BackdropLumaWake).
    double LumaDue() const { return lumaDue_; }
    // The images of the layers' shadows, kept between frames.
    const ShadowCache& Shadows() const { return shadows_; }
    ~Renderer();

private:
    explicit Renderer(Context& context) : context_(context), shadows_(context) {}
    void Draw(Frame& into, Update& update, const Region& clip);
    void Forget();

    Context& context_;
    Surface* destination_ = nullptr;
    Texture* under_ = nullptr;
    bool clearsUncovered_ = false;   // Context+1024 feature 0x400
    bool rendering_ = false;   // Renderer+8: an update already bound
    double lumaDue_ = 1.0 / 0.0;
    BackdropStore backdrops_;
    ShadowCache shadows_;
    double scale_ = 1.0;                         // +48
    Material::Filter::Transform transform_ = [] {   // +56: the identity, its scale and reciprocal 1 (+184, +192), the flag byte 0 (+200)
        Material::Filter::Transform t;
        t.m[0] = t.m[5] = t.m[10] = t.m[15] = 1.0;
        return t;
    }();
    int integral_ = 1;                           // +208
    bool integralAboveOne_ = false;              // +212
};

} // namespace Glassier::Render
