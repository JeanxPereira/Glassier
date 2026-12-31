#pragma once

#include <GlassierApp/AppearancePhoto.h>

#include <Glassier/Asset/Locations.h>
#include <Glassier/Components/LayerParts.h>
#include <Glassier/Components/PosterLuminance.h>
#include <Glassier/Platform/ImageIo.h>
#include <Glassier/Render/Contents.h>
#include <Glassier/Render/Layer.h>
#include <Glassier/Types.h>

#include <algorithm>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>

namespace Glassier::App {

// The photographs the system has that a backdrop can show, by the names their catalog gives them: AppearancePreferencesFramework's four
// (AppearancePhoto.h) and the one its binary embeds, which comes decoded ahead of use from Assets/Extracted (EmbeddedPhoto.png).
inline constexpr const char* StagePhotoNames[] = {"apple-park", "architecture", "pond", "rainbow", "embedded"};
// Their captions in the pane.
inline constexpr const char* StagePhotoCaptions[] = {"Apple Park", "Architecture", "Pond", "Rainbow", "Embedded"};
// The name that stands for the person's own photograph.
inline constexpr const char* kStagePhotoFile = "file";
// A person's photograph is decoded no larger than this on its longest side (a bound of Glassier's, not Apple's: the backdrop covers a
// window, not a display).
inline constexpr int kStagePhotoLargest = 4096;

// Where a photograph lies on the backdrop: DesktopPicturePlacement's raw values (WallpaperFoundation sub_1BF717BFC), each a layer gravity
// (sub_1BF717A20): Crop aspect fill, Tile and FillScreen resize, Centered its own size in the middle, SizeToFit aspect fit.
enum class PhotoPlacement : std::uint8_t { Crop = 1, Tile = 2, Centered = 3, FillScreen = 4, SizeToFit = 5 };
// What lies behind a photograph that does not cover the backdrop: WallpaperColor.systemDesktopBackground (WallpaperTypes sub_1C6B781B8),
// generic RGB 65, 105, 170 taken as sRGB here, the same in either appearance.
inline constexpr Color kDesktopBackground{65 / 255.0f, 105 / 255.0f, 170 / 255.0f, 1.0f};

// Where a photograph comes from: a file of the person's when `file` is not empty, else a name of StagePhotoNames.
struct PhotoSource {
    std::string name;
    std::string file;
    bool operator==(const PhotoSource&) const = default;
};

//@own: a photograph's pixels, its longest side at most maxPixelSize (0: as it is): the person's file through the platform's decoders, Appearance settings' from their catalog, the one in its framework's binary from Assets/Extracted; empty when it cannot be read
inline Image LoadStagePhoto(const std::filesystem::path& appleDir, const PhotoSource& source, int maxPixelSize, std::string* error) {
    if (!source.file.empty())
        return LoadImageFile(std::filesystem::path(std::u8string(source.file.begin(), source.file.end())).wstring(), maxPixelSize > 0 ? maxPixelSize : kStagePhotoLargest, error);
    if (source.name != "embedded") return AppearancePhoto(appleDir, source.name, maxPixelSize, error);
    return LoadImageFile((Glassier::Asset::Extracted(appleDir) / "AppearancePreferencesFramework/EmbeddedPhoto.png").wstring(), maxPixelSize, error);
}

// A photograph behind a program's content, covering it whole.
class Photograph {
public:
    //@own: the picture of `source` under `appleDir`, white when it cannot be read, its luma kept when measured; made again when the source changes
    bool Prepare(Render::Context& context, const std::filesystem::path& appleDir, const PhotoSource& source, std::string* error) {
        if (contents_ && source == source_ && (!measured_ || luma_)) return true;
        std::string ignored;
        Image image = LoadStagePhoto(appleDir, source, 0, &ignored);
        if (image.width == 0) image = Image::Make(8, 8), std::ranges::fill(image.rgba, 1.0f);
        if (!contents_) contents_ = Render::Contents::Create(context);
        texture_ = contents_->Set(image, error);
        if (texture_ == nullptr) return false;
        width_ = image.width, height_ = image.height, source_ = source;
        luma_ = measured_ ? std::make_shared<const Components::LumaPlane>(Components::LumaOf(image)) : nullptr;
        layer_.SetContents(texture_, width_, height_);
        return true;
    }
    //@own: the rainbow, the picture the programs showed before a backdrop was chosen
    bool Prepare(Render::Context& context, const std::filesystem::path& appleDir, std::string* error) {
        return Prepare(context, appleDir, PhotoSource{"rainbow", {}}, error);
    }
    void Release() { layer_.SetContents(nullptr, 0, 0), contents_.reset(), texture_ = nullptr, luma_.reset(); }
    // Whether the picture's luma is kept, for a surface that measures what lies under it.
    void Measure(bool measured) { measured_ = measured; }
    const std::shared_ptr<const Components::LumaPlane>& Luma() const { return luma_; }

    //@own: the part of the picture that covers a body, its middle kept, the GPU sampling it: a new size uploads nothing
    void Cover(Size body) {
        constexpr double kMargin = 3.0;   // the picture fades out over its outermost pixels: they fall past the body
        const double fit = std::max(body.width / (width_ - 2.0 * kMargin), body.height / (height_ - 2.0 * kMargin));
        const Size whole{width_ * fit, height_ * fit};
        frame_ = {(body.width - whole.width) * 0.5, (body.height - whole.height) * 0.5, whole.width, whole.height};
        const double x = 0.5 * body.width / whole.width, y = 0.5 * body.height / whole.height;
        const double part[] = {0.5 - x, 0.5 - y, 0.5 + x, 0.5 + y};
        Components::SetLayerFrame(layer_, {0.0, 0.0, body.width, body.height});
        if (!std::ranges::equal(part, layer_.Fields().contentsRect)) layer_.SetContentsRect(part);
    }

    // Where the picture lies by a placement, as the layer's gravity puts it (WallpaperImageLayerProvider, WallpaperFoundation sub_1BF717A20):
    // aspect fill for Crop, resize for Tile and FillScreen (no repeat found for Tile), its own size at the display's scale in the middle for
    // Centered, aspect fit for SizeToFit.
    //@re D WallpaperFoundation sub_1BF717A20
    void Place(Size body, double scale, PhotoPlacement placement) {
        const double w = width_, h = height_;
        Rect frame{0.0, 0.0, body.width, body.height};
        switch (placement) {
        case PhotoPlacement::Tile:
        case PhotoPlacement::FillScreen: break;
        case PhotoPlacement::Centered: frame = {(body.width - w / scale) * 0.5, (body.height - h / scale) * 0.5, w / scale, h / scale}; break;
        case PhotoPlacement::SizeToFit: {
            const double k = std::min(body.width / w, body.height / h);
            frame = {(body.width - w * k) * 0.5, (body.height - h * k) * 0.5, w * k, h * k};
            break;
        }
        case PhotoPlacement::Crop: Cover(body); return;
        }
        frame_ = frame;
        Components::SetLayerFrame(layer_, frame);
        constexpr double whole[] = {0.0, 0.0, 1.0, 1.0};
        if (!std::ranges::equal(whole, layer_.Fields().contentsRect)) layer_.SetContentsRect(whole);
    }

    Render::Layer& Root() { return layer_; }
    Render::Texture* Texture() const { return texture_; }
    int Width() const { return width_; }
    int Height() const { return height_; }
    // Where the whole picture lies in the body, its parts that do not show too.
    const Rect& Frame() const { return frame_; }

private:
    std::unique_ptr<Render::Contents> contents_;
    Render::Texture* texture_ = nullptr;
    PhotoSource source_;
    int width_ = 0, height_ = 0;
    Rect frame_{};
    Render::Layer layer_;
    bool measured_ = false;
    std::shared_ptr<const Components::LumaPlane> luma_;
};

} // namespace Glassier::App
