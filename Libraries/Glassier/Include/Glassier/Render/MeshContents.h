#pragma once

// A layer's contents drawn as triangles in depth: a pass of its own over the context, four samples a pixel, resolved into the texture the
// layer shows, transparent where nothing was drawn. VFX's own renderer is not ported; this is what its surfaces are drawn with here.

#include <Glassier/Render/Types.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace Glassier::Render {

class Context;
class Frame;

// The two stages, the storage buffers they read (bindings 0 and up; the vertex stage takes its vertices from them), the textures
// after them (for the fragment stage, sampled linear and clamped), and the push constants of both. One is kept for the program's life: its
// pipeline is found by the fragment's words.
struct MeshProgram {
    std::span<const std::uint32_t> vertex, fragment;
    std::uint32_t buffers = 0, textures = 0, constantBytes = 0;
    bool linear = false;   // the fragment's colour is linear light: its samples are averaged so, and the texture holds it encoded in sRGB
    bool light = false;    // a texture a linear program drew is read as the light it was drawn from, not as it is encoded
};

struct MeshDraw {
    std::uint32_t firstVertex = 0, vertexCount = 0;
    std::vector<std::byte> constants;
};

struct MeshScene {
    std::vector<BufferRange> buffers;
    std::vector<Texture*> textures;
    std::vector<MeshDraw> draws;
};

class MeshContents {
public:
    static std::unique_ptr<MeshContents> Create(Context& context);
    ~MeshContents();
    MeshContents(const MeshContents&) = delete;
    MeshContents& operator=(const MeshContents&) = delete;

    // The scene drawn at width x height: `record` fills it, and may stage bytes and dispatch kernels in the frame before the pass begins. Clip
    // space is Vulkan's with y up; front faces turn counterclockwise, the others are left out. Null and *error on a failure.
    Texture* Draw(const MeshProgram& program, int width, int height, const std::function<bool(Frame&, MeshScene&)>& record, std::string* error);
    Texture* Current() const { return texture_; }
    // A picture that is drawn no more keeps only itself: what the pass drew into, several times its size, is given back.
    void Settle() { RetireAttachments(); }

private:
    struct Attachments;
    explicit MeshContents(Context& context);
    bool MakeAttachments(int width, int height, bool linear, std::string* error);
    void RetireAttachments();
    bool Record(const MeshProgram& program, const MeshScene& scene);

    Context& context_;
    Texture* texture_ = nullptr;
    int width_ = 0, height_ = 0;
    bool linear_ = false;
    std::uint32_t seed_ = 0;
    std::unique_ptr<Attachments> attachments_;
    std::vector<std::unique_ptr<Attachments>> retired_;   // replaced while a command buffer may still draw into them
};

} // namespace Glassier::Render
