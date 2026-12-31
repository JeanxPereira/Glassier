#pragma once

#include <Glassier/Components/Menu.h>
#include <Glassier/Components/TextField.h>
#include <Glassier/Runtime/View.h>

#include <functional>
#include <memory>
#include <vector>

namespace Glassier::Components {

enum class EditMenuKind : std::uint8_t {
    Text,     // Cut, Copy and Paste
    Rich,     // and Font, with Bold, Italic and Underline
    Secure,   // with Delete and Select All, the first two never enabled
    Shown,    // a text that is only selected: Copy
};

// The menu of a press of the other button over a text, whose commands are the keys of its input: the titles are AppKit's own in the person's
// language, English where its files are not there. Asked for in the body of the text's view.
std::function<std::vector<MenuItem>()> EditMenu(EditMenuKind kind, std::shared_ptr<Runtime::InputHandler> input, std::function<bool()> selected);

} // namespace Glassier::Components
