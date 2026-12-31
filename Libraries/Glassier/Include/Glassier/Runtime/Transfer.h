#pragma once

#include <Glassier/Runtime/DrawTransform.h>
#include <Glassier/Types.h>

#include <any>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

// What a drag carries from one view to another, or to another program (SwiftUI's Transferable; Notes\SwiftUI\ContextMenuDragDrop26B131.md).
namespace Glassier::Runtime {

// Several views that are dragged as one, those of a list or a grid: whose they are, and their numbers there.
struct DragGroup {
    const void* owner = nullptr;
    std::vector<std::size_t> items = {};
    bool stacked = false;   // the picture's: each under the one before, down and to the side, and not in a heap
};

struct Transfer {
    std::optional<std::string> text = {};    // UTF-8
    std::vector<std::string> files = {};     // their paths, UTF-8
    std::any value = {};                     // the program's own, which stays inside it
    DragGroup group = {};                    // its picture has the views of these too
    bool slidesBack = true;                  // the picture goes back to where it came from when nobody takes it
    std::function<void(bool released)> ended = {};   // told in the program that began it once the drag is over: let go of, wherever that was, or given up
    bool Empty() const { return !text && files.empty() && !value.has_value(); }
};

enum class DropPhase : std::uint8_t { Enter, Over, Leave, Drop };
// NSDragOperation's, as far as one is offered. A move is only of what stays inside the program: what another one is given is a copy.
enum class DropOperation : std::uint8_t { None, Copy, Move };

// DropDelegate, of onDrop(of:delegate:): a view that follows a drag while it is over it, and says each time what letting go would do. Points are
// in the view.
struct DropDelegate {
    std::function<bool(const Transfer&)> accepts;                                   // validateDrop(info:)
    std::function<bool(const Transfer&, Point)> dropped;                            // performDrop(info:): false when it was of no use
    std::function<DropOperation(const Transfer&, Point)> updated = {};              // dropUpdated(info:); without one, a copy
    std::function<void(bool)> targeted = {};                                        // dropEntered(info:), and dropExited(info:) or the drop
};

// A drag that has begun over a view: a press on a draggable one moved.
struct DragLift {
    std::uint64_t node = 0;                         // the view's modifier
    Rect frame{};                                   // the view, in the body's points
    std::optional<DrawTransform> transform = {};    // its scales and turns, which the frame is without
    Point pressed{};                                // where the press was, in the body
    std::function<Transfer()> carries;
};

//@own: a value as a drag carries it: a text, a file, or the program's own
template <class T>
Transfer Carrying(T value) {
    Transfer out;
    if constexpr (std::convertible_to<T, std::string>) out.text = std::string(std::move(value));
    else if constexpr (std::same_as<T, std::filesystem::path>) {
        const std::u8string path = value.u8string();
        out.files.emplace_back(path.begin(), path.end());
    } else out.value = std::move(value);
    return out;
}

//@own: whether a drag carries values of a type
template <class T>
bool Carries(const Transfer& transfer) {
    if constexpr (std::same_as<T, std::string>) return transfer.text.has_value();
    else if constexpr (std::same_as<T, std::filesystem::path>) return !transfer.files.empty();
    else return std::any_cast<T>(&transfer.value) != nullptr;
}

//@own: a drag's values of a type
template <class T>
std::vector<T> Carried(const Transfer& transfer) {
    std::vector<T> out;
    if constexpr (std::same_as<T, std::string>) {
        if (transfer.text) out.push_back(*transfer.text);
    } else if constexpr (std::same_as<T, std::filesystem::path>) {
        for (const std::string& file : transfer.files) out.emplace_back(std::u8string(file.begin(), file.end()));
    } else if (const T* value = std::any_cast<T>(&transfer.value)) out.push_back(*value);
    return out;
}

} // namespace Glassier::Runtime
