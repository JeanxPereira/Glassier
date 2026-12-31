#include "Platform/PdfPages.h"

#include <doctest/doctest.h>

#include <string>

using namespace Glassier;
using namespace Glassier::Platform;

TEST_CASE("PdfPages: the table of a file says where each of its objects begins") {
    Image picture = Image::Make(3, 2);
    PdfPages pages;
    pages.Add(picture, {595.0, 842.0}, {10.0, 20.0, 575.0, 802.0});
    pages.Add(picture, {842.0, 595.0}, {0.0, 0.0, 842.0, 595.0});
    const std::string file = pages.File("Nº 1");
    const std::size_t table = std::stoul(file.substr(file.rfind("startxref") + 10));
    REQUIRE(file.compare(table, 9, "xref\n0 10") == 0);
    std::size_t line = file.find('\n', table + 5) + 1 + 20;
    for (int object = 1; object < 10; ++object, line += 20) CHECK(file.compare(std::stoul(file.substr(line, 10)), 7, std::to_string(object) + " 0 obj") == 0);
    CHECK(file.contains("/Title <FEFF004E00BA00200031>"));
    CHECK(file.contains("575.000 0 0 802.000 10.000 20.000 cm"));
    CHECK(file.contains("/Length 3>>"));
}

TEST_CASE("PdfPages: a run of three bytes or more is told by its length, the rest as it is") {
    CHECK(RunLengths("aab") == std::string("\x02" "aab\x80"));
    CHECK(RunLengths("abbbbc") == std::string("\0a\xFD" "b\0c\x80", 7));
    CHECK(RunLengths(std::string(130, 'x')) == std::string("\x81x\x01xx\x80"));
    CHECK(RunLengths("") == "\x80");
}

TEST_CASE("PdfPages: what the picture leaves clear is the white of the paper") {
    Image picture = Image::Make(2, 1);
    picture.rgba = {0.5f, 0.0f, 0.0f, 0.5f, 0.0f, 0.0f, 1.0f, 1.0f};
    CHECK(PrintBytes(picture, false) == std::string("\xFF\x80\x80\x00\x00\xFF", 6));
    CHECK(PrintBytes(picture, true) == std::string("\x80\x80\xFF\x00\xFF\x00\x00\x00", 8));
}
