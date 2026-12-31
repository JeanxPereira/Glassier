#pragma once

#include <Glassier/Symbol/Outline.h>

#include <string>

// A vector glyph the catalog stores as plain SVG (DesignLibrary's chevron.popup, SystemStatusUI's wifi.statusbar.combined): one group
// under a matrix, a path for each layer of M, L, H, V, C, Q and Z in absolute coordinates, its classes in the document's <style>.
namespace Glassier::Symbol::Svg {

// The viewBox, the group's matrix and the paths mapped through it. False with *error for anything else.
bool DecodeMaster(const std::string& text, OutlineMaster* master, std::string* error);

} // namespace Glassier::Symbol::Svg
