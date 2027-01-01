#pragma once

#include <Glassier/Components/HostingView.h>
#include <Glassier/Runtime/Inspect.h>
#include <Glassier/Runtime/Input.h>
#include <Glassier/Types.h>
#include <Glassier/Window/WindowHost.h>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// What a program shows of its own layout while it is made, run with --inspect or with GLASSIER_INSPECT set: the warnings of each window on stderr
// (and to a debugger), and over the window, from Control-Shift-I on, the frames of its views, their numbers and a way to change them.
namespace Glassier::App {

class ViewInspector {
public:
    // A tree of views of the window, and its corner in the body.
    struct Tree {
        Components::HostingView* view = nullptr;
        Point corner{};
    };
    // For the windows of the process, before the first one; `shown`: over each from the start.
    static void Enable(bool shown);
    static bool Enabled();

    // Control-Shift-I, and while it shows, the keys that go through the tree and change a number. True when it took the key.
    bool Key(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers);
    // While it shows: the view under the pointer, and a press that picks it, which the window does not get (true).
    bool Pointer(const Platform::PointerEvent& event);
    bool Shows() const { return shown_; }

    // The trees as they were laid out for this frame, the back one first, and what it draws over them.
    bool Update(Platform::WindowRenderer& renderer, const std::vector<Tree>& trees, Size body, double scale, double now, const Components::HostingEnvironment& environment,
                const std::filesystem::path& font, const std::filesystem::path& resources, std::string* error);
    Render::Layer& Root() { return drawn_.Root(); }
    // Before a tree goes away: none of its views is held until the next frame.
    void Forget() { seen_.clear(); }
    void Release() { Forget(), drawn_.ReleaseLayers(); }

private:
    struct Seen {
        Components::HostingView* view = nullptr;
        std::vector<Runtime::LaidView> views;   // in the body
        std::vector<Runtime::LayoutWarning> warnings;
    };
    struct Picked {
        Components::HostingView* view = nullptr;
        std::uint64_t node = 0;
        bool operator==(const Picked&) const = default;
    };
    std::optional<std::pair<std::size_t, std::size_t>> Find(const std::optional<Picked>& picked) const;
    std::optional<Picked> At(Point point) const;
    void Change(double by);
    Runtime::Element Picture(Size body) const;
    Runtime::Element Panel(Size body) const;

    bool shown_ = false, started_ = false, pressing_ = false;
    std::vector<Seen> seen_;
    std::optional<Picked> over_, picked_;
    std::size_t amount_ = 0;
    Point pointer_{};
    Components::HostingView drawn_{Runtime::Spacer()};
};

} // namespace Glassier::App
