#include <Glassier/Platform/Keyboard.h>

#include <windows.h>

namespace Glassier::Platform {

// SPI_GETKEYBOARDDELAY: 0 to 3, about a quarter of a second to one.
//@own: the system's own setting
double KeyRepeatDelay() {
    int delay = 1;
    SystemParametersInfoW(SPI_GETKEYBOARDDELAY, 0, &delay, 0);
    return 0.25 * (delay + 1);
}

} // namespace Glassier::Platform
