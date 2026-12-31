#pragma once

namespace Glassier::Platform {

// How long a key is held before it repeats, in seconds, as the person has it (LMGetKeyThresh's 60ths on macOS).
double KeyRepeatDelay();

} // namespace Glassier::Platform
