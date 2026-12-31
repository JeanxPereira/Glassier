// The default GlassMaterialProvider.Spec the recipe's steps start from: built once by
// sub_195EF5020 (swift_once qword_1EDA3B988) into xmmword_1EDA466E0, from three statics of its own.
#include "RegularRecipeInternal.h"

namespace Glassier::Material::Recipe {
namespace {

//@own: a run of zero bytes in a byte image
void Zero(std::uint8_t* base, std::size_t offset, std::size_t size) {
    std::memset(base + offset, 0, size);
}

struct ShadowImage {
    alignas(16) std::uint8_t Bytes[288] = {};
};

// The default Spec.Shadow: 282 bytes at xmmword_1EDA465C0.
//@re D DesignLibrary sub_195EEB58C
ShadowImage BuildShadowStatic() {
    ShadowImage shadow;
    std::uint8_t* b = shadow.Bytes;
    Store<std::uint64_t>(b, 156, 0x3F8000003F800000ull); // FMOV V0.2S, #1.0
    Store<std::uint8_t>(b, 180, 1);
    Store<std::uint8_t>(b, 200, 1);
    Store<std::uint8_t>(b, 220, 1);
    return shadow;
}

struct FaceImage {
    alignas(16) std::uint8_t Bytes[96] = {};
};

// The colors of the default face effects: 84 bytes at xmmword_1EDA46360.
//@re D DesignLibrary sub_195ED38BC
FaceImage BuildFaceStatic() {
    FaceImage face;
    std::uint8_t* b = face.Bytes;
    const float constant[4] = {0.0f, 0.0f, 1.0f, 1.0f};
    std::memcpy(b, constant, 16);
    Store<std::uint8_t>(b, 32, 1);
    Store<std::uint8_t>(b, 52, 1);
    Store<std::uint8_t>(b, 72, 1);
    Store<std::uint64_t>(b, 76, 0x3F80000000000000ull);
    return face;
}

struct UnitImage {
    alignas(16) std::uint8_t Bytes[80] = {};
};

// Four blocks and a word at xmmword_1EDA46578, all zero: 72 bytes.
//@re D DesignLibrary sub_195EEB6EC
UnitImage BuildUnitStatic() {
    return UnitImage{};
}

//@re D DesignLibrary sub_195EF5020
Spec BuildDefaultSpec() {
    Spec storage{};
    std::uint8_t* spec = storage.Bytes;
    static const ShadowImage shadowStatic = BuildShadowStatic();
    static const FaceImage faceStatic = BuildFaceStatic();
    static const UnitImage unitStatic = BuildUnitStatic();
    const std::uint8_t* unit = unitStatic.Bytes;

    // The shadow copied twice (sub_195EF576C is its initializeWithCopy); the face's colors replace
    // bytes 2 ... 85 of the second copy.
    alignas(16) std::uint8_t v11[288] = {};
    std::memcpy(v11, shadowStatic.Bytes, 282);
    alignas(16) std::uint8_t v10[288] = {};
    std::memcpy(v10, v11, 282);
    std::memcpy(v10 + 2, faceStatic.Bytes, 84);
    alignas(16) std::uint8_t v18[80] = {};
    std::memcpy(v18 + 6, unit, 16);
    std::memcpy(v18 + 22, unit + 16, 16);
    std::memcpy(v18 + 38, unit + 32, 16);
    std::memcpy(v18 + 54, unit + 48, 16);
    std::memcpy(v18 + 70, unit + 64, 8);

    Store<float>(spec, 0, 0.25f); // xmmword_195FA9450: (0.25, 0, 0, 0)
    Zero(spec, 4, 12);
    std::memcpy(spec + 16, v11, 282);
    Store<std::uint64_t>(spec, 604, 0x3F8000003F800000ull); // FMOV V1.2S, #1.0
    Store<std::uint8_t>(spec, 408, 1);
    Store<std::uint8_t>(spec, 628, 1);
    Store<std::uint8_t>(spec, 648, 1);
    Store<std::uint16_t>(spec, 668, 257);
    std::memcpy(spec + 670, v10, 114);
    Store<std::uint64_t>(spec, 908, 0x3F80000000000000ull);
    Store<std::uint32_t>(spec, 916, 1065353216);
    Store<std::uint8_t>(spec, 936, 1);
    Store<std::uint8_t>(spec, 956, 1);
    Store<std::uint8_t>(spec, 976, 1);
    Store<std::uint64_t>(spec, 980, 0x3F80000000000000ull);
    Store<std::uint32_t>(spec, 988, 1065353216);
    Store<std::uint8_t>(spec, 1008, 1);
    Store<std::uint8_t>(spec, 1028, 1);
    Store<std::uint8_t>(spec, 1048, 1);
    std::memcpy(spec + 1466, v18, 78);
    std::memcpy(spec + 1544, unit, 72);
    Store<std::uint64_t>(spec, 1704, 0xFF0000000000ull);
    // Every other store of the builder writes zero over the zeroed image.
    return storage;
}

} // namespace

//@own: the default Spec built once, as swift_once builds Apple's
const Spec& DefaultSpec() {
    static const Spec spec = BuildDefaultSpec();
    return spec;
}

} // namespace Glassier::Material::Recipe
