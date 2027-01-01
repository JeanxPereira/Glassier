#include "Icon/PaintSteps.h"

#include <Glassier/Icon/IconRendering.h>
#include <Glassier/Render/Frame.h>
#include <Glassier/Render/Kernel.h>

#include <GlassierKernels.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <mutex>
#include <utility>

namespace Glassier::Icon {

namespace {

enum ComposeStep : std::uint32_t { kFill, kBlend, kMask, kTranslucency, kShadow, kRefract, kLight, kGlow, kTint, kStack, kBehind, kFinish };

constexpr std::array<std::size_t, 4> kBound{3, 2, 6, 5};
constexpr std::array<std::uint32_t, 4> kConstants{96, 20, 20, 28};

//@own: the painter's kernels, registered by the first icon drawn: other programs do not carry them
const std::array<Render::KernelId, 4>& Kernels() {
    static const std::array<Render::KernelId, 4> ids = [] {
        static constexpr std::array<Render::KernelBinding, 6> kBindings{{{0, Render::BindingKind::StorageBuffer, false, Render::BindingResource::Storage},
                                                                         {1, Render::BindingKind::StorageBuffer, false, Render::BindingResource::Storage},
                                                                         {2, Render::BindingKind::StorageBuffer, false, Render::BindingResource::Storage},
                                                                         {3, Render::BindingKind::StorageBuffer, false, Render::BindingResource::Storage},
                                                                         {4, Render::BindingKind::StorageBuffer, false, Render::BindingResource::Storage},
                                                                         {5, Render::BindingKind::StorageBuffer, false, Render::BindingResource::Storage}}};
        const auto add = [](std::string_view name, std::span<const std::uint32_t> code, std::size_t i) {
            Render::Kernel kernel;
            kernel.name = name, kernel.compute = code, kernel.bindings = std::span(kBindings).first(kBound[i]), kernel.constantBytes = kConstants[i];
            return Render::KernelRegistry::Register(kernel);
        };
        return std::array{add("IconArt", Glassier::Kernels::IconArtComp(), 0), add("IconBlur", Glassier::Kernels::IconBlurComp(), 1),
                          add("IconField", Glassier::Kernels::IconFieldComp(), 2), add("IconCompose", Glassier::Kernels::IconComposeComp(), 3)};
    }();
    return ids;
}

//@own: a float's bits, as a push constant
std::uint32_t Bits(double value) { return std::bit_cast<std::uint32_t>(static_cast<float>(value)); }

//@own: how many workgroups of sixteen cover a length
std::uint32_t Groups(int length) { return static_cast<std::uint32_t>((length + 15) / 16); }

} // namespace

//@own: the image goes with the holder
PaintSteps::Sheet::Sheet(Sheet&& other) noexcept : of_(std::exchange(other.of_, nullptr)), at_(other.at_) {}

//@own: the same, the one held before given back
PaintSteps::Sheet& PaintSteps::Sheet::operator=(Sheet&& other) noexcept {
    std::swap(of_, other.of_), std::swap(at_, other.at_);
    return *this;
}

//@own: given back
PaintSteps::Sheet::~Sheet() {
    if (of_) of_->free_.push_back(at_);
}

//@own: an image no step after this uses, or one more
PaintSteps::Sheet PaintSteps::Take() {
    if (free_.empty()) return {this, sheets_++};
    const int at = free_.back();
    free_.pop_back();
    return {this, at};
}

//@own: an empty image
PaintSteps::Sheet PaintSteps::Clear() {
    Sheet sheet = Take();
    Fill(sheet, {});
    return sheet;
}

//@own: rows of numbers, and where they begin
std::uint32_t PaintSteps::Add(std::span<const Row> rows) {
    const auto first = static_cast<std::uint32_t>(rows_.size());
    rows_.insert(rows_.end(), rows.begin(), rows.end());
    return first;
}

//@own: a step of IconCompose over the whole image
void PaintSteps::AddCompose(const Compose& c, int to, int from, int field, int finished) {
    Step step{.kernel = Kernel::Compose, .bound = {to, from, field, kRows, finished, kRows}, .across = Groups(side_), .down = Groups(side_)};
    step.constants = {c.step, static_cast<std::uint32_t>(side_), c.first, c.count, c.mode, c.flags, Bits(c.opacity)};
    steps_.push_back(step);
}

//@own: one colour everywhere
void PaintSteps::Fill(const Sheet& to, Color c) {
    const Row row{c.r, c.g, c.b, c.a};
    AddCompose({.step = kFill, .first = Add({&row, 1})}, to.At());
}

//@own: a shape, over the pixels its outline is in
void PaintSteps::Shape(const Sheet& to, std::span<const Row> lines, bool evenOdd, const Paint& paint, double opacity) {
    float left = 1e9f, top = 1e9f, right = -1e9f, bottom = -1e9f;
    for (const Row& line : lines)
        left = std::min({left, line[0], line[2]}), right = std::max({right, line[0], line[2]}), top = std::min({top, line[1], line[3]}), bottom = std::max({bottom, line[1], line[3]});
    const float most = static_cast<float>(side_);
    if (lines.empty() || !(right > 0) || !(bottom > 0) || !(left < most) || !(top < most) || !(opacity > 0)) return;
    const int x = static_cast<int>(std::max(0.0f, std::floor(left))), y = static_cast<int>(std::max(0.0f, std::floor(top)));
    const int x1 = static_cast<int>(std::min(most, std::ceil(right))), y1 = static_cast<int>(std::min(most, std::ceil(bottom)));
    if (x1 <= x || y1 <= y) return;
    Step step{.kernel = Kernel::Art, .picture = paint.picture, .across = Groups(x1 - x), .down = Groups(y1 - y)};
    step.bound[0] = to.At();
    if (paint.kind == Paint::Picture) step.bound[2] = kPicture;
    const auto side = static_cast<std::uint32_t>(side_);
    step.constants = {static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(y), side, side, Add(lines), static_cast<std::uint32_t>(lines.size()), evenOdd ? 1u : 0u, paint.kind,
                      Bits(paint.color.r), Bits(paint.color.g), Bits(paint.color.b), Bits(paint.color.a),
                      Bits(paint.across[0]), Bits(paint.across[1]), Bits(paint.across[2]), 0,
                      Bits(paint.down[0]), Bits(paint.down[1]), Bits(paint.down[2]), 0,
                      paint.ramp, paint.pieces, paint.spread, Bits(opacity)};
    steps_.push_back(step);
}

//@own: an image over another, or its shape alone
void PaintSteps::Blend(const Sheet& to, const Sheet& from, IconBlend mode, double opacity, bool alphaAlone) {
    AddCompose({.step = kBlend, .mode = static_cast<std::uint32_t>(mode), .flags = alphaAlone ? 8u : 0u, .opacity = opacity}, to.At(), from.At());
}

//@own: the same of a clear icon, whose colours are how it lights what is behind it
void PaintSteps::BlendClear(const Sheet& to, const Sheet& from, IconBlend mode, double opacity) {
    AddCompose({.step = kBlend, .mode = static_cast<std::uint32_t>(mode), .flags = 1, .opacity = opacity}, to.At(), from.At());
}

//@own: the same from another place, within a third image's shape when there is one
void PaintSteps::BlendMoved(const Sheet& to, const Sheet& from, IconBlend mode, double opacity, Point by, const Sheet* within) {
    const Row row{static_cast<float>(by.x), static_cast<float>(by.y)};
    AddCompose({.step = kBlend, .first = Add({&row, 1}), .mode = static_cast<std::uint32_t>(mode), .flags = within ? 6u : 2u, .opacity = opacity}, to.At(), from.At(), within ? within->At() : kRows);
}

//@own: what a mask leaves of an image
void PaintSteps::Mask(const Sheet& to, const Sheet* by, bool luminance, const std::array<Point, 2>* within) {
    Compose compose{.step = kMask, .mode = by ? (luminance ? 1u : 0u) : 2u};
    if (within) {
        const Row row{static_cast<float>((*within)[0].x), static_cast<float>((*within)[0].y), static_cast<float>((*within)[1].x), static_cast<float>((*within)[1].y)};
        compose.first = Add({&row, 1}), compose.count = 1;
    }
    AddCompose(compose, to.At(), by ? by->At() : kRows);
}

//@own: a Gaussian, one way after the other
void PaintSteps::Blur(const Sheet& to, const Sheet& from, double sigma, int reach, bool held) {
    const Sheet between = Take();
    for (const std::uint32_t columns : {0u, 1u}) {
        Step step{.kernel = Kernel::Blur, .across = Groups(side_), .down = Groups(side_)};
        step.bound[0] = columns ? between.At() : from.At(), step.bound[1] = columns ? to.At() : between.At();
        step.constants = {static_cast<std::uint32_t>(side_), columns, static_cast<std::uint32_t>(reach), Bits(1.0 / (2.0 * sigma * sigma)), held ? 1u : 0u};
        steps_.push_back(step);
    }
}

//@own: the nearest of the pixels a step of IconField marks, at every pixel
PaintSteps::Sheet PaintSteps::Nearest(const Sheet& of, Sheet& steps, std::uint32_t first) {
    if (!table_) {
        std::array<Row, 64> rows;
        const std::span<const float, 256> table = DistanceTable();
        for (std::size_t i = 0; i < table.size(); ++i) rows[i / 4][i % 4] = table[i];
        table_ = Add(rows);
    }
    Sheet to = Take(), from = Take();
    const auto add = [&](std::uint32_t kind, int jump) {
        Step step{.kernel = Kernel::Field, .bound = {of.At(), steps.At(), from.At(), to.At(), kRows, kRows}, .across = Groups(side_ + 2), .down = Groups(side_ + 2)};
        step.constants = {kind, static_cast<std::uint32_t>(side_), static_cast<std::uint32_t>(jump), *table_, 0};
        steps_.push_back(step);
        std::swap(to, from);
    };
    add(first, 0);
    for (int jump = static_cast<int>(std::bit_floor(static_cast<unsigned>(side_ + 1))); jump >= 1; jump /= 2) add(2, jump);
    add(2, 1);
    return from;
}

//@own: the distance and the way out, of the nearest edge
PaintSteps::Sheet PaintSteps::Field(const Sheet& of) {
    Sheet steps = Take();
    const Sheet nearest = Nearest(of, steps, 0);
    Sheet out = Take();
    Step step{.kernel = Kernel::Field, .bound = {of.At(), steps.At(), nearest.At(), kRows, out.At(), kRows}, .across = Groups(side_), .down = Groups(side_)};
    step.constants = {3, static_cast<std::uint32_t>(side_), 0, *table_, 0};
    steps_.push_back(step);
    return out;
}

//@own: how much of each pixel is within the ring, by the nearest pixel that is not covered
PaintSteps::Sheet PaintSteps::Ring(const Sheet& of, double ring) {
    Sheet steps = Take();
    const Sheet nearest = Nearest(of, steps, 1);
    Sheet out = Take();
    Step step{.kernel = Kernel::Field, .bound = {of.At(), steps.At(), nearest.At(), kRows, out.At(), kRows}, .across = Groups(side_), .down = Groups(side_)};
    step.constants = {4, static_cast<std::uint32_t>(side_), 0, *table_, Bits(ring)};
    steps_.push_back(step);
    return out;
}

//@own: an upper layer's field over the lower ones'
void PaintSteps::Stack(const Sheet& lower, const Sheet& upper, double reach, bool deeper) {
    AddCompose({.step = kStack, .flags = deeper ? 1u : 0u, .opacity = reach + 1.0}, lower.At(), upper.At());
}

//@own: the glass's opacity from top to bottom
void PaintSteps::Translucency(const Sheet& to, const Sheet& field, std::span<const Row> rows, std::uint32_t pieces) {
    AddCompose({.step = kTranslucency, .first = Add(rows), .count = pieces, .mode = pieces != 0 ? 0u : 1u}, to.At(), kRows, field.At());
}

//@own: what of an image casts its shadow
void PaintSteps::Shadow(const Sheet& to, const Sheet& of, const Sheet* ring, bool black, double brightness) {
    AddCompose({.step = kShadow, .mode = black ? 1u : 0u, .flags = ring ? 1u : 0u, .opacity = brightness}, to.At(), of.At(), ring ? ring->At() : kRows);
}

//@own: what is seen through the glass, within its edge
void PaintSteps::Behind(const Sheet& to, const Sheet& seen, const Sheet& field) { AddCompose({.step = kBehind}, to.At(), seen.At(), field.At()); }

//@own: what was there before, where the shape is not
void PaintSteps::Outside(const Sheet& to, const Sheet& before, const Sheet& shape) { AddCompose({.step = kBehind, .mode = 1}, to.At(), before.At(), shape.At()); }

//@own: what is behind the glass, moved by its slope
void PaintSteps::Refract(const Sheet& to, const Sheet& field, double height, double scale) {
    const Sheet before = Take();
    Fill(before, {});
    Blend(before, to, IconBlend::Normal, 1.0);
    const Row row{static_cast<float>(height), static_cast<float>(scale)};
    AddCompose({.step = kRefract, .first = Add({&row, 1})}, to.At(), before.At(), field.At());
}

//@own: lights along an edge, four rows each
void PaintSteps::Light(const Sheet& to, const Sheet& field, std::span<const Row> lights, bool plate, bool movesColor) {
    if (lights.empty()) return;
    AddCompose({.step = kLight, .first = Add(lights), .count = static_cast<std::uint32_t>(lights.size() / 4), .flags = (plate ? 1u : 0u) | (movesColor ? 2u : 0u)}, to.At(), kRows, field.At());
}

//@own: 26's light inside the glass
void PaintSteps::Glow(const Sheet& to, const Sheet& field, const Row& glow, const Row& within) {
    const std::array rows{glow, within};
    AddCompose({.step = kGlow, .first = Add(rows)}, to.At(), kRows, field.At());
}

//@own: the dark tinted look's one colour
void PaintSteps::Tint(const Sheet& to, Color tint) {
    const Row row{tint.r, tint.g, tint.b, tint.a};
    AddCompose({.step = kTint, .first = Add({&row, 1})}, to.At());
}

//@own: the last step
void PaintSteps::Finish(const Sheet& icon, const Sheet* plate, Over over, Color behind, Color glass) {
    const std::array rows{Row{behind.r, behind.g, behind.b, 1}, Row{glass.r, glass.g, glass.b, 1}};
    const Sheet out = Take();
    finished_ = out.At();
    AddCompose({.step = kFinish, .first = Add(rows), .mode = static_cast<std::uint32_t>(over)}, icon.At(), kRows, plate ? plate->At() : kRows, finished_);
}

//@own: the steps in one frame, waited for, and its pixels
bool PaintSteps::Run(Render::Context& context, std::vector<std::uint8_t>& rgba, std::string* error) {
    const auto fails = [&](const char* why) {
        if (error && error->empty()) *error = why;
        return false;
    };
    if (finished_ < 0 || rows_.empty()) return fails("The icon has no last step");
    const std::array<Render::KernelId, 4>& kernels = Kernels();
    const std::uint64_t grid = static_cast<std::uint64_t>(side_ + 2) * static_cast<std::uint64_t>(side_ + 2) * 8, each = (grid + 255) & ~std::uint64_t{255};
    const std::uint64_t pixels = static_cast<std::uint64_t>(side_) * static_cast<std::uint64_t>(side_) * 4, rowBytes = rows_.size() * sizeof(Row);
    Render::Frame* frame = context.BeginFrame(error);
    if (!frame) return false;
    const auto sheets = frame->Allocate(Render::Arena::Scratch, each * static_cast<std::uint64_t>(sheets_), 256), rows = frame->Allocate(Render::Arena::Scratch, rowBytes, 256);
    const auto staged = frame->Allocate(Render::Arena::Staging, rowBytes, 16), read = frame->Allocate(Render::Arena::Read, pixels, 16);
    bool done = sheets && rows && staged && read;
    if (done) std::memcpy(frame->Bytes(*staged).data(), rows_.data(), rowBytes), done = frame->CopyBuffer(*staged, *rows);
    const auto sheet = [&](int at) {
        Render::BufferRange range = *sheets;
        range.offset += each * static_cast<std::uint64_t>(at), range.size = grid;
        return range;
    };
    for (const Step& step : steps_) {
        if (!done) break;
        const auto kernel = static_cast<std::size_t>(step.kernel);
        std::array<Render::BufferRange, 6> bound;
        for (std::size_t i = 0; i < kBound[kernel]; ++i) bound[i] = step.bound[i] == kRows ? *rows : step.bound[i] == kPicture ? step.picture : sheet(step.bound[i]);
        done = frame->Dispatch(kernels[kernel], std::span(bound).first(kBound[kernel]), std::as_bytes(std::span(step.constants)).first(kConstants[kernel]), step.across, step.down);
    }
    if (done) {
        Render::BufferRange finished = sheet(finished_);
        finished.size = pixels;
        done = frame->CopyBuffer(finished, *read);
    }
    std::string why;
    if (!context.EndFrame(Render::FrameEnd::Wait, &why) || !done) return fails(why.empty() ? "The icon's images could not be made" : why.c_str());
    const std::span<const std::byte> bytes = context.Read(*read);
    if (bytes.size() < pixels) return fails("The icon's pixels could not be read");
    rgba.resize(pixels);
    std::memcpy(rgba.data(), bytes.data(), pixels);
    context.Collect();
    return true;
}

} // namespace Glassier::Icon
