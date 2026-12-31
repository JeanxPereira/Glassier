#pragma once

// Win32's keys, text and wheel as the hosts hand them on.
#include <Glassier/Runtime/ScrollPhysics.h>
#include <Glassier/Render/GpuDevice.h>
#include <Glassier/Window/WindowHost.h>
#include <Glassier/Runtime/Input.h>
#include <Glassier/Runtime/KeyBindings.h>

#include <windows.h>
#include <windowsx.h>

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>

namespace Glassier::Platform {

//@own: the modifier keys held now, by what the person has each stand for; AltGr, which Windows tells as the left Control and the right Alt together, is neither: its keys type
inline Runtime::KeyModifiers Modifiers() {
    const auto held = [](int key) { return (GetKeyState(key) & 0x8000) != 0; };
    if (held(VK_LCONTROL) && held(VK_RMENU) && !held(VK_RCONTROL) && !held(VK_LMENU)) return {held(VK_SHIFT), false, false};
    return Runtime::ModifiersFor({held(VK_SHIFT), held(VK_CONTROL), held(VK_MENU), held(VK_LWIN) || held(VK_RWIN)}, Runtime::CurrentKeyboardSettings().command);
}

//@own: whether a virtual key is a modifier's
inline bool IsModifier(WPARAM key) { return key == VK_MENU || key == VK_SHIFT || key == VK_CONTROL || key == VK_LWIN || key == VK_RWIN; }

// The system's own with Alt held: the window's menu, the other windows, the close. They are not told to a program.
//@own: whether a key pressed with Alt stays the system's
inline bool SystemKeepsWithAlt(WPARAM key) { return key == VK_SPACE || key == VK_TAB || key == VK_ESCAPE || key == VK_F4; }

//@own: the Runtime's name of a virtual key
inline std::optional<Runtime::Key> KeyOf(WPARAM key) {
    switch (key) {
    case VK_SPACE: return Runtime::Key::Space;
    case VK_RETURN: return Runtime::Key::Return;
    case VK_ESCAPE: return Runtime::Key::Escape;
    case VK_TAB: return Runtime::Key::Tab;
    case VK_LEFT: return Runtime::Key::Left;
    case VK_RIGHT: return Runtime::Key::Right;
    case VK_UP: return Runtime::Key::Up;
    case VK_DOWN: return Runtime::Key::Down;
    case VK_HOME: return Runtime::Key::Home;
    case VK_END: return Runtime::Key::End;
    case VK_PRIOR: return Runtime::Key::PageUp;
    case VK_NEXT: return Runtime::Key::PageDown;
    case VK_BACK: return Runtime::Key::Backspace;
    case VK_DELETE: return Runtime::Key::Delete;
    case 'A': return Runtime::Key::A;
    case 'C': return Runtime::Key::C;
    case 'F': return Runtime::Key::F;
    case 'S': return Runtime::Key::S;
    case 'O': return Runtime::Key::O;
    case 'B': return Runtime::Key::B;
    case 'D': return Runtime::Key::D;
    case 'E': return Runtime::Key::E;
    case 'G': return Runtime::Key::G;
    case 'H': return Runtime::Key::H;
    case 'I': return Runtime::Key::I;
    case 'J': return Runtime::Key::J;
    case 'K': return Runtime::Key::K;
    case 'L': return Runtime::Key::L;
    case 'M': return Runtime::Key::M;
    case 'N': return Runtime::Key::N;
    case 'P': return Runtime::Key::P;
    case 'Q': return Runtime::Key::Q;
    case 'R': return Runtime::Key::R;
    case 'T': return Runtime::Key::T;
    case 'U': return Runtime::Key::U;
    case 'W': return Runtime::Key::W;
    case 'Y': return Runtime::Key::Y;
    case 'V': return Runtime::Key::V;
    case 'X': return Runtime::Key::X;
    case 'Z': return Runtime::Key::Z;
    case '0': case VK_NUMPAD0: return Runtime::Key::Digit0;
    case VK_OEM_PLUS: case VK_ADD: return Runtime::Key::Plus;
    case VK_OEM_MINUS: case VK_SUBTRACT: return Runtime::Key::Minus;
    case VK_OEM_COMMA: return Runtime::Key::Comma;
    case '1': case '2': case '3': case '4': case '5': case '6': case '7': case '8': case '9':
        return static_cast<Runtime::Key>(static_cast<int>(Runtime::Key::Digit1) + static_cast<int>(key - '1'));
    default: break;
    }
    if (key >= VK_F1 && key <= VK_F20) return static_cast<Runtime::Key>(static_cast<int>(Runtime::Key::F1) + static_cast<int>(key - VK_F1));
    // The marks are on another key of each keyboard: by the character the key types.
    switch (MapVirtualKeyW(static_cast<UINT>(key), MAPVK_VK_TO_CHAR)) {
    case L'[': return Runtime::Key::LeftBracket;
    case L']': return Runtime::Key::RightBracket;
    case L'.': return Runtime::Key::Period;
    case L'/': return Runtime::Key::Slash;
    case L';': return Runtime::Key::Semicolon;
    case L'\'': return Runtime::Key::Quote;
    case L'\\': return Runtime::Key::Backslash;
    case L'`': return Runtime::Key::Grave;
    default: return std::nullopt;
    }
}

//@own: UTF-16 text as UTF-8
inline std::string Utf8(const wchar_t* text, std::size_t size) {
    const int bytes = WideCharToMultiByte(CP_UTF8, 0, text, static_cast<int>(size), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<std::size_t>(std::max(bytes, 0)), '\0');
    if (bytes > 0) WideCharToMultiByte(CP_UTF8, 0, text, static_cast<int>(size), out.data(), bytes, nullptr, nullptr);
    return out;
}

// The characters of WM_CHAR, a pair of surrogates in two messages.
class TypedText {
public:
    //@own: the text a unit completes: a surrogate waits for its pair, control characters are the keys' business
    std::optional<std::string> Take(wchar_t unit) {
        if (IS_HIGH_SURROGATE(unit)) {
            high_ = unit;
            return std::nullopt;
        }
        const wchar_t text[2] = {high_, unit};
        const bool pair = high_ != 0 && IS_LOW_SURROGATE(unit);
        high_ = 0;
        if (!pair && (unit < 0x20 || unit == 0x7F || IS_LOW_SURROGATE(unit))) return std::nullopt;
        // A letter with a modifier is a command; AltGr, which types, is none.
        const Runtime::KeyModifiers held = Modifiers();
        if ((held.control || held.system) && !held.option) return std::nullopt;
        return pair ? Utf8(text, 2) : Utf8(text + 1, 1);
    }

private:
    wchar_t high_ = 0;
};

//@own: a wheel message (its position in screen pixels) as a ScrollEvent in the window's points: the delta in lines by the system's lines per notch (SPI_GETWHEELSCROLLLINES, 3 when it is a page or unreadable), precise when it is not a whole number of notches; a wheel tilted, or one turned with Shift as on macOS, across (SPI_GETWHEELSCROLLCHARS)
inline ScrollEvent WheelEventOf(HWND window, WPARAM wp, LPARAM lp, double scale, bool tilted = false) {
    const int delta = GET_WHEEL_DELTA_WPARAM(wp);
    POINT screen{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
    ScreenToClient(window, &screen);
    UINT lines = 3;
    if (!SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &lines, 0) || lines == WHEEL_PAGESCROLL || lines == 0) lines = 3;
    ScrollEvent event;
    event.position = {screen.x / scale, screen.y / scale};
    event.precise = Components::WheelIsPrecise(delta);
    event.modifiers = Modifiers();
    if (tilted) {
        UINT characters = 3;
        if (!SystemParametersInfoW(SPI_GETWHEELSCROLLCHARS, 0, &characters, 0) || characters == 0) characters = 3;
        event.linesX = -Components::WheelLinesOf(delta, static_cast<int>(characters));   // to the right moves the content left
    } else if (event.modifiers.shift && !event.precise) {
        event.linesX = Components::WheelLinesOf(delta, static_cast<int>(lines));
    } else {
        event.lines = Components::WheelLinesOf(delta, static_cast<int>(lines));
    }
    // A pinch's Control is the message's alone, no key held.
    event.modifiers.control = event.modifiers.control || (GET_KEYSTATE_WPARAM(wp) & MK_CONTROL) != 0;
    return event;
}

} // namespace Glassier::Platform
