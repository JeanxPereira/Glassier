#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace Glassier::Symbol {

// One SVG path command in absolute canvas units (the viewBox's units, y down). The letter is the
// SVG one: M L C S Q T H V Z. H and V carry one value, Z none. A run of segments the catalog
// stores under one command is split into one command per segment.
struct PathCommand {
    char letter{};
    std::vector<double> values;
};

struct OutlinePath {
    // The style classes the path names in the glyph, e.g. ".monochrome-0".
    std::vector<std::string> classes;
    // The declarations of those classes, in the order the glyph lists them, as (property, value) with the
    // values of a multi-valued property joined by a space, e.g. ("-sfsymbols-layer-tags", "globe").
    std::vector<std::pair<std::string, std::string>> styles;
    std::vector<PathCommand> commands;
    // `data-clipstroke-keyframes`, how the layer is drawn as a stroke, the numbers as the glyph lists them (StrokeClip.h); empty without them.
    std::vector<double> strokeKeyframes;
};

// A group of the glyph's node tree. The matrix (a b c d e f) is the one the catalog stores, in
// the catalog's own units; the commands of its paths are already mapped through it.
struct OutlineGroup {
    std::string id;
    double matrix[6]{1, 0, 0, 1, 0, 0};
    std::vector<OutlinePath> paths;
};

// The CoreUI vector-glyph metrics of one master (TLV 1018 of its rendition), as stored.
struct MasterMetrics {
    std::uint32_t flags{};
    std::uint32_t standardPointSize{};
    float baseline{};
    float capline{};
    float templateVersion{};
    float insetLeft{}, insetBottom{}, insetRight{}, insetTop{};
    // (index, size) pairs; only the regular master carries them.
    std::vector<std::pair<std::uint32_t, std::uint32_t>> vectorSizes;
};

struct OutlineMaster {
    int glyphWeight{};  // 1 ultralight, 4 regular, 9 black
    double viewBox[4]{};
    MasterMetrics metrics;
    std::vector<OutlineGroup> groups;
};

struct SymbolOutline {
    std::string name;
    std::vector<OutlineMaster> masters;
    // The masters were drawn for the other layout direction and MixGlyph mirrors them horizontally.
    bool mirrored = false;

    // The master with this glyphWeight, or null.
    const OutlineMaster* Master(int glyphWeight) const;
};

} // namespace Glassier::Symbol
