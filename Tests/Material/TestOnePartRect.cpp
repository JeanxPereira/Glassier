// QuartzCore's emit_one_part_rect family as 26B131 has it (Glassier-Evidence Notes/QuartzCore/OnePartRect26B131.md),
// against what Apple's functions wrote under re judge: Glassier-Evidence Tools/Glass/OnePartRectCases.py writes the cases
// to GlassierReferences/QuartzCore/OnePartRect/{transparent,quad,onepart}.txt (without them the tests print NOT VERIFIED and
// pass). The context is laid out as the script's guest context: the vertex array, the index buffer and the index storage
// start filled with 0xA5.
#include "Material/Filter/ClippedArray.h"
#include <Glassier/Material/GlassDrawContext.h>
#include "Material/Filter/OnePartRect.h"
#include "Material/Filter/SdfBounds.h"

#include <doctest/doctest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>
#include "../AppleResources.h"
#include "../Unverified.h"
#include "../Support.h"

using namespace Glassier::Material::Filter;

namespace {

// The script's guest addresses the context's pointers are compared by.
constexpr std::uint64_t kGuestContext = 0x10000000;
constexpr std::uint64_t kGuestIndices = 0x10030000;
constexpr std::uint64_t kGuestVertices = 0x10020000;
constexpr std::size_t kStorage = 0x678;

std::filesystem::path CasesFile(const char* name) {
    return AppleResource(std::filesystem::path("QuartzCore/OnePartRect") / name);
}

std::map<std::string, std::string> Tokens(const std::string& line) {
    std::map<std::string, std::string> tokens;
    std::istringstream words(line);
    std::string word;
    while (words >> word) {
        const auto eq = word.find('=');
        if (eq != std::string::npos) tokens[word.substr(0, eq)] = word.substr(eq + 1);
    }
    return tokens;
}

template <class T>
T Read(const std::vector<std::uint8_t>& bytes, std::size_t at) {
    T value;
    std::memcpy(&value, bytes.data() + at, sizeof value);
    return value;
}

Transform TransformOf(const std::string& hex) {
    const auto bytes = FromHex(hex);
    REQUIRE(bytes.size() == sizeof(Transform));
    Transform t;
    std::memcpy(&t, bytes.data(), sizeof t);
    return t;
}

// A context laid out as the script's: QuartzCore's clipped-array walk and set_gstate (ClippedArray.h), sixteen
// vertices, an index buffer and the index storage, the flushes counted.
class JudgedContext final : public GlassDrawContext {
public:
    std::array<Vertex, 16> vertexStorage {};
    std::array<std::uint8_t, 128> indexBuffer {};
    std::array<std::uint8_t, 128> storage {};
    Gstate state {};
    Transform transform {};
    int flushes = 0;

    JudgedContext() {
        std::memset(vertexStorage.data(), 0xA5, sizeof vertexStorage);
        indexBuffer.fill(0xA5);
        storage.fill(0xA5);
        array.vertices = vertexStorage.data();
        array.vertex_capacity = 16;
        array.index_storage = storage.data();
        array.index_cursor = indexBuffer.data();
        state.transform = &transform;
        state.flags = 1;
        gstate = &state;
    }
    Buffer* create_buffer(unsigned, unsigned) override { return nullptr; }
    void finalize_buffer(Buffer*) override {}
    void set_data_buffer(Buffer*) override {}
    void bind_surface(Surface*, int, unsigned, TextureFilter, float) override {}
    void unbind_surface(Surface*, int) override {}
    void array_flush() override { ++flushes; }
    void array_rect(float, float, float, float) override {}
    void clipped_array_start(ClippedArray& a) override { context_clipped_array_start(*this, a); }
    bool clipped_array_next_rect(ClippedArray& a, Bounds& rect) override { return context_clipped_array_next_rect(*this, a, rect); }
    Gstate* set_gstate(Gstate* s) override { return context_set_gstate(*this, s); }

    // The guest address of the index cursor, as the script's context would hold it.
    std::uint64_t GuestCursor() const {
        const auto* cursor = static_cast<const std::uint8_t*>(array.index_cursor);
        if (cursor >= indexBuffer.data() && cursor < indexBuffer.data() + indexBuffer.size())
            return kGuestIndices + static_cast<std::uint64_t>(cursor - indexBuffer.data());
        if (cursor >= storage.data() && cursor < storage.data() + storage.size())
            return kGuestContext + kStorage + static_cast<std::uint64_t>(cursor - storage.data());
        return 0;
    }
};

// The context's fields as the script slices them: +0x20..+0x40 (the scissor, then +0x40 its switch), +0x74..+0xA7
// (the array state), +0x631 (the flags).
void CheckFields(const JudgedContext& c, const std::vector<std::uint8_t>& f) {
    REQUIRE(f.size() == 0x21 + 0x34 + 2);
    CHECK(Read<std::int32_t>(f, 0x00) == c.scissor.x);
    CHECK(Read<std::int32_t>(f, 0x04) == c.scissor.y);
    CHECK(Read<std::int32_t>(f, 0x08) == c.scissor.w);
    CHECK(Read<std::int32_t>(f, 0x0C) == c.scissor.h);
    CHECK(f[0x20] == c.scissor_enabled);
    const std::size_t a = 0x21 - 0x74;
    CHECK(Read<std::uint32_t>(f, a + 0x74) == c.array.indexed);
    CHECK(Read<std::uint64_t>(f, a + 0x78) == c.GuestCursor());
    CHECK(Read<std::uint64_t>(f, a + 0x80) == c.array.index_count);
    CHECK(Read<std::uint64_t>(f, a + 0x88) == c.array.index_capacity);
    CHECK(Read<std::uint64_t>(f, a + 0x90) == kGuestVertices);
    CHECK(Read<std::uint64_t>(f, a + 0x98) == c.array.vertex_count);
    CHECK(Read<std::uint64_t>(f, a + 0xA0) == c.array.vertex_capacity);
    CHECK(Read<std::uint16_t>(f, 0x21 + 0x34) == c.array.dirty);
}

void CheckBytes(const std::uint8_t* got, const std::vector<std::uint8_t>& expected, const char* what) {
    for (std::size_t i = 0; i < expected.size(); ++i) {
        INFO(what << " byte " << i);
        CHECK(got[i] == expected[i]);
    }
}

std::vector<float> FloatsOf(const std::string& hex) {
    if (hex == "-") return {};
    const auto bytes = FromHex(hex);
    std::vector<float> floats(bytes.size() / 4);
    std::memcpy(floats.data(), bytes.data(), bytes.size());
    return floats;
}

void Nothing(const RectState&, double*, Vertex*, int) {}

void NothingAfter(const RectState&, Vertex*, int) {}

} // namespace

TEST_CASE("array_indices: the quad from a first vertex, six indices as two triangles, four, or nothing (0x18dd49254)") {
    JudgedContext c;
    c.array.indexed = 1;
    c.array.index_count = 2;
    c.array_indices(8);
    const auto* idx = reinterpret_cast<const std::uint16_t*>(c.indexBuffer.data());
    CHECK(idx[2] == 8);
    CHECK(idx[3] == 9);
    CHECK(idx[4] == 10);
    CHECK(idx[5] == 10);
    CHECK(idx[6] == 11);
    CHECK(idx[7] == 8);
    CHECK(c.array.index_count == 8);
    c.array.indexed = 0;
    c.array_indices(4);
    CHECK(idx[8] == 4);
    CHECK(idx[11] == 7);
    CHECK(c.array.index_count == 12);
    c.array.indexed = 2;
    c.array_indices(0);
    CHECK(c.array.index_count == 12);
}

TEST_CASE("simple_texcoords: the corners turned by the flag transform, zero without a rectangle (0x18dd8d48c)") {
    const float r[4] = {1.0f, 2.0f, 3.0f, 4.0f};
    float s[4], t[4];
    simple_texcoords(r, s, t, 0);
    CHECK(s[0] == 1.0f);
    CHECK(s[1] == 3.0f);
    CHECK(s[2] == 3.0f);
    CHECK(s[3] == 1.0f);
    CHECK(t[0] == 2.0f);
    CHECK(t[1] == 2.0f);
    CHECK(t[2] == 4.0f);
    CHECK(t[3] == 4.0f);
    simple_texcoords(r, s, t, Transform::kFlipY);
    CHECK(s[0] == 1.0f);
    CHECK(s[3] == 1.0f);
    CHECK(t[0] == 4.0f);
    CHECK(t[3] == 2.0f);
    simple_texcoords(nullptr, s, t, 0);
    CHECK(s[0] == 0.0f);
    CHECK(t[3] == 0.0f);
}

TEST_CASE("need_transparent_source answers as Apple's function (judged, 26B131, 0x18dd49034)") {
    const auto file = CasesFile("transparent.txt");
    if (file.empty()) {
        Unverified() << "NOT VERIFIED: no GlassierReferences/QuartzCore/OnePartRect/transparent.txt\n";
        return;
    }
    std::ifstream stream(file);
    std::string line;
    int cases = 0;
    while (std::getline(stream, line)) {
        if (line.empty()) continue;
        INFO(line);
        auto k = Tokens(line);
        JudgedContext c;
        c.state.flags = static_cast<std::uint32_t>(std::stoul(k["flags"]));
        c.draw_state.fragment_shader = static_cast<std::uint8_t>(std::stoul(k["fragment"]));
        c.draw_state.blend = static_cast<std::uint8_t>(std::stoul(k["blend"]));
        Surface target;
        if (k["target"] != "-") {
            target.byte_9b = static_cast<std::uint8_t>(std::stoul(k["target"]));
            c.render_target = &target;
        }
        CHECK(need_transparent_source(c) == (k["result"] == "1"));
        ++cases;
    }
    CHECK(cases == 48);
}

TEST_CASE("emit_quad writes the vertices, indices and array state Apple's function writes (judged, 26B131, 0x18dd60cf4)") {
    const auto file = CasesFile("quad.txt");
    if (file.empty()) {
        Unverified() << "NOT VERIFIED: no GlassierReferences/QuartzCore/OnePartRect/quad.txt\n";
        return;
    }
    std::ifstream stream(file);
    std::string line;
    int cases = 0;
    while (std::getline(stream, line)) {
        if (line.empty()) continue;
        INFO("case " << cases);
        auto k = Tokens(line);
        JudgedContext c;
        c.transform = TransformOf(k["transform"]);
        const auto pointBytes = FromHex(k["points"]);
        double corners[4];
        std::memcpy(corners, pointBytes.data(), sizeof corners);
        const auto boundsBytes = FromHex(k["bounds"]);
        Bounds clip;
        std::memcpy(&clip, boundsBytes.data(), sizeof clip);
        const auto s = FloatsOf(k["a5"]);
        const auto t = FloatsOf(k["a6"]);
        c.array.indexed = static_cast<std::uint32_t>(std::stoul(k["indexed"]));
        c.array.vertex_count = std::stoul(k["vertexcount"]);
        c.array.index_count = std::stoul(k["indexcount"]);
        c.array.index_capacity = std::stoul(k["indexcapacity"]);
        c.array.dirty = static_cast<std::uint16_t>(std::stoul(k["dirty"]));
        const auto colour = FromHex(k["colour"]);
        std::memcpy(&c.draw_state.vertex_word, colour.data(), 8);

        emit_quad(c, corners, clip, c.transform, s.empty() ? nullptr : s.data(), t.empty() ? nullptr : t.data());

        CheckBytes(reinterpret_cast<const std::uint8_t*>(c.vertexStorage.data()), FromHex(k["vertices"]), "vertex");
        CheckBytes(c.indexBuffer.data(), FromHex(k["indices"]), "index");
        CheckFields(c, FromHex(k["fields"]));
        CHECK(c.flushes == 0);
        ++cases;
    }
    CHECK(cases == 70);
}

TEST_CASE("emit_one_part_rect writes what Apple's function writes, over the clip walk or through the callbacks (judged, 26B131, 0x18dd609d0)") {
    const auto file = CasesFile("onepart.txt");
    if (file.empty()) {
        Unverified() << "NOT VERIFIED: no GlassierReferences/QuartzCore/OnePartRect/onepart.txt\n";
        return;
    }
    std::ifstream stream(file);
    std::string line;
    int cases = 0;
    while (std::getline(stream, line)) {
        if (line.empty()) continue;
        INFO("case " << cases);
        auto k = Tokens(line);
        JudgedContext c;
        c.transform = TransformOf(k["transform"]);
        const auto rectBytes = FromHex(k["rect"]);
        Rect rect;
        std::memcpy(&rect, rectBytes.data(), sizeof rect);
        Rect clipRect;
        RectState rs;
        rs.rect = &rect;
        rs.transform = &c.transform;
        if (k["callbacks"] == "1") {
            rs.prepare = Nothing;
            rs.finish = NothingAfter;
        }
        if (k["cliprect"] != "-") {
            const auto bytes = FromHex(k["cliprect"]);
            std::memcpy(&clipRect, bytes.data(), sizeof clipRect);
            rs.clip = &clipRect;
        }
        c.state.clip = reinterpret_cast<const Shape*>(static_cast<std::uintptr_t>(std::stoull(k["clip"], nullptr, 16)));
        c.array.dirty = static_cast<std::uint16_t>(std::stoul(k["dirty"]));
        c.array.indexed = static_cast<std::uint32_t>(std::stoul(k["indexed"]));
        c.array.index_capacity = 0x200;
        const auto scissorBytes = FromHex(k["scissor"]);
        std::memcpy(&c.scissor, scissorBytes.data(), sizeof c.scissor);
        const auto s = FloatsOf(k["a3"]);
        const auto t = FloatsOf(k["a4"]);
        const auto colour = FromHex(k["colour"]);
        std::memcpy(&c.draw_state.vertex_word, colour.data(), 8);

        emit_one_part_rect(c, rs, s.empty() ? nullptr : s.data(), t.empty() ? nullptr : t.data(), 0);

        CheckBytes(reinterpret_cast<const std::uint8_t*>(c.vertexStorage.data()), FromHex(k["vertices"]), "vertex");
        CheckBytes(c.indexBuffer.data(), FromHex(k["indices"]), "index");
        CheckBytes(c.storage.data(), FromHex(k["storage"]), "storage");
        CheckFields(c, FromHex(k["fields"]));
        ++cases;
    }
    CHECK(cases == 40);
}

TEST_CASE("emit_quad_surround: the clip outside the quad is covered once, the quad not at all") {
    // Each flush's quads, with the colour word they carry.
    struct Recorder final : public GlassDrawContext {
        std::array<Vertex, 64> vertexStorage {};
        std::array<std::uint16_t, 512> indexStorage {};
        Gstate state {};
        std::vector<std::array<Vertex, 4>> quads;
        Recorder() {
            array.vertices = vertexStorage.data();
            array.vertex_capacity = vertexStorage.size();
            array.index_storage = array.index_cursor = indexStorage.data();
            array.index_capacity = 0x200;
            array.indexed = 1;
            gstate = &state;
        }
        Buffer* create_buffer(unsigned, unsigned) override { return nullptr; }
        void finalize_buffer(Buffer*) override {}
        void set_data_buffer(Buffer*) override {}
        void bind_surface(Surface*, int, unsigned, TextureFilter, float) override {}
        void unbind_surface(Surface*, int) override {}
        void array_flush() override {
            CHECK(array.index_count == array.vertex_count / 4 * 6);
            CHECK(draw_state.fragment_shader == 0);
            for (std::size_t i = 0; i + 4 <= array.vertex_count; i += 4)
                quads.push_back({array.vertices[i], array.vertices[i + 1], array.vertices[i + 2], array.vertices[i + 3]});
        }
        void array_rect(float, float, float, float) override {}
        void clipped_array_start(ClippedArray& a) override { context_clipped_array_start(*this, a); }
        bool clipped_array_next_rect(ClippedArray& a, Bounds& rect) override { return context_clipped_array_next_rect(*this, a, rect); }
        Gstate* set_gstate(Gstate* s) override { return context_set_gstate(*this, s); }
    };
    const auto covers = [](const auto& q, double x, double y) {
        int positive = 0, negative = 0;
        for (int i = 0; i < 4; ++i) {
            const Vertex &a = q[std::size_t(i)], &b = q[std::size_t((i + 1) % 4)];
            const double side = (double(b.x) - a.x) * (y - a.y) - (double(b.y) - a.y) * (x - a.x);
            positive += side > 0, negative += side < 0;
        }
        return (positive == 0) != (negative == 0);
    };
    // Upright, the same ring turned the other way, a lozenge, and a quad that leaves the clip on two sides.
    const double rings[4][4][4] = {
        {{20, 10, 0, 1}, {45, 10, 0, 1}, {45, 30, 0, 1}, {20, 30, 0, 1}},
        {{20, 10, 0, 1}, {20, 30, 0, 1}, {45, 30, 0, 1}, {45, 10, 0, 1}},
        {{50.2, 10.1, 0, 1}, {80.3, 45.2, 0, 1}, {40.1, 80.4, 0, 1}, {15.2, 40.3, 0, 1}},
        {{-10, -5, 0, 1}, {45, -5, 0, 1}, {45, 30, 0, 1}, {-10, 30, 0, 1}},
    };
    for (const auto& ring : rings) {
        Recorder c;
        c.state.clip = shape_from_rect(0, 0, 100, 100);
        c.state.flags = 0x401;
        c.draw_state.fragment_shader = 3;
        emit_quad_surround(c, ring, 0x1122334455667788ull);
        CHECK(c.draw_state.fragment_shader == 3);
        std::array<Vertex, 4> hole {};
        for (std::size_t i = 0; i < 4; ++i) hole[i].x = float(ring[i][0]), hole[i].y = float(ring[i][1]);
        int wrong = 0;
        for (int y = 0; y < 100; ++y)
            for (int x = 0; x < 100; ++x) {
                int times = 0;
                for (const auto& q : c.quads) times += covers(q, x + 0.5, y + 0.5) ? 1 : 0;
                wrong += times != (covers(hole, x + 0.5, y + 0.5) ? 0 : 1);
            }
        CHECK(wrong == 0);
        for (const auto& q : c.quads)
            for (const Vertex& v : q) {
                std::uint64_t word;
                std::memcpy(&word, &v.tail[0], sizeof word);
                CHECK(word == 0x1122334455667788ull);
            }
    }
}

TEST_CASE("emit_one_part_rect: a draw that needs a transparent source draws the surround") {
    JudgedContext c;
    c.array.index_capacity = 0x200;
    c.array.indexed = 1;
    c.state.clip = shape_from_rect(0, 0, 100, 100);
    c.state.flags = 0x401;
    const Rect rect {0.0, 0.0, 25.0, 20.0};
    RectState rs;
    rs.rect = &rect;
    rs.transform = &c.transform;
    std::vector<Vertex> roomy(64);
    std::vector<std::uint16_t> indices(512);
    c.array.vertices = roomy.data(), c.array.vertex_capacity = roomy.size();
    c.array.index_storage = c.array.index_cursor = indices.data();
    emit_one_part_rect(c, rs, nullptr, nullptr, 0);
    CHECK(c.flushes == 2);
}
