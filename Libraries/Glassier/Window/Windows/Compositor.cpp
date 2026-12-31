#include <Glassier/Window/Compositor.h>
#include <Glassier/Render/GpuDevice.h>
#include <Glassier/Render/GpuSurface.h>

#include <windows.h>
#include <d3d11_4.h>
#include <dcomp.h>
#include <dxgi1_3.h>
#include <wrl/client.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <future>
#include <thread>
#include <vector>

#include "Material/ImageOps.h"
#include "Render/GpuLinearHalves.h"
#include <Glassier/Runtime/Parallel.h>
#include <Glassier/Runtime/Timing.h>

// The Windows SDK's IID_PPV_ARGS uses __uuidof on an expression.
#pragma clang diagnostic ignored "-Wlanguage-extension-token"

namespace Glassier::Platform {

namespace {

using Microsoft::WRL::ComPtr;

//@own: error text naming the failing call and its HRESULT
bool FailHr(std::string* error, const char* call, HRESULT hr) {
    if (error != nullptr) {
        char text[160];
        std::snprintf(text, sizeof(text), "%s failed: HRESULT 0x%08lX", call, static_cast<unsigned long>(hr));
        *error = text;
    }
    return false;
}

#define GLASSIER_HR(expr, call)                            \
    do {                                                   \
        const HRESULT hr_ = (expr);                        \
        if (FAILED(hr_)) return FailHr(error, call, hr_);  \
    } while (0)

#define GLASSIER_HR_NULL(expr, call)                               \
    do {                                                           \
        const HRESULT hr_ = (expr);                                \
        if (FAILED(hr_)) return FailHr(error, call, hr_), nullptr; \
    } while (0)

} // namespace

struct Compositor::Impl {
    struct Piece {
        ComPtr<IDCompositionSurface> surface;
        int width = 0, height = 0;
        // The image last uploaded and its conversion: a pixel the next image keeps is not converted again.
        Image image;
        std::vector<std::uint16_t> staging;
    };
    struct Target {
        ComPtr<IDCompositionTarget> target;
        ComPtr<IDCompositionVisual2> root;
        ComPtr<IDCompositionVisual3> root3;
        RootEffect effect;
        ComPtr<IDCompositionGaussianBlurEffect> blur; // created on the first blur, set on the root while the blur is above 0
        std::vector<ComPtr<IDCompositionVisual2>> visuals; // one per placed piece, reused between placements
        std::vector<ComPtr<IDCompositionRectangleClip>> clips; // beside each visual, made on its first rounded clip
        std::size_t shown = 0;
        // What the visuals hold: the last placement and the surface each piece had in it.
        std::vector<PlacedPiece> placed;
        std::vector<ComPtr<IDCompositionSurface>> surfaces;
    };
    std::shared_ptr<GpuDevice> gpu;  // with Create(gpu): the device d3d and context belong to
    ComPtr<ID3D11Device> d3d;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDCompositionDevice3> dcomp;
    ComPtr<IDCompositionDesktopDevice> desktop;
    std::vector<Piece> pieces;
    std::vector<Target> targets;
    bool changed = false; // since the last Commit
    double white = 1.0;
    // With Create(gpu): the pieces' pixels are converted on the GPU (GpuLinearHalves, the bits
    // ToHalfFloatLinearPremultiplied makes) in tiles of at most kTileWidth x kTileHeight pixels, each into one of two surfaces
    // of that size used in turn and copied from there into the piece's surface; nothing is kept on the CPU. Else on the CPU,
    // as below. The tiles keep the surfaces and the conversion's buffers small and of one size, made once (a monitor's floats
    // are 33 MB: buffers grown to a full-screen snapshot's size cost its toggle 20 to 60 ms, allocated and faulted in; each
    // surface made anew, a D3D11 texture imported into Vulkan, 3 to 5 ms), and a tile's staging overlaps the GPU's work on the
    // one before. They are made on a thread of their own from Create on, which the first upload waits for.
    static constexpr int kTileWidth = 2048, kTileHeight = 512;
    struct GpuConversion {
        std::unique_ptr<GpuLinearHalves> halves;
        std::unique_ptr<GpuSurface> surfaces[2];
    };
    std::future<std::unique_ptr<GpuConversion>> preparing;
    std::unique_ptr<GpuConversion> conversion;
    std::size_t nextSurface = 0;

    //@own: the GPU conversion and its two tile surfaces, made and their buffers faulted in; null when a call fails (the pieces are then converted on the CPU)
    static std::unique_ptr<GpuConversion> PrepareConversion(std::shared_ptr<GpuDevice> gpu) {
        auto made = std::make_unique<GpuConversion>();
        std::string ignored;
        made->halves = GpuLinearHalves::Create(gpu, &ignored);
        if (!made->halves || !made->halves->Prepare(static_cast<std::size_t>(kTileWidth) * kTileHeight, &ignored)) return nullptr;
        for (std::unique_ptr<GpuSurface>& surface : made->surfaces) {
            surface = GpuSurface::Create(gpu, kTileWidth, kTileHeight, &ignored);
            if (!surface) return nullptr;
        }
        return made;
    }

    //@own: whether the pieces are converted on the GPU, the preparation waited for on first use
    bool OnGpu() {
        if (preparing.valid()) {
            Timing::Scope timing("piece.gpuPrepareWait");
            conversion = preparing.get();
        }
        return conversion != nullptr;
    }

    //@own: the rectangle (x, y, width, height) of `image` converted on the GPU tile by tile and copied into the piece's surface at the same place, inside an update of that rectangle alone (the whole surface when it is the whole image)
    bool UploadOnGpu(Piece& piece, const Image& image, int x, int y, int width, int height, std::string* error) {
        // A piece converted here keeps nothing on the CPU: its next update converts what it is given.
        piece.image = Image {};
        piece.staging = {};
        Timing::Scope timing("piece.gpuUpload");
        ComPtr<ID3D11Texture2D> texture;
        POINT offset{};
        const bool whole = x == 0 && y == 0 && width == piece.width && height == piece.height;
        const RECT update{x, y, x + width, y + height};
        GLASSIER_HR(piece.surface->BeginDraw(whole ? nullptr : &update, IID_PPV_ARGS(&texture), &offset), "IDCompositionSurface::BeginDraw");
        for (int row = 0; row < height; row += kTileHeight) {
            const int rows = std::min(kTileHeight, height - row);
            for (int column = 0; column < width; column += kTileWidth) {
                const int columns = std::min(kTileWidth, width - column);
                GpuSurface& surface = *conversion->surfaces[nextSurface];
                nextSurface = (nextSurface + 1) % 2;
                surface.SetWhite(white);
                {
                    Timing::Scope convert("piece.convert");
                    if (!conversion->halves->Convert(image, x + column, y + row, columns, rows, surface, 0, 0, error)) {
                        piece.surface->EndDraw();
                        return false;
                    }
                }
                Timing::Scope draw("piece.draw");
                if (!surface.CopyRegionTo(texture.Get(), offset.x + column, offset.y + row, 0, 0, columns, rows, error)) {
                    piece.surface->EndDraw();
                    return false;
                }
            }
        }
        GLASSIER_HR(piece.surface->EndDraw(), "IDCompositionSurface::EndDraw");
        return true;
    }

    // A piece the size of the body takes a new size at every step of a zoom or a resize: its storage grows half as much again when
    // it must grow, without the old values copied (they are all written again), so that the steps allocate a few times.
    //@own: `values` given room for `size` values, its contents then unspecified when it had to grow
    template <typename T>
    static void Grow(std::vector<T>& values, std::size_t size) {
        if (values.capacity() >= size) return;
        std::vector<T> storage;
        storage.reserve(std::max(size, values.capacity() + values.capacity() / 2));
        values.swap(storage);
    }

    //@own: the piece's conversion of `image` (StagingFromImage's bits), from the last image's when it has the same size (RestageChangedPixels); a new size converts every pixel, a large image in bands on several threads (a piece the size of the body is new at every step of a resize)
    void Convert(Piece& piece, const Image& image) {
        if (piece.image.width != image.width || piece.image.height != image.height || piece.staging.size() != image.rgba.size()) {
            Grow(piece.staging, image.rgba.size()); // every value is written below
            piece.staging.resize(image.rgba.size());
            const std::size_t pixels = static_cast<std::size_t>(image.width) * image.height;
            const int bands = static_cast<int>(std::clamp<std::size_t>(pixels / 8192, 1, static_cast<std::size_t>(ParallelWidth())));
            ToHalfFloatLinearPremultipliedInBands(image, piece.staging.data(), bands);
        } else {
            RestageChangedPixels(piece.image, image, piece.staging);
        }
        piece.image.width = image.width, piece.image.height = image.height;
        Grow(piece.image.rgba, image.rgba.size());
        piece.image.rgba.assign(image.rgba.begin(), image.rgba.end());
    }

    //@own: the surface of a piece holds its pixels as linear premultiplied half floats, as the swapchain of the Presenter does
    bool Upload(Piece& piece, const Image& image, std::string* error) {
        if (OnGpu()) return UploadOnGpu(piece, image, 0, 0, image.width, image.height, error);
        {
            Timing::Scope timing("piece.convert");
            Convert(piece, image);
        }
        std::vector<std::uint16_t> lit;
        if (white != 1.0) {
            Image linear = ToLinearPremultiplied(image);
            for (std::size_t i = 0; i < linear.rgba.size(); ++i)
                if (i % 4 != 3) linear.rgba[i] *= static_cast<float>(white);
            lit = ToHalfFloatRgba(linear);
        }
        const std::vector<std::uint16_t>& data = lit.empty() ? piece.staging : lit;
        Timing::Scope timing("piece.draw");
        ComPtr<ID3D11Texture2D> texture;
        POINT offset{};
        GLASSIER_HR(piece.surface->BeginDraw(nullptr, IID_PPV_ARGS(&texture), &offset), "IDCompositionSurface::BeginDraw");
        const D3D11_BOX box{static_cast<UINT>(offset.x), static_cast<UINT>(offset.y), 0, static_cast<UINT>(offset.x + image.width),
                            static_cast<UINT>(offset.y + image.height), 1};
        context->UpdateSubresource(texture.Get(), 0, &box, data.data(), static_cast<UINT>(image.width) * 8, 0);
        GLASSIER_HR(piece.surface->EndDraw(), "IDCompositionSurface::EndDraw");
        return true;
    }

    //@own: the surface of a piece gets a GpuSurface's pixels by a GPU copy, already linear premultiplied half floats
    bool Upload(Piece& piece, GpuSurface& source, std::string* error) {
        if (!gpu) {
            if (error != nullptr) *error = "Compositor: a GpuSurface piece needs a compositor created on its GPU device";
            return false;
        }
        ComPtr<ID3D11Texture2D> texture;
        POINT offset{};
        GLASSIER_HR(piece.surface->BeginDraw(nullptr, IID_PPV_ARGS(&texture), &offset), "IDCompositionSurface::BeginDraw");
        if (!source.CopyTo(texture.Get(), offset.x, offset.y, error)) {
            piece.surface->EndDraw();
            return false;
        }
        GLASSIER_HR(piece.surface->EndDraw(), "IDCompositionSurface::EndDraw");
        return true;
    }

    //@own: a piece's half-float surface, made anew when its size changes
    bool Size(Piece& piece, int width, int height, std::string* error) {
        if (piece.surface && piece.width == width && piece.height == height) return true;
        GLASSIER_HR(dcomp->CreateSurface(static_cast<UINT>(width), static_cast<UINT>(height), DXGI_FORMAT_R16G16B16A16_FLOAT,
                                         DXGI_ALPHA_MODE_PREMULTIPLIED, &piece.surface),
                    "IDCompositionDevice::CreateSurface");
        piece.width = width;
        piece.height = height;
        return true;
    }
};

//@own: the compositor starts without windows
Compositor::Compositor() : impl_(new Impl()) {}

//@own: pieces and targets are released with the device
Compositor::~Compositor() = default;

//@own: one D3D11 device and one DirectComposition device for every window
std::unique_ptr<Compositor> Compositor::Create(std::string* error) {
    Timing::Scope timing("compositor.create");
    std::unique_ptr<Compositor> compositor(new Compositor());
    Impl& impl = *compositor->impl_;
    const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1};
    GLASSIER_HR_NULL(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels, 1, D3D11_SDK_VERSION,
                                  &impl.d3d, nullptr, &impl.context),
                "D3D11CreateDevice");
    ComPtr<IDXGIDevice> dxgi;
    GLASSIER_HR_NULL(impl.d3d.As(&dxgi), "ID3D11Device::QueryInterface(IDXGIDevice)");
    GLASSIER_HR_NULL(DCompositionCreateDevice3(dxgi.Get(), IID_PPV_ARGS(&impl.desktop)), "DCompositionCreateDevice3");
    GLASSIER_HR_NULL(impl.desktop.As(&impl.dcomp), "IDCompositionDesktopDevice::QueryInterface(IDCompositionDevice3)");
    return compositor;
}

//@own: the compositor on a GPU device's D3D11 device, so GpuSurfaces of that device can be pieces
std::unique_ptr<Compositor> Compositor::Create(const std::shared_ptr<GpuDevice>& gpu, std::string* error) {
    if (!gpu) {
        if (error != nullptr) *error = "Compositor::Create: no GPU device";
        return nullptr;
    }
    std::unique_ptr<Compositor> compositor(new Compositor());
    Impl& impl = *compositor->impl_;
    impl.gpu = gpu;
    impl.preparing = std::async(std::launch::async, &Impl::PrepareConversion, gpu);
    impl.d3d = gpu->D3D11();
    impl.context = gpu->D3D11Context();
    ComPtr<IDXGIDevice> dxgi;
    GLASSIER_HR_NULL(impl.d3d.As(&dxgi), "ID3D11Device::QueryInterface(IDXGIDevice)");
    GLASSIER_HR_NULL(DCompositionCreateDevice3(dxgi.Get(), IID_PPV_ARGS(&impl.desktop)), "DCompositionCreateDevice3");
    GLASSIER_HR_NULL(impl.desktop.As(&impl.dcomp), "IDCompositionDesktopDevice::QueryInterface(IDCompositionDevice3)");
    return compositor;
}

//@own: for what is uploaded next
void Compositor::SetWhite(double white) { impl_->white = white; }

//@own: a window and its root visual
int Compositor::AddTarget(NativeWindow hwnd, std::string* error) {
    impl_->changed = true;
    Impl::Target target;
    HRESULT hr = impl_->desktop->CreateTargetForHwnd(static_cast<HWND>(hwnd), TRUE, &target.target);
    if (FAILED(hr)) return FailHr(error, "IDCompositionDesktopDevice::CreateTargetForHwnd", hr), -1;
    hr = impl_->desktop->CreateVisual(&target.root);
    if (FAILED(hr)) return FailHr(error, "IDCompositionDesktopDevice::CreateVisual", hr), -1;
    hr = target.target->SetRoot(target.root.Get());
    if (FAILED(hr)) return FailHr(error, "IDCompositionTarget::SetRoot", hr), -1;
    // The pieces take the root's sampling mode, so a window shown at a scale other than 1 can be sampled smoothly (SetRootEffect).
    hr = target.root.As(&target.root3);
    if (FAILED(hr)) return FailHr(error, "IDCompositionVisual2::QueryInterface(IDCompositionVisual3)", hr), -1;
    hr = target.root3->SetBitmapInterpolationMode(DCOMPOSITION_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
    if (FAILED(hr)) return FailHr(error, "SetBitmapInterpolationMode", hr), -1;
    impl_->targets.push_back(std::move(target));
    return static_cast<int>(impl_->targets.size()) - 1;
}

//@own: a piece is a half-float surface, filled once
int Compositor::AddPiece(const Image& image, std::string* error) {
    Impl::Piece piece;
    piece.width = image.width;
    piece.height = image.height;
    const HRESULT hr = impl_->dcomp->CreateSurface(static_cast<UINT>(image.width), static_cast<UINT>(image.height), DXGI_FORMAT_R16G16B16A16_FLOAT,
                                                   DXGI_ALPHA_MODE_PREMULTIPLIED, &piece.surface);
    if (FAILED(hr)) return FailHr(error, "IDCompositionDevice::CreateSurface", hr), -1;
    if (!impl_->Upload(piece, image, error)) return -1;
    impl_->pieces.push_back(std::move(piece));
    return static_cast<int>(impl_->pieces.size()) - 1;
}

//@own: new pixels for a piece, in a new surface when the size changed
bool Compositor::UpdatePiece(int index, const Image& image, std::string* error) {
    impl_->changed = true;
    Impl::Piece& piece = impl_->pieces[static_cast<std::size_t>(index)];
    if (piece.width != image.width || piece.height != image.height) {
        Timing::Scope timing("piece.surface");
        GLASSIER_HR(impl_->dcomp->CreateSurface(static_cast<UINT>(image.width), static_cast<UINT>(image.height), DXGI_FORMAT_R16G16B16A16_FLOAT,
                                                DXGI_ALPHA_MODE_PREMULTIPLIED, &piece.surface),
                    "IDCompositionDevice::CreateSurface");
        piece.width = image.width;
        piece.height = image.height;
    }
    return impl_->Upload(piece, image, error);
}

//@own: a rectangle of a GpuSurface's last Render copied into a piece at (toX, toY) inside an update of that rectangle alone, the piece's other pixels kept
bool Compositor::UpdatePieceRegion(int index, GpuSurface& from, int width, int height, int toX, int toY, std::string* error) {
    impl_->changed = true;
    Impl::Piece& piece = impl_->pieces[static_cast<std::size_t>(index)];
    if (!impl_->gpu) {
        if (error != nullptr) *error = "Compositor: a GpuSurface piece needs a compositor created on its GPU device";
        return false;
    }
    if (width <= 0 || height <= 0 || toX < 0 || toY < 0 || toX + width > piece.width || toY + height > piece.height ||
        width > from.Width() || height > from.Height()) {
        if (error != nullptr) *error = "Compositor::UpdatePieceRegion: the rectangle does not fit the piece or the surface";
        return false;
    }
    ComPtr<ID3D11Texture2D> texture;
    POINT offset{};
    const RECT update{toX, toY, toX + width, toY + height};
    GLASSIER_HR(piece.surface->BeginDraw(&update, IID_PPV_ARGS(&texture), &offset), "IDCompositionSurface::BeginDraw");
    if (!from.CopyRegionTo(texture.Get(), offset.x, offset.y, 0, 0, width, height, error)) {
        piece.surface->EndDraw();
        return false;
    }
    GLASSIER_HR(piece.surface->EndDraw(), "IDCompositionSurface::EndDraw");
    return true;
}

//@own: one BeginDraw over the rectangle, its tiles rendered and copied in turn
bool Compositor::UpdatePieceTiled(int index, int x, int y, int width, int height, GpuSurface& tile,
                                  const std::function<bool(int, int, int, int)>& fill, std::string* error) {
    impl_->changed = true;
    Impl::Piece& piece = impl_->pieces[static_cast<std::size_t>(index)];
    if (!impl_->gpu || width <= 0 || height <= 0 || x < 0 || y < 0 || x + width > piece.width || y + height > piece.height) {
        if (error != nullptr) *error = "Compositor::UpdatePieceTiled: no GPU device, or a rectangle outside the piece";
        return false;
    }
    tile.SetWhite(impl_->white);
    ComPtr<ID3D11Texture2D> texture;
    POINT offset{};
    const RECT update{x, y, x + width, y + height};
    GLASSIER_HR(piece.surface->BeginDraw(&update, IID_PPV_ARGS(&texture), &offset), "IDCompositionSurface::BeginDraw");
    bool ok = true;
    for (int ty = 0; ok && ty < height; ty += tile.Height())
        for (int tx = 0; ok && tx < width; tx += tile.Width()) {
            const int w = std::min(tile.Width(), width - tx), h = std::min(tile.Height(), height - ty);
            ok = fill(x + tx, y + ty, w, h) && tile.CopyRegionTo(texture.Get(), offset.x + tx, offset.y + ty, 0, 0, w, h, error);
        }
    texture.Reset();
    if (!ok) {
        piece.surface->EndDraw();
        return false;
    }
    GLASSIER_HR(piece.surface->EndDraw(), "IDCompositionSurface::EndDraw");
    return true;
}

//@own: a piece of a size, its surface made
int Compositor::AddPiece(int width, int height, std::string* error) {
    Impl::Piece piece;
    if (!impl_->Size(piece, width, height, error)) return -1;
    impl_->pieces.push_back(std::move(piece));
    return static_cast<int>(impl_->pieces.size()) - 1;
}

//@own: a piece's surface made again when its size changes
bool Compositor::SizePiece(int index, int width, int height, std::string* error) {
    return impl_->Size(impl_->pieces[static_cast<std::size_t>(index)], width, height, error);
}

//@own: a piece filled from a GpuSurface's last Render
int Compositor::AddPiece(GpuSurface& surface, std::string* error) {
    Impl::Piece piece;
    if (!impl_->Size(piece, surface.Width(), surface.Height(), error) || !impl_->Upload(piece, surface, error)) return -1;
    impl_->pieces.push_back(std::move(piece));
    return static_cast<int>(impl_->pieces.size()) - 1;
}

//@own: a piece filled again from a GpuSurface's last Render, in a new surface when the size changed
bool Compositor::UpdatePiece(int index, GpuSurface& surface, std::string* error) {
    impl_->changed = true;
    Impl::Piece& piece = impl_->pieces[static_cast<std::size_t>(index)];
    return impl_->Size(piece, surface.Width(), surface.Height(), error) && impl_->Upload(piece, surface, error);
}

//@own: one visual per placed piece, its transform the stretch and the place, its opacity its own, its sampling nearest-pixel so that a stretched edge repeats its pixel, linear for a piece in smooth motion, a rounded clip for a piece with a corner radius
bool Compositor::Place(int index, const std::vector<PlacedPiece>& placed, std::string* error) {
    Impl::Target& target = impl_->targets[static_cast<std::size_t>(index)];
    std::vector<ComPtr<IDCompositionSurface>> surfaces;
    for (const PlacedPiece& p : placed) surfaces.push_back(impl_->pieces[static_cast<std::size_t>(p.piece)].surface);
    if (target.placed == placed && target.surfaces == surfaces) return true;
    impl_->changed = true;
    target.placed.clear(), target.surfaces.clear(); // a call that fails midway leaves nothing to compare with
    while (target.visuals.size() < placed.size()) {
        ComPtr<IDCompositionVisual2> visual;
        GLASSIER_HR(impl_->desktop->CreateVisual(&visual), "IDCompositionDesktopDevice::CreateVisual");
        ComPtr<IDCompositionVisual3> visual3;
        GLASSIER_HR(visual.As(&visual3), "IDCompositionVisual2::QueryInterface(IDCompositionVisual3)");
        GLASSIER_HR(visual3->SetBitmapInterpolationMode(DCOMPOSITION_BITMAP_INTERPOLATION_MODE_INHERIT), "SetBitmapInterpolationMode");
        GLASSIER_HR(visual3->SetBorderMode(DCOMPOSITION_BORDER_MODE_HARD), "SetBorderMode");
        // With no reference visual, FALSE puts the new visual in front of the others, which gives the list its z-order.
        GLASSIER_HR(target.root->AddVisual(visual.Get(), FALSE, nullptr), "IDCompositionVisual::AddVisual");
        target.visuals.push_back(visual);
        target.clips.emplace_back();
    }
    for (std::size_t i = 0; i < target.visuals.size(); ++i) {
        IDCompositionVisual2* visual = target.visuals[i].Get();
        if (i >= placed.size()) {
            if (i < target.shown) GLASSIER_HR(visual->SetContent(nullptr), "IDCompositionVisual::SetContent");
            continue;
        }
        const PlacedPiece& p = placed[i];
        const Impl::Piece& piece = impl_->pieces[static_cast<std::size_t>(p.piece)];
        GLASSIER_HR(visual->SetContent(piece.surface.Get()), "IDCompositionVisual::SetContent");
        const bool exact = p.exactWidth > 0.0 && p.exactHeight > 0.0;
        const double px = exact ? p.exactX : p.x, py = exact ? p.exactY : p.y;
        const double pw = exact ? p.exactWidth : p.width, ph = exact ? p.exactHeight : p.height;
        const D2D_MATRIX_3X2_F matrix{{{static_cast<float>(pw / piece.width), 0.0f, 0.0f, static_cast<float>(ph / piece.height),
                                        static_cast<float>(px), static_cast<float>(py)}}};
        GLASSIER_HR(visual->SetTransform(matrix), "IDCompositionVisual::SetTransform");
        ComPtr<IDCompositionVisual3> visual3;
        GLASSIER_HR(target.visuals[i].As(&visual3), "IDCompositionVisual2::QueryInterface(IDCompositionVisual3)");
        GLASSIER_HR(visual3->SetOpacity(static_cast<float>(p.opacity)), "IDCompositionVisual3::SetOpacity");
        GLASSIER_HR(visual3->SetBitmapInterpolationMode(p.smooth ? DCOMPOSITION_BITMAP_INTERPOLATION_MODE_LINEAR
                                                                 : DCOMPOSITION_BITMAP_INTERPOLATION_MODE_INHERIT),
                    "SetBitmapInterpolationMode");
        if (p.cornerRadius > 0.0) {
            // The clip is in the piece's own pixels, before the stretch: radii divided by the stretch on each axis stay circular on
            // the screen.
            ComPtr<IDCompositionRectangleClip>& clip = target.clips[i];
            if (!clip) GLASSIER_HR(impl_->desktop->CreateRectangleClip(&clip), "IDCompositionDevice::CreateRectangleClip");
            const float rx = static_cast<float>(p.cornerRadius * piece.width / std::max(pw, 1.0));
            const float ry = static_cast<float>(p.cornerRadius * piece.height / std::max(ph, 1.0));
            GLASSIER_HR(clip->SetLeft(0.0f), "IDCompositionRectangleClip::SetLeft");
            GLASSIER_HR(clip->SetTop(0.0f), "IDCompositionRectangleClip::SetTop");
            GLASSIER_HR(clip->SetRight(static_cast<float>(piece.width)), "IDCompositionRectangleClip::SetRight");
            GLASSIER_HR(clip->SetBottom(static_cast<float>(piece.height)), "IDCompositionRectangleClip::SetBottom");
            GLASSIER_HR(clip->SetTopLeftRadiusX(rx), "SetTopLeftRadiusX");
            GLASSIER_HR(clip->SetTopLeftRadiusY(ry), "SetTopLeftRadiusY");
            GLASSIER_HR(clip->SetTopRightRadiusX(rx), "SetTopRightRadiusX");
            GLASSIER_HR(clip->SetTopRightRadiusY(ry), "SetTopRightRadiusY");
            GLASSIER_HR(clip->SetBottomLeftRadiusX(rx), "SetBottomLeftRadiusX");
            GLASSIER_HR(clip->SetBottomLeftRadiusY(ry), "SetBottomLeftRadiusY");
            GLASSIER_HR(clip->SetBottomRightRadiusX(rx), "SetBottomRightRadiusX");
            GLASSIER_HR(clip->SetBottomRightRadiusY(ry), "SetBottomRightRadiusY");
            GLASSIER_HR(visual->SetClip(clip.Get()), "IDCompositionVisual::SetClip");
        } else {
            GLASSIER_HR(visual->SetClip(static_cast<IDCompositionClip*>(nullptr)), "IDCompositionVisual::SetClip");
        }
    }
    target.shown = placed.size();
    target.placed = placed, target.surfaces = std::move(surfaces);
    return true;
}

//@own: the whole window scaled about a pivot and faded on its root visual; nearest-pixel sampling stays for a scale of 1, where a stretched piece must repeat its pixel, and a scaled window is sampled linearly, as a window server composites a transformed window; a blur above 0 is a Gaussian effect on the root, with soft edges (fading to transparent), the counterpart of a gaussianBlur filter without inputHardEdges
bool Compositor::SetRootEffect(int index, const RootEffect& effect, std::string* error) {
    impl_->changed = true;
    Impl::Target& target = impl_->targets[static_cast<std::size_t>(index)];
    const D2D_MATRIX_3X2_F matrix{{{static_cast<float>(effect.scaleX), 0.0f, 0.0f, static_cast<float>(effect.scaleY),
                                    static_cast<float>(effect.pivotX * (1.0 - effect.scaleX)), static_cast<float>(effect.pivotY * (1.0 - effect.scaleY))}}};
    GLASSIER_HR(target.root->SetTransform(matrix), "IDCompositionVisual::SetTransform");
    GLASSIER_HR(target.root3->SetOpacity(static_cast<float>(effect.opacity)), "IDCompositionVisual3::SetOpacity");
    const bool scaled = effect.scaleX != 1.0 || effect.scaleY != 1.0;
    GLASSIER_HR(target.root3->SetBitmapInterpolationMode(scaled ? DCOMPOSITION_BITMAP_INTERPOLATION_MODE_LINEAR : DCOMPOSITION_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR),
                "SetBitmapInterpolationMode");
    if (effect.blurDeviation > 0.0) {
        if (!target.blur) {
            GLASSIER_HR(impl_->dcomp->CreateGaussianBlurEffect(&target.blur), "IDCompositionDevice3::CreateGaussianBlurEffect");
            GLASSIER_HR(target.blur->SetBorderMode(D2D1_BORDER_MODE_SOFT), "IDCompositionGaussianBlurEffect::SetBorderMode");
        }
        GLASSIER_HR(target.blur->SetStandardDeviation(static_cast<float>(effect.blurDeviation)), "IDCompositionGaussianBlurEffect::SetStandardDeviation");
        if (!(target.effect.blurDeviation > 0.0)) GLASSIER_HR(target.root3->SetEffect(target.blur.Get()), "IDCompositionVisual3::SetEffect");
    } else if (target.effect.blurDeviation > 0.0) {
        GLASSIER_HR(target.root3->SetEffect(nullptr), "IDCompositionVisual3::SetEffect");
    }
    target.effect = effect;
    return true;
}

//@own: the effect last set, for a verification run
RootEffect Compositor::RootEffectOf(int index) const {
    return impl_->targets[static_cast<std::size_t>(index)].effect;
}

//@own: one commit for every window, then, unless the caller is paced by the compositor clock, the wait until the compositor has it
bool Compositor::Commit(std::string* error, bool wait) {
    if (!impl_->changed) return true;
    GLASSIER_HR(impl_->dcomp->Commit(), "IDCompositionDevice::Commit");
    impl_->changed = false;
    if (!wait) return true;
    Timing::BlockedScope waiting("commit.wait");
    GLASSIER_HR(impl_->dcomp->WaitForCommitCompletion(), "IDCompositionDevice::WaitForCommitCompletion");
    return true;
}

//@own: whether a Commit has anything to hand over
bool Compositor::Changed() const { return impl_->changed; }

//@own: the wait until the compositor has taken up the commits made so far
bool Compositor::WaitForCommits(std::string* error) {
    Timing::BlockedScope waiting("commit.wait");
    GLASSIER_HR(impl_->dcomp->WaitForCommitCompletion(), "IDCompositionDevice::WaitForCommitCompletion");
    return true;
}

//@own: the start of the compositor's next frame, so that what is handed over now is taken up by that frame; a clock that does not tick within 100 ms is not waited for further
void Compositor::WaitForClock() {
    Timing::BlockedScope waiting("clock.wait");
    DCompositionWaitForCompositorClock(0, nullptr, 100);
}

} // namespace Glassier::Platform
