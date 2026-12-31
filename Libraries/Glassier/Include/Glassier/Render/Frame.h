#pragma once

// One frame of a render context: the target stack, the passes the first draw begins, the arenas, and the dispatches and
// copies recorded between passes (P1..P8; Glassier-Evidence Notes/QuartzCore/RenderContext26B131.md, section Passes).

#include <Glassier/Material/GlassDrawContext.h>
#include <Glassier/Render/Kernel.h>
#include <Glassier/Render/Types.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace Glassier::Render {

class Context;

class Frame final : public Material::Filter::GlassDrawContext {
public:
    explicit Frame(Context& context);
    Context& GetContext() const { return context_; }

    // The surface over the current one; `clear` asks a clear unless it is clean. Records nothing.
    void PushSurface(Surface* surface, bool clear, std::uint32_t reasons, std::uint32_t level = 0);
    // The surface under the current one is current again; a clear still pending is done first.
    void PopSurface();

    std::optional<BufferRange> Allocate(Arena arena, std::uint64_t size, std::uint64_t alignment);
    std::span<std::byte> Bytes(const BufferRange& staging);
    // A compute pass of the kernel: buffers[i] at its bindings[i], the constants its push constants.
    bool Dispatch(KernelId kernel, std::span<const BufferRange> buffers, std::span<const std::byte> constants,
                  std::uint32_t groupsX, std::uint32_t groupsY);
    // Rows of region.w texels from a range into level 0 of a surface, and from a level's region into a range.
    bool CopyToSurface(const BufferRange& from, Surface* to, const Bounds& region, std::uint32_t level = 0);
    // Levels 1.. of a surface each the blit of the one above, linear, 2:1 (generate_mipmaps_for_texture over a blit chain).
    bool GenerateMipmaps(Surface* surface);
    bool CopyFromSurface(const Surface* from, std::uint32_t level, const Bounds& region, const BufferRange& to);
    // A rectangle of level 0 of one surface into the same rectangle of another, converted between their formats, nearest.
    bool BlitSurface(const Surface* from, Surface* to, const Bounds& region);
    // The bytes of one range into another of at least their size.
    bool CopyBuffer(const BufferRange& from, const BufferRange& to);
    // The open pass ended.
    void StopEncoders();
    // A range of half texels into the present surface's image at (x, y): only in a frame begun with a present surface. The range itself
    // is brought to the surface's white first, where that is not 1.
    bool CopyToPresent(const BufferRange& from, int x, int y, int width, int height);
    // The present surface's image into a surface of its size and format: only in a frame begun with a present surface.
    bool CopyFromPresent(Surface* to);
    // A rectangle of it into a range, its rows one after the other; the whole of it without one.
    bool CopyFromPresent(const BufferRange& to, std::optional<Bounds> region = std::nullopt);
    // Whether no surface is pushed, no graphics state is set and no attachment is borrowed.
    bool AtRest() const;

    // Metal's memoryless attachment: the second colour attachment of the passes begun next; null for none.
    void SetBorrowed(Surface* attachment);
    // render_layers before a layer with a BackdropNode: the current target attached when it is not (Context+752 against
    // +744, its level against +740), so what it holds is in the image the backdrop reads.
    void AttachCurrent();
    // The target stack from the current surface's parent (Context+744's +8) outwards; the window's own target has none.
    std::vector<Surface*> ParentSurfaces() const;
    // The display's detached layers (the window server's under the window), as one surface on the window's grid that every capture begins
    // with (capture_detached); null when the window has nothing under it.
    void SetUnder(Surface* under) { under_ = under; }
    Surface* Under() const { return under_; }
    // A contents texture at a unit; the trilinear filter (2) before the first upload waits for D4 and throws.
    void BindTexture(Texture* texture, int unit, unsigned minification, unsigned magnification, float lodBias);
    // The coverage binders (UF §Rounded rectangles and borders): no texture; the unit's image function (9 square, 10 circle,
    // 10..13 by the curve), its texture matrix reset to (1, 1, 0, 0), the supercircle's two parameters as (p0, p1, p0, p1);
    // `range` receives the texcoord range (-1, +1). The pixel-size and bool arguments are not read.
    void BindSquare(unsigned unit, float range[2]);
    void BindCircle(unsigned unit, int pixels, float range[2]);
    void BindRoundedGaussian(const std::array<float, 7>& numbers);
    void BindSupercircle(unsigned unit, int pixels, float range[2], unsigned curve, const float* parameters);
    Material::Filter::DrawState& State();
    // Context+0xB0: the five 80-byte argument slots; then the first image's coordinate-function arguments.
    float (&FunctionArguments())[5][20];
    float (&CoordFunctionArguments())[4];
    void ArrayStart();
    void ArrayStartChecked();

    struct Snapshot;
    // A call's state kept as the call finds it; put back, and the frame noted as lost, when the call is left by an
    // exception.
    class Guard {
    public:
        explicit Guard(Frame& frame);
        ~Guard();
        Guard(const Guard&) = delete;
        Guard& operator=(const Guard&) = delete;

    private:
        Frame& frame_;
        std::unique_ptr<Snapshot> saved_;
        int exceptions_;
    };

    Material::Filter::Buffer* create_buffer(unsigned size, unsigned alignment) override;
    void finalize_buffer(Material::Filter::Buffer* buffer) override;
    void set_data_buffer(Material::Filter::Buffer* buffer) override;
    void bind_surface(Material::Filter::Surface* surface, int unit, unsigned a4, Material::Filter::TextureFilter filter,
                      float a6) override;
    void unbind_surface(Material::Filter::Surface* surface, int unit) override;
    void array_flush() override;
    // GradientContourRectState::map_'s rectangle in the target's coordinates while an effect 4 draws: each vertex flushed takes
    // its place in it as the second coordinate. None between draws.
    std::optional<std::array<double, 4>> contour_rect;
    void array_rect(float x0, float y0, float x1, float y1) override;
    void clipped_array_start(Material::Filter::ClippedArray& array) override;
    bool clipped_array_next_rect(Material::Filter::ClippedArray& array, Material::Filter::Bounds& rect) override;
    Material::Filter::Gstate* set_gstate(Material::Filter::Gstate* state) override;

private:
    friend class Context;

    Surface* under_ = nullptr;
    void Reset();
    void PrepareDestination(std::uint32_t hints);
    bool SetSurface(Surface* surface, std::uint32_t level, std::uint32_t hints);
    bool StartRenderEncoder();
    void MarkSurface(Surface* surface);
    void MarkedDestination();
    void ForgetSurface(const Surface* surface);
    void Draw(const std::uint16_t* indices, std::uint32_t indexCount);
    bool MakeBlank();
    void BindCoverage(unsigned unit, std::uint8_t imageFunction, const float* parameters, float range[2]);
    std::optional<BufferRange> Put(const void* bytes, std::size_t size, std::size_t alignment);
    Snapshot Save() const;
    void Restore(const Snapshot& saved);

    struct DataBuffer {
        Material::Filter::Buffer buffer;
        BufferRange range;
    };
    struct Unit {
        Surface* surface = nullptr;
        unsigned minification = 1, magnification = 1;
        bool mipmapped = false;   // the bound image is mipmapped (record+123 bit 0)
        float lodBias = 0.0f;
        float textureMatrix[4] = {1, 1, 0, 0};
    };

    Context& context_;
    std::vector<Surface*> below_;    // surface+8 of each pushed surface: the one it was pushed over
    Surface* current_ = nullptr;     // Context+744: the top of the target stack
    Surface* attached_ = nullptr;    // Context+752: the surface the pass draws into
    std::uint32_t attachedLevel_ = 0;// Context+740
    bool rendering_ = false;         // a render pass is open (Context+3936)
    Surface* borrowed_ = nullptr;    // the second attachment of the passes begun next
    Surface* passBorrowed_ = nullptr;// the one the open pass binds

    float functionArgs_[5][20] {};
    float coordFunctionArgs_[4] {};
    std::vector<Material::Filter::Vertex> vertices_;
    std::vector<std::uint16_t> indices_;
    std::deque<DataBuffer> buffers_;
    const DataBuffer* dataBuffer_ = nullptr;
    Unit units_[2];
    Texture* blank_ = nullptr;       // the uber function's unbound units

public:
    struct Snapshot {
        Material::Filter::DrawState drawState;
        Material::Filter::GlassBackgroundUniforms backgroundUniforms;
        Material::Filter::GlassForegroundUniforms foregroundUniforms;
        Material::Filter::SdfFragmentUniforms sdfUniforms;
        Material::Filter::Gstate* gstate = nullptr;
        Material::Filter::Surface* renderTarget = nullptr;
        Material::Filter::Bounds scissor;
        std::uint8_t scissorEnabled = 0;
        Material::Filter::ArrayState array;
        float functionArgs[5][20] {};
        float coordFunctionArgs[4] {};
        Unit units[2];
        std::vector<Surface*> below;
        Surface* current = nullptr;
        const DataBuffer* dataBuffer = nullptr;
        Surface* borrowed = nullptr;
    };
};

} // namespace Glassier::Render
