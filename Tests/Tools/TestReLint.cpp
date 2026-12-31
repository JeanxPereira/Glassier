#include <Lint.h>

#include <ostream>

#include <doctest/doctest.h>

#include <string>

namespace {

std::vector<Finding> Lint(const std::string& text) {
    return LintSource("Material/Fixture.cpp", text);
}

} // namespace

TEST_CASE("A function marked as read from Apple's binary passes") {
    const auto findings = Lint(
        "//@re D QuartzCore CA::OGL::fill_rect\n"
        "void FillRect(int x) {\n"
        "}\n");
    CHECK(findings.empty());
}

TEST_CASE("A function marked as our own passes") {
    const auto findings = Lint(
        "//@own: host window glue\n"
        "void Glue()\n"
        "{\n"
        "}\n");
    CHECK(findings.empty());
}

TEST_CASE("An unmarked function is one finding at its signature line") {
    const auto findings = Lint(
        "#include <x>\n"
        "\n"
        "int Value() {\n"
        "    return 1;\n"
        "}\n");
    REQUIRE(findings.size() == 1);
    CHECK(findings[0].file == "Material/Fixture.cpp");
    CHECK(findings[0].line == 3);
}

TEST_CASE("A mark that is not the nearest non-blank line above is not a mark") {
    const auto findings = Lint(
        "//@own: far away\n"
        "// something else\n"
        "int Value() {\n"
        "}\n");
    REQUIRE(findings.size() == 1);
    CHECK(findings[0].line == 3);
}

TEST_CASE("Blank lines between the mark and the signature are allowed") {
    CHECK(Lint("//@own: spaced\n\nint Value() {\n}\n").empty());
}

TEST_CASE("Misspelled marks are findings, not marks") {
    SUBCASE("space after the slashes") {
        const auto findings = Lint("// @re D QuartzCore x\nint Value() {\n}\n");
        CHECK(findings.size() == 2); // the bad mark and the unmarked function
        CHECK(findings[0].line == 1);
    }
    SUBCASE("no D") {
        const auto findings = Lint("//@re QuartzCore x\nint Value() {\n}\n");
        CHECK(findings.size() == 2);
        CHECK(findings[0].line == 1);
    }
    SUBCASE("own without a reason") {
        const auto findings = Lint("//@own\nint Value() {\n}\n");
        CHECK(findings.size() == 2);
        CHECK(findings[0].line == 1);
    }
    SUBCASE("own with an empty reason") {
        const auto findings = Lint("//@own:\nint Value() {\n}\n");
        CHECK(findings.size() == 2);
        CHECK(findings[0].line == 1);
    }
    SUBCASE("re without a symbol") {
        const auto findings = Lint("//@re D QuartzCore\nint Value() {\n}\n");
        CHECK(findings.size() == 2);
    }
    SUBCASE("a mark in a trailing comment") {
        const auto findings = Lint("int g; //@own: trailing\n");
        REQUIRE(findings.size() == 1);
        CHECK(findings[0].line == 1);
    }
}

TEST_CASE("A struct with member functions defined inside is not flagged") {
    const auto findings = Lint(
        "struct Point {\n"
        "    int X() const { return 1; }\n"
        "    int Y() const {\n"
        "        return 2;\n"
        "    }\n"
        "};\n"
        "namespace Glassier {\n"
        "enum class Kind {\n"
        "    A,\n"
        "};\n"
        "}\n");
    CHECK(findings.empty());
}

TEST_CASE("A template function with the mark above template passes") {
    const auto findings = Lint(
        "//@re D QuartzCore CA::lerp\n"
        "template <typename T>\n"
        "T Lerp(T a, T b) {\n"
        "    return a;\n"
        "}\n");
    CHECK(findings.empty());
}

TEST_CASE("An unmarked template function is reported at its template line") {
    const auto findings = Lint(
        "template <typename T>\n"
        "T Lerp(T a, T b) {\n"
        "    return a;\n"
        "}\n");
    REQUIRE(findings.size() == 1);
    CHECK(findings[0].line == 1);
}

TEST_CASE("Coverage counts functions and marked functions") {
    const LintResult result = LintSourceCounted("a.cpp",
        "//@own: one\n"
        "void A() {\n"
        "}\n"
        "void B() {\n"
        "}\n");
    CHECK(result.functions == 2);
    CHECK(result.marked == 1);
}

TEST_CASE("The library's sources are linted, the shaders' too, and nothing else") {
    for (const char* name : {"A.cpp", "A.h", "A.glsl", "A.frag", "A.vert", "A.comp"}) CHECK(Linted(name));
    for (const char* name : {"A.txt", "A.md", "A.spv", "CMakeLists.txt"}) CHECK_FALSE(Linted(name));
}

TEST_CASE("A GLSL interface block is a declaration, not a function") {
    const LintResult result = LintSourceCounted("Material/Kernels/Fixture.frag",
                                                "layout(std430, set = 0, binding = 2) readonly buffer Block\n"
                                                "{\n"
                                                "    float value;\n"
                                                "} u;\n"
                                                "\n"
                                                "layout(binding = 0) uniform Constants {\n"
                                                "    float other;\n"
                                                "};\n");
    CHECK(result.functions == 0);
    CHECK(result.findings.empty());
}

TEST_CASE("A path with a star in a quoted text opens no comment") {
    CHECK(Lint("const char* const kPath = \"Resources/*.lproj\";\n\n//@own: spaced\nint Value() {\n}\n").empty());
    CHECK(Lint("const char* const kPath = \"Resources/*.lproj\";\nint Value() {\n}\n").size() == 1);
}
