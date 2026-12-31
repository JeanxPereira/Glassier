#include <Glassier/Components/Printing.h>

#include <Glassier/Asset/Locations.h>
#include <Glassier/Components/HostingView.h>
#include <Glassier/Components/LabelMeasure.h>
#include <Glassier/Components/LayerParts.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Render/GpuDevice.h>
#include <Glassier/Window/WindowRenderer.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <optional>
#include <thread>
#include <utility>

namespace Glassier::Components {

namespace {

//@own: a page over the whole of the paper's part
Runtime::Element Paged(Runtime::Element page) {
    constexpr double kWhole = std::numeric_limits<double>::infinity();
    return std::move(page).Frame(Runtime::FlexFrameOptions{.maxWidth = kWhole, .maxHeight = kWhole, .alignment = Runtime::Alignment::TopLeading()}).Background(Shape(ShapeKind::Rectangle, Color{1.0, 1.0, 1.0, 1.0}));
}

} // namespace

//@own: each page laid out in the paper's size and drawn by a renderer of its own
bool Print(Platform::Printer& printer, const PrintDocument& document, const std::shared_ptr<const ControlArt>& art, std::string* error) {
    const auto fail = [error](const char* why) {
        if (error != nullptr) *error = why;
        return false;
    };
    if (!document.pages) return fail("the document has no pages");
    if (!art) return fail("the view has no assets to draw the pages with");
    const std::filesystem::path& resources = art->Resources();
    const std::filesystem::path font = Asset::SystemFont(resources);
    const Size size = printer.Page();
    const double scale = printer.Scale();
    std::vector<Runtime::Element> pages = document.pages(size);
    if (pages.empty()) return fail("the document has no pages");
    const std::shared_ptr<Platform::GpuDevice> device = Platform::GpuDevice::Create(nullptr, error);
    const std::unique_ptr<Platform::WindowRenderer> renderer = device ? Platform::WindowRenderer::Create(device, error) : nullptr;
    if (!renderer || !renderer->Resize(static_cast<int>(std::lround(size.width * scale)), static_cast<int>(std::lround(size.height * scale)), error)) return false;
    renderer->SetDeviceScale(scale);
    HostingEnvironment environment;
    environment.appearance = Appearance::Light, environment.displayScale = scale;
    environment.measure = MakeSystemLabelMeasure(font, error, resources);
    if (!environment.measure || !printer.Begin(document.title, error)) return false;
    for (Runtime::Element& page : pages) {
        HostingView view(Paged(std::move(page)));
        const auto drawn = [&] {
            if (!view.PrepareLayers(renderer->Context(), font, resources, error)) return false;
            view.Layout(size, environment);
            view.UpdateLayers(renderer->Layers(), size, scale, std::nullopt);
            SetLayerFrame(view.Root(), {0.0, 0.0, size.width, size.height});
            renderer->Layers().SetRoot(&view.Root());
            renderer->Invalidate();
            Platform::WindowRenderer::Drawn how;
            Image picture;
            return renderer->Draw(0.0, &how, error) && renderer->Context().Wait(error) && renderer->ReadBack(picture, error) && printer.Add(picture, error);
        };
        const bool done = drawn();
        renderer->Layers().SetRoot(nullptr);
        view.ReleaseLayers();
        if (!done) return false;
    }
    return printer.End(error);
}

namespace {

// The printer the dialog answered; each answer is another, for one that was cancelled is one too.
struct Answered {
    std::uint64_t serial = 0;
    std::shared_ptr<Platform::Printer> printer;
    bool operator==(const Answered&) const = default;
};

// The view a document is printed from. The dialog blocks the thread it is on, so it has one of its own, and its answer comes back as a State's.
struct PrintingView {
    Runtime::Element content;
    Runtime::Binding<bool> shown;
    PrintDocument document;
    Runtime::State<Answered> answer = Answered{};
    Runtime::State<std::shared_ptr<bool>> open = std::make_shared<bool>(false);
    //@own: the content that opens the dialog when the binding asks for it, one at a time
    Runtime::Element body() const {
        return Runtime::Element(content)
            .OnChange(shown.Get(), [title = document.title, landscape = document.landscape, answer = answer, open = *open](const bool&, const bool& now) {
                if (!now || std::exchange(*open, true)) return;
                std::thread([title, landscape, answer, serial = answer->serial] {
                    std::string error;
                    std::shared_ptr<Platform::Printer> printer = Platform::Printer::Choose(title, landscape, &error);
                    if (!error.empty()) std::fprintf(stderr, "print dialog: %s\n", error.c_str());
                    answer = Answered{serial + 1, std::move(printer)};
                }).detach();
            }, true)
            .OnChange(*answer, [shown = shown, document = document, open = *open, art = Runtime::Env<ControlArtKey>()](const Answered&, const Answered& now) {
                *open = false;
                shown.Set(false);
                std::string error;
                const bool printed = now.printer && Print(*now.printer, document, art, &error);
                if (!error.empty()) std::fprintf(stderr, "print: %s\n", error.c_str());
                if (document.ended) document.ended(printed);
            });
    }
};

} // namespace

} // namespace Glassier::Components

namespace Glassier::Runtime {

//@own: see the header
Element Element::PrintDialog(Binding<bool> shown, Components::PrintDocument document) && {
    Element own = std::move(*this);
    return Element(Components::PrintingView{own, std::move(shown), std::move(document)}).Carrying(own);
}

} // namespace Glassier::Runtime
