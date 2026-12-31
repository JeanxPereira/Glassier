#include <Glassier/Components/ImageWell.h>

#include <Glassier/Components/Button.h>
#include <Glassier/Components/ControlArt.h>
#include <Glassier/Components/ControlParts.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/TextField.h>
#include <Glassier/Platform/ImageIo.h>
#include "Components/Primitives/PartLooks.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace Glassier::Components {

namespace {

using Picture_ = std::shared_ptr<const Image>;

// The bezel's outline in its picture: from 1 in, its corners 6.
constexpr double kEdge = 1.0, kCorner = 6.0;

//@own: an image as the program is given it, null for an empty one
Picture_ Given(Image image) { return image.width > 0 ? std::make_shared<const Image>(std::move(image)) : nullptr; }

class WellInput final : public Runtime::InputHandler {
public:
    //@own: a well's input
    WellInput(Runtime::Binding<Picture_> image, std::shared_ptr<const Clipboard> clipboard, int largest, bool enabled)
        : image_(std::move(image)), clipboard_(std::move(clipboard)), largest_(largest), enabled_(enabled) {}
    //@own: with full keyboard access Tab stops at it
    bool Focusable() const override { return enabled_; }
    //@own: a press on it gives it the keys
    bool FocusOnPress() const override { return enabled_; }
    //@own: the bezel's outline
    FocusShape Focus(Size size) const override { return {{kEdge, kEdge, size.width - 2.0 * kEdge, size.height - 2.0 * kEdge}, kCorner}; }

    //@re D AppKit -[NSImageView keyDown:]
    bool OnKey(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers) override {
        using Runtime::Key;
        if (!enabled_ || phase == Runtime::KeyPhase::Up || modifiers.option) return false;
        if (key == Key::Delete || key == Key::Backspace) return Clear();
        if (!modifiers.control || !clipboard_) return false;
        const Picture_ now = image_.Get();
        const bool copies = key == Key::C || key == Key::X;
        if (copies && now && clipboard_->writeImage && clipboard_->writeImage(*now)) return key == Key::X ? Clear() : true;
        if (key != Key::V || !clipboard_->readImage) return false;
        if (Picture_ pasted = Given(clipboard_->readImage(largest_))) return image_.Set(std::move(pasted)), true;
        return false;
    }

private:
    //@re D AppKit -[NSImageView delete:]
    bool Clear() {
        if (!image_.Get()) return false;
        return image_.Set(nullptr), true;
    }

    Runtime::Binding<Picture_> image_;
    std::shared_ptr<const Clipboard> clipboard_;
    int largest_;
    bool enabled_;
};

struct WellView {
    Runtime::Binding<Picture_> image;
    ImageWellOptions options;
    //@re D AppKit -[NSImageCell drawWithFrame:inView:]
    Runtime::Element body() {
        const bool enabled = Runtime::Env<IsEnabledKey>();
        const Picture_ now = image.Get();
        DrawnLeaf well{[now, enabled, scaling = options.scaling, art = Runtime::Env<ControlArtKey>(), appearance = Runtime::Env<AppearanceKey>()](const Runtime::DrawItem& item, Point origin, std::optional<double>, double scale, std::vector<ControlOverlay>& parts) {
            const Rect frame{origin.x + item.frame.x, origin.y + item.frame.y, item.frame.width, item.frame.height};
            const int pixels = scale >= 2.0 ? 2 : 1;
            if (const Picture_ bezel = art ? art->ImageWell(appearance, enabled, pixels) : nullptr) {
                ControlOverlay part;
                part.frame = frame, part.picture = bezel, part.pictureKey = KeyOf(bezel);
                const double width = bezel->width / pixels, height = bezel->height / pixels, corner = ImageWellInset;
                part.center = Rect{corner / width, corner / height, 1.0 - 2.0 * corner / width, 1.0 - 2.0 * corner / height};
                parts.push_back(std::move(part));
            }
            const Rect inside{frame.x + ImageWellInset, frame.y + ImageWellInset, frame.width - 2.0 * ImageWellInset, frame.height - 2.0 * ImageWellInset};
            if (!now || inside.width <= 0.0 || inside.height <= 0.0) return false;
            ControlOverlay part;
            part.frame = ImageFrame({static_cast<double>(now->width), static_cast<double>(now->height)}, inside, scaling);
            part.picture = now, part.pictureKey = KeyOf(now), part.clip = inside;
            part.opacity = enabled ? 1.0 : 0.5;
            parts.push_back(std::move(part));
            return false;
        }};
        const Size ideal = now ? Size{now->width + 2.0 * ImageWellInset, now->height + 2.0 * ImageWellInset} : Size{2.0 * ImageWellInset, 2.0 * ImageWellInset};
        Runtime::Element view = Drawn(std::move(well), [ideal](const Runtime::ProposedSize& p) { return Size{p.width.value_or(ideal.width), p.height.value_or(ideal.height)}; }, false)
            .Overlay(Area(std::make_shared<WellInput>(image, Runtime::Env<ClipboardKey>(), options.maxPixelSize, enabled)))
            .Accessibility({.role = Runtime::AccessibilityRole::Image});
        return std::move(view).DropsOf([enabled](const Runtime::Transfer& carried) { return enabled && carried.files.size() == 1; },
                                       [image = image, largest = options.maxPixelSize](const Runtime::Transfer& carried, Point) mutable {
                                           const std::string& file = carried.files.front();
                                           Picture_ dropped = Given(LoadImageFile(std::filesystem::path(std::u8string(file.begin(), file.end())).wstring(), largest, nullptr));
                                           return dropped ? (image.Set(std::move(dropped)), true) : false;
                                       });
    }
};

} // namespace

//@re D AppKit +[NSImageCell _imageRectForDrawingImageOfSize:inFrame:scaling:alignment:flipped:]
Rect ImageFrame(Size image, const Rect& in, ImageScaling scaling) {
    double across = 1.0, down = 1.0;
    if (image.width <= 0.0 || image.height <= 0.0) return {in.x, in.y, 0.0, 0.0};
    if (scaling != ImageScaling::None) across = in.width / image.width, down = in.height / image.height;
    if (scaling == ImageScaling::ProportionallyDown || scaling == ImageScaling::ProportionallyUpOrDown) across = down = std::min(across, down);
    if (scaling == ImageScaling::ProportionallyDown) across = down = std::min(across, 1.0);
    const Size drawn{image.width * across, image.height * down};
    return {std::round(in.x + (in.width - drawn.width) * 0.5), std::round(in.y + (in.height - drawn.height) * 0.5), drawn.width, drawn.height};
}

//@own: see the header
Runtime::Element ImageWell(Runtime::Binding<std::shared_ptr<const Image>> image, ImageWellOptions options) { return WellView{std::move(image), options}; }

} // namespace Glassier::Components
