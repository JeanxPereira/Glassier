#include <Glassier/Platform/Keyboard.h>

namespace Glassier::Platform {

// Wayland tells the delay to a window's keyboard (wl_keyboard.repeat_info) and to nothing else: here half a second, the middle of what Windows has.
//@own: no setting outside a window
double KeyRepeatDelay() { return 0.5; }

} // namespace Glassier::Platform
