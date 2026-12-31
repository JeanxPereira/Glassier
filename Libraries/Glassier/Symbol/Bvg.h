#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include <Glassier/Symbol/Outline.h>

// The reader of the CoreUI vector-glyph container (BVG): the document strings, the style classes, the node tree and
// the nibble-coded path and numeric-list attributes.
namespace Glassier::Symbol::Bvg {

// Decodes a whole BVG file into one master: the viewBox and the groups with their paths mapped to
// canvas units. The metrics and the glyph weight stay as the caller sets them. False, with the
// reason and the byte offset in *error, when the file is outside what the globe exercises.
bool DecodeMaster(std::span<const std::uint8_t> file, OutlineMaster* master, std::string* error);

// One path attribute: the bytes of its string, decoded to commands in the group's units, absolute.
bool DecodePath(const std::uint8_t* data, std::size_t length, std::vector<PathCommand>* commands,
                std::string* error);

// One numeric-list attribute decoded to its numbers (the viewBox: x y width height).
bool DecodeNumericList(const std::uint8_t* data, std::size_t length, std::vector<double>* values, std::string* error);

} // namespace Glassier::Symbol::Bvg
