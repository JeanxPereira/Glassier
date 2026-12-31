#pragma once

#include <Glassier/Components/TextField.h>
#include <Glassier/Components/WindowActions.h>
#include <Glassier/Runtime/TextEditor.h>
#include <Glassier/Runtime/View.h>

#include "../Primitives/TextBlockDrawing.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>

// What the texts under textSelection(.enabled) share, whether all alike or of parts with looks of their own.
namespace Glassier::Components {

struct SelectionModel {
    Runtime::TextEditor editor;
    std::string given;
    bool selecting = false;
    std::string link;   // the one the press began on
};

// A text as it is laid out: the byte nearest a point of its leaf, and the address of the link there, none where there is no link.
struct SelectedText {
    std::function<std::size_t(Point point, Size size)> at = {};
    std::function<std::string(Point point, Size size)> link = {};
};

struct TextSelecting {
    Runtime::State<std::shared_ptr<SelectionModel>> model = std::make_shared<SelectionModel>();
    Runtime::State<std::uint64_t> revision = std::uint64_t{0};
    Runtime::State<bool> focused = false;

    // The model at a text, and what is marked of it, in the body of the text's view.
    std::optional<TextMark> Mark(const std::string& text);
    // The leaf with its input and its menu.
    Runtime::Element Shown(Runtime::LeafOptions leaf, SelectedText text) const;
};

} // namespace Glassier::Components
