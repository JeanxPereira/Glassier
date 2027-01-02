#include <GlassierApp/Dump.h>
#include <GlassierApp/Photograph.h>
#include <GlassierApp/TrafficLightsDriver.h>
#include <GlassierApp/WindowFrame.h>

#include <Glassier/Runtime/Touch.h>
#include <Glassier/Material/ContinuousCorner.h>
#include <Glassier/Render/GpuDevice.h>
#include <Glassier/Platform/ImageIo.h>
#include <Glassier/Window/WindowHost.h>
#include <Glassier/Runtime/Timing.h>
#include <Glassier/Window/Frame.h>
#include <Glassier/Window/WindowLayers.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <memory>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace Glassier::App {

namespace {

//@own: seconds on the steady clock
double Seconds() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

//@own: a key of the script by its name
std::optional<Runtime::Key> KeyNamed(const std::string& name) {
    using Runtime::Key;
    constexpr std::pair<const char*, Key> kKeys[] = {{"Down", Key::Down},     {"Up", Key::Up},   {"Left", Key::Left},   {"Right", Key::Right},        {"Escape", Key::Escape},
                                                     {"Return", Key::Return}, {"Tab", Key::Tab}, {"Space", Key::Space}, {"Backspace", Key::Backspace}, {"Comma", Key::Comma}, {"Home", Key::Home}, {"End", Key::End}, {"PageUp", Key::PageUp}, {"PageDown", Key::PageDown}, {"Delete", Key::Delete},
                                                     {"A", Key::A}, {"B", Key::B}, {"C", Key::C}, {"D", Key::D}, {"E", Key::E}, {"F", Key::F}, {"G", Key::G}, {"H", Key::H}, {"I", Key::I}, {"J", Key::J}, {"K", Key::K}, {"L", Key::L}, {"M", Key::M}, {"N", Key::N}, {"O", Key::O}, {"P", Key::P}, {"Q", Key::Q}, {"R", Key::R}, {"S", Key::S}, {"T", Key::T}, {"U", Key::U}, {"V", Key::V}, {"W", Key::W}, {"X", Key::X}, {"Y", Key::Y}, {"Z", Key::Z}};
    for (const auto& [text, key] : kKeys)
        if (name == text) return key;
    return std::nullopt;
}

//@own: the content under the window's own layers, for a picture without a window.
WindowContent Framed(WindowContent content, const std::filesystem::path& assets, Appearance lights, Window::TitlebarToolbar toolbar) {
    struct Frame {
        explicit Frame(const std::filesystem::path& resources) : assets(resources.wstring()) {}
        FrameAssets assets;
        TrafficLightsDriver lights{{}, {}};
        Render::Layer body;
        std::unique_ptr<Window::WindowLayers> layers;
    };
    const auto frame = std::make_shared<Frame>(assets);
    frame->lights.OnActivation(true);
    content.layers = [frame, lights, toolbar, draw = content.layers, titleBar = content.titleBar](Platform::WindowRenderer& renderer, Render::Layer&, Size body, double scale, Appearance appearance, std::string* why) {
        if (!frame->layers) {
            frame->layers = std::make_unique<Window::WindowLayers>(renderer.Context());
            frame->layers->Content().AddSublayer(&frame->body);
        }
        frame->lights.Frame(Seconds());
        Window::WindowLayerState state;
        state.sizePt = body, state.scale = scale, state.dark = appearance == Appearance::Dark, state.fullSizeContent = true, state.toolbar = toolbar;
        state.lightAssets = frame->assets.LightAssets(lights, scale, why, toolbar.utility);
        if (state.lightAssets == nullptr) return false;
        const auto paint = MapToPaint(frame->lights);
        state.lights = std::pair{paint.window, paint.buttons};
        frame->layers->Update(renderer.Layers(), state);
        Components::SetLayerFrame(frame->body, {0.0, 0.0, body.width, body.height});
        if (!draw(renderer, frame->body, body, scale, appearance, why)) return false;
        frame->layers->SetReveal(titleBar ? titleBar() : 1.0);
        return true;
    };
    content.released = [frame, released = content.released] {
        if (released) released();
        frame->layers.reset();
    };
    return content;
}

//@own: the picture at `png` cut to the window's corners, with its rim, over its shadow.
bool FramePicture(const std::filesystem::path& png, double scale, Appearance appearance, std::string* error) {
    Window::FrameLayers layers;
    layers.body = LoadPng(png.wstring(), error);
    Image& body = layers.body;
    if (body.width == 0) return false;
    const Platform::ShadowImage shadow = PaintShadow({.bodyWidthPx = body.width, .bodyHeightPx = body.height, .scale = scale, .active = true, .timeSeconds = 0.0}, appearance);
    if (shadow.shadow.width == 0) return *error = "the window's shadow was not painted", false;
    layers.shadow = shadow.shadow, layers.marginPx = shadow.marginPx;
    const std::vector<float> mask = Material::BodyMask(body.width, body.height, scale);
    const Image rim = shadow.borderWidthPt > 0.0 ? Material::CornerBorderImage(scale, shadow.borderWidthPt) : Image{};
    // The rim's corners are the image's, its edges the image's middle row and column.
    const auto from = [&](int at, int length) { return at < rim.width / 2 ? at : at >= length - rim.width / 2 ? rim.width - (length - at) : rim.width / 2; };
    for (int y = 0; y < body.height; ++y)
        for (int x = 0; x < body.width; ++x) {
            float* const pixel = &body.rgba[4 * (static_cast<std::size_t>(y) * static_cast<std::size_t>(body.width) + static_cast<std::size_t>(x))];
            if (rim.width > 0) {
                const std::size_t at = static_cast<std::size_t>(from(y, body.height)) * static_cast<std::size_t>(rim.width) + static_cast<std::size_t>(from(x, body.width));
                const float cover = rim.rgba[4 * at + 3] * static_cast<float>(shadow.borderAlpha), white = shadow.borderWhite ? cover : 0.0f;
                for (int c = 0; c < 3; ++c) pixel[c] = pixel[c] * (1.0f - cover) + white;
                pixel[3] = pixel[3] * (1.0f - cover) + cover;
            }
            const float inside = mask[static_cast<std::size_t>(y) * static_cast<std::size_t>(body.width) + static_cast<std::size_t>(x)];
            for (int c = 0; c < 4; ++c) pixel[c] *= inside;
        }
    return SavePng(Window::Flatten(layers), png.wstring()) || (*error = png.string() + " was not written", false);
}

//@own: --photo, else the rainbow
PhotoSource PhotoOf(const Arguments& arguments) {
    if (const auto file = arguments.Value("--photo")) return {{}, *file};
    return {"rainbow", {}};
}

} // namespace

//@own: the content's frames offscreen, the script's events between them, and the last frame's picture
int DumpContent(const Arguments& arguments, const std::filesystem::path& resources, WindowContent content, Size body, std::string_view program, const Window::TitlebarToolbar& toolbar) {
    arguments.UseLanguage(), arguments.UseInspector();
    std::string error;
    bool layered = false;   // the content has layers of the renderer's, to let go of before it
    const auto fail = [&] {
        if (layered && content.released) content.released();
        return ReportFailure(program, error), 1;
    };
    const bool framed = arguments.Has("--framed");
    if (framed) content = Framed(std::move(content), resources, arguments.Theme(), toolbar);
    const double scale = arguments.Value("--scale") ? std::stod(*arguments.Value("--scale")) : 1.0;
    if (arguments.Value("--width")) body.width = std::stod(*arguments.Value("--width"));
    if (arguments.Value("--height")) body.height = std::stod(*arguments.Value("--height"));
    auto device = Platform::GpuDevice::Create(nullptr, &error);
    auto renderer = device ? Platform::WindowRenderer::Create(device, &error) : nullptr;
    if (!renderer || !renderer->Resize(static_cast<int>(body.width * scale + 0.5), static_cast<int>(body.height * scale + 0.5), &error)) return fail();
    renderer->SetDeviceScale(scale);
    Photograph photo;
    Render::Layer root, parent;
    if (!photo.Prepare(renderer->Context(), resources, PhotoOf(arguments), &error)) return fail();
    renderer->Layers().SetRoot(&root);
    photo.Cover(body);
    if (content.active) content.active(true);
    std::vector<double> costs, wholes;   // of the content's layers, and with the drawing of them
    const double start = Seconds();
    const auto frame = [&] {
        Components::SetLayerFrame(root, {0.0, 0.0, body.width, body.height});
        Components::SetLayerFrame(parent, {0.0, 0.0, body.width, body.height});
        Render::Layer* const order[] = {&photo.Root(), &parent};
        Components::ArrangeSublayers(root, order);
        const double began = Seconds();
        layered = true;
        if (!content.layers(*renderer, parent, body, scale, arguments.Theme(), &error)) return false;
        costs.push_back(Seconds() - began);
        Platform::WindowRenderer::Drawn drawn;
        const bool drew = renderer->Draw(Seconds(), &drawn, &error);
        wholes.push_back(Seconds() - began);
        // A frame the display would have waited for.
        if (constexpr double kLate = 1.0 / 60.0; arguments.Has("--timing") && wholes.back() > kLate) std::fprintf(stderr, "late: %.1f ms at %.2f s, layers %.1f ms\n", wholes.back() * 1000.0, began - start, costs.back() * 1000.0);
        return drew;
    };
    const auto run = [&](double seconds) {
        for (const double end = Seconds() + seconds; Seconds() < end;) {
            if (!frame()) return false;
            std::this_thread::sleep_for(std::chrono::milliseconds(12));
        }
        return true;
    };
    using Type = Platform::PointerEvent::Type;
    Runtime::KeyModifiers held;   // from a "hold" to the next
    const auto pointer = [&](Type type, double x, double y, int button = 0, int clicks = 1) {
        Platform::PointerEvent event{};
        event.type = type, event.position = {x, y}, event.button = button, event.clicks = clicks, event.modifiers = held;
        if (content.pointer) content.pointer(event);
    };
    if (!run(0.5)) return fail();
    std::istringstream script(arguments.Value("--do").value_or(""));
    for (std::string step; std::getline(script, step, ';');) {
        std::istringstream words(step);
        std::string verb;
        double x = 0.0, y = 0.0;
        if (!(words >> verb)) continue;
        double wait = 0.05;
        if (verb == "wait") {
            words >> wait;
        } else if (verb == "text") {
            std::string text;
            std::getline(words >> std::ws, text);
            if (content.text) content.text(text);
        } else if (verb == "hold") {
            held = {};
            for (std::string name; words >> name;) held.control |= name == "Control", held.shift |= name == "Shift", held.option |= name == "Option";
        } else if (verb == "key") {
            std::string name;
            words >> name;
            Runtime::KeyModifiers with = held;
            if (name.starts_with("Control+")) with.control = true, name.erase(0, 8);
            if (name.starts_with("Shift+")) with.shift = true, name.erase(0, 6);
            if (name.starts_with("Option+")) with.option = true, name.erase(0, 7);
            const std::optional<Runtime::Key> key = KeyNamed(name);
            if (!key) return error = "--do: no key " + name, fail();
            if (content.key) content.key(*key, Runtime::KeyPhase::Down, with), content.key(*key, Runtime::KeyPhase::Up, with);
        } else if (words >> x >> y) {
            if (verb == "wheel") {
                Platform::ScrollEvent event;
                event.position = {x, y}, event.modifiers = held;
                words >> event.lines >> event.linesX;
                if (content.scroll) content.scroll(event);
            } else if (verb == "pan" || verb == "panhold") {
                // Two fingers: how far they go across and down, over how long, and lifted at the end or left there.
                double across = 0.0, down = 0.0, lasts = 0.2;
                words >> across >> down >> lasts;
                const int steps = std::max(1, static_cast<int>(lasts / 0.016));
                Platform::ScrollEvent event;
                event.position = {x, y}, event.phase = Platform::ScrollPhase::Began;
                if (content.scroll) content.scroll(event);
                event.phase = Platform::ScrollPhase::Changed, event.pointsX = across / steps, event.points = down / steps;
                for (int i = 0; i < steps; ++i) {
                    if (content.scroll) content.scroll(event);
                    if (!run(0.016)) return fail();
                }
                event.phase = Platform::ScrollPhase::Ended, event.pointsX = event.points = 0.0;
                if (verb == "pan" && content.scroll) content.scroll(event);
            } else if (verb == "finger") {
                // One on a screen: how far it goes across and down, over how long (Runtime/Touch.h).
                double across = 0.0, down = 0.0, lasts = 0.1;
                words >> across >> down >> lasts;
                Runtime::TouchRouter fingers({content.touch,
                                              [&](Runtime::PointerPhase phase, Point at, int clicks, Runtime::KeyModifiers) {
                                                  using Phase = Runtime::PointerPhase;
                                                  pointer(phase == Phase::Down ? Type::Down : phase == Phase::Up ? Type::Up : phase == Phase::Leave ? Type::Leave : phase == Phase::Cancel ? Type::Cancel : Type::Move, at.x, at.y, 0, clicks);
                                              },
                                              [&](Point at, Runtime::KeyModifiers) { pointer(Type::Down, at.x, at.y, 1), pointer(Type::Up, at.x, at.y, 1); },
                                              content.scroll ? content.scroll : [](const Platform::ScrollEvent&) {}, content.transform});
                const double from = Seconds();
                fingers.Touch({0, Runtime::TouchPhase::Began, {x, y}, from, held});
                for (double part = 0.0; part < 1.0;) {
                    if (!run(0.008)) return fail();
                    const double now = Seconds();
                    part = std::min((now - from) / lasts, 1.0);
                    fingers.Step(now);
                    fingers.Touch({0, Runtime::TouchPhase::Moved, {x + across * part, y + down * part}, now, held});
                }
                fingers.Touch({0, Runtime::TouchPhase::Ended, {x + across, y + down}, Seconds(), held});
            } else if (verb == "double") {
                pointer(Type::Move, x, y);
                for (int click = 1; click <= 2; ++click) pointer(Type::Down, x, y, 0, click), pointer(Type::Up, x, y, 0, click);
            } else if (verb == "menu") {
                pointer(Type::Move, x, y), pointer(Type::Down, x, y, 1), pointer(Type::Up, x, y, 1);
            } else if (verb == "drop") {
                std::string file;
                std::getline(words >> std::ws, file);
                for (const Platform::DropPhase phase : {Platform::DropPhase::Enter, Platform::DropPhase::Over, Platform::DropPhase::Drop})
                    if (!content.transfer || content.transfer(phase, {x, y}, {.text = {}, .files = {file}, .value = {}}) == Runtime::DropOperation::None)
                        if (content.drop) content.drop(phase, {x, y}, {file}, {});
            } else if (verb == "move" || verb == "down" || verb == "up" || verb == "press") {
                if (verb != "down" && verb != "up") pointer(Type::Move, x, y);
                if (verb == "down" || verb == "press") pointer(Type::Down, x, y);
                if (verb == "press" && !frame()) return fail();
                if (verb == "up" || verb == "press") pointer(Type::Up, x, y);
            } else {
                return error = "--do: no step " + verb, fail();
            }
        } else {
            return error = "--do: " + step, fail();
        }
        if (!run(wait)) return fail();
    }
    if (!run(arguments.Value("--settle") ? std::stod(*arguments.Value("--settle")) : 1.5)) return fail();
    if (arguments.Has("--timing")) {
        std::ranges::sort(wholes);
        std::fprintf(stderr, "frames: %zu, half within %.2f ms, 99 of 100 within %.2f ms, the worst %.2f ms\n", wholes.size(), wholes[wholes.size() / 2] * 1000.0, wholes[wholes.size() * 99 / 100] * 1000.0, wholes.back() * 1000.0);
        Timing::PrintTable(stderr);
        costs.clear();
        for (int i = 0; i < 120; ++i)
            if (!frame()) return fail();
        double sum = 0.0;
        for (const double cost : costs) sum += cost;
        std::fprintf(stderr, "layers: %.4f ms a frame\n", sum * 1000.0 / static_cast<double>(costs.size()));
    }
    Image image;
    const bool written = renderer->Context().Wait(&error) && renderer->ReadBack(image, &error) && SavePng(image, std::filesystem::path(*arguments.Value("--dump")).wstring());
    if (content.released) content.released();
    layered = false;
    photo.Release();
    return written && (!framed || FramePicture(*arguments.Value("--dump"), scale, arguments.Theme(), &error)) ? 0 : fail();
}

} // namespace Glassier::App
