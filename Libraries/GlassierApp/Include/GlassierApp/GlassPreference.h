#pragma once

// System Settings' Liquid Glass preference across Glassier's programs, as AppKit keeps it (Notes DesignLibrary\GlassPreference.md):
// the global default NSGlassTintAmount (a Float, 0.5 when absent) in the user's global domain (Platform\Preferences.h), handed to
// every glass of the process as its diffusion (Material::Recipe::SystemGlassDiffusion). setSystemLegibility writes the default and
// tells the other processes; previewSystemLegibility, while the slider moves, changes this process alone.
#include <cstddef>
#include <functional>
#include <string>

namespace Glassier::App {

inline constexpr const char* kGlassTintAmountKey = "NSGlassTintAmount";

// The default's value as the global domain holds it now: a Float, a number or a string, 0.5 when absent.
float GlassTintAmount();

// The process's glass read from the default and kept in step with it from then on; once per process, later calls do nothing.
void FollowGlassPreference();

// `changed` called after the process's glass changed (a preview, a commit, another program's write), on the thread that changed it.
std::size_t WatchGlassPreference(std::function<void()> changed);
void UnwatchGlassPreference(std::size_t id);

// The process's glass at `amount` without writing the default (previewSystemLegibility).
void PreviewGlassTintAmount(float amount);

// The default written at `amount` and the process's glass with it (setSystemLegibility); false and *error when it cannot be written.
bool CommitGlassTintAmount(float amount, std::string* error);

} // namespace Glassier::App
