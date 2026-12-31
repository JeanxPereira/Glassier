#include <Glassier/Symbol/Outline.h>

#include "Symbol/Bvg.h"

#include <doctest/doctest.h>

#include <cstdint>
#include <string>
#include <vector>

using namespace Glassier::Symbol;

// The note's worked example (Notes\CoreUI\SymbolGlyph.md, "Worked example"): the viewBox string of the regular master.
TEST_CASE("BVG numeric list: the regular master's viewBox string decodes to 0 0 10.25146 10.245112") {
    const std::vector<std::uint8_t> bytes = {0x00, 0x41, 0x1c, 0x10, 0x00, 0x08, 0xa1, 0x80,
                                             0x06, 0x23, 0xa8, 0xa1, 0x80, 0x3b, 0xd7, 0x80};
    std::vector<double> values;
    std::string error;
    REQUIRE_MESSAGE(Glassier::Symbol::Bvg::DecodeNumericList(bytes.data(), bytes.size(), &values, &error), error);
    REQUIRE(values.size() == 4);
    CHECK(values[0] == 0.0);
    CHECK(values[1] == 0.0);
    CHECK(values[2] == doctest::Approx(10.25146).epsilon(1e-12));
    CHECK(values[3] == doctest::Approx(10.245112).epsilon(1e-12));
}

// The same example's path 0 opening: header 10 and 26, relative integer m of 947 85, then close.
TEST_CASE("BVG path: an integer m of 947 85 followed by a close") {
    const std::vector<std::uint8_t> bytes = {0x00, 0x00, 0x0a, 0x00, 0x1a, 0x88, 0x29, 0xd9, 0xd5, 0x70};
    std::vector<Glassier::Symbol::PathCommand> commands;
    std::string error;
    REQUIRE_MESSAGE(Glassier::Symbol::Bvg::DecodePath(bytes.data(), bytes.size(), &commands, &error), error);
    REQUIRE(commands.size() == 2);
    CHECK(commands[0].letter == 'M');
    REQUIRE(commands[0].values.size() == 2);
    CHECK(commands[0].values[0] == 947.0);
    CHECK(commands[0].values[1] == 85.0);
    CHECK(commands[1].letter == 'Z');
}

// An m of 5 3 in narrow integer mode takes three nibbles, so the stream ends on half a byte: the last nibble is
// padding and cannot fill a byte, which ends the path as CSIBVGPathDecoder::createDecodedPath does.
TEST_CASE("BVG path: a lone padding nibble after the last command ends the path") {
    const std::vector<std::uint8_t> bytes = {0x00, 0x00, 0x0a, 0x00, 0x1a, 0x88, 0x02, 0xb0};
    std::vector<Glassier::Symbol::PathCommand> commands;
    std::string error;
    REQUIRE_MESSAGE(Glassier::Symbol::Bvg::DecodePath(bytes.data(), bytes.size(), &commands, &error), error);
    REQUIRE(commands.size() == 1);
    CHECK(commands[0].letter == 'M');
    CHECK(commands[0].values[0] == 5.0);
    CHECK(commands[0].values[1] == 3.0);
}

// A relative integer m of two pairs, (5, 3) then (2, 4), and a close. CGSVGPathCreateCGPath (CoreSVG 0x193b617f4) walks an M or
// m two values at a time: the first pair is CGPathMoveToPoint, every later pair CGPathAddLineToPoint, each pair of the
// lower-case command added to the point the previous pair reached.
TEST_CASE("BVG path: a move of two pairs is a move and a line from it") {
    const std::vector<std::uint8_t> bytes = {0x00, 0x00, 0x0a, 0x00, 0x1a, 0x89, 0x11, 0xc0, 0x2b, 0x14, 0x70};
    std::vector<Glassier::Symbol::PathCommand> commands;
    std::string error;
    REQUIRE_MESSAGE(Glassier::Symbol::Bvg::DecodePath(bytes.data(), bytes.size(), &commands, &error), error);
    REQUIRE(commands.size() == 3);
    CHECK(commands[0].letter == 'M');
    REQUIRE(commands[0].values.size() == 2);
    CHECK(commands[0].values[0] == 5.0);
    CHECK(commands[0].values[1] == 3.0);
    CHECK(commands[1].letter == 'L');
    REQUIRE(commands[1].values.size() == 2);
    CHECK(commands[1].values[0] == 7.0);
    CHECK(commands[1].values[1] == 7.0);
    CHECK(commands[2].letter == 'Z');
}

TEST_CASE("BVG file: anything but a BVG header is refused with the offset") {
    Glassier::Symbol::OutlineMaster master;
    std::string error;
    CHECK_FALSE(Glassier::Symbol::Bvg::DecodeMaster(std::vector<std::uint8_t>{'B', 'V', 'G', ' ', 2, 0x12, 0, 0, 0, 0, 0}, &master, &error));
    CHECK(error.find("BVG byte 4") == 0);
    CHECK_FALSE(Glassier::Symbol::Bvg::DecodeMaster(std::vector<std::uint8_t>{'B', 'V', 'G', ' ', 1, 0x22, 0, 0, 0, 0, 0}, &master, &error));
    CHECK(error.find("BVG byte 5") == 0);
    // One-byte offsets (0x11, moon.fill's): the header is read by their width, and its areas are outside this file.
    CHECK_FALSE(Glassier::Symbol::Bvg::DecodeMaster(std::vector<std::uint8_t>{'B', 'V', 'G', ' ', 1, 0x11, 0xca, 0xab, 0, 11, 0}, &master, &error));
    CHECK(error.find("BVG byte 6") == 0);
}
