#pragma once

#include <cstddef>
#include <cstdint>

// The settings DesignLibrary's Defaults singleton holds (two copies, at +40 and +144 of the object),
// as sub_195F39974 builds them on a customer install (isInternalInstall() false: the path of
// constants at 0x195f39a64, no user default read). Notes: DesignLibrary\GlassSpecToParameters.md
// "Under the judge". The fields are named by their byte offset; the ones Glassier reads say what
// for.
namespace Glassier::Material::Recipe {

// The size of the settings (the builder's result is copied as 102 bytes); the stride is 104.
inline constexpr std::size_t DefaultsSettingsSize = 102;

struct DefaultsSettings {
    std::uint32_t Word0;     // 0
    std::uint8_t Byte4;      // 4
    std::uint8_t Byte5;      // 5
    std::uint8_t Byte6;      // 6
    std::uint8_t Byte7;      // 7
    std::uint8_t Byte8;      // 8
    std::uint8_t Byte9;      // 9
    std::uint8_t Byte10;     // 10
    std::uint8_t Byte11;     // 11
    // 12 (Defaults +156): bit 0 read by the face light angle and the inactive dark specular test.
    std::uint8_t Byte12;
    // 13 (Defaults +157): bit 0 read by the inactive dark specular test of the base that always dims.
    std::uint8_t Byte13;
    std::uint8_t Byte14;     // 14
    // 16: an empty Swift Set. Apple's word is the address of the runtime's empty-set singleton;
    // here it stays null, and the test does not compare it.
    const void* EmptySet;
    std::uint64_t Word24;    // 24
    // 32: an empty Swift Array, the address of the runtime's empty-array storage in Apple's
    // process; null here, not compared.
    const void* EmptyArray;
    std::uint8_t Byte40;     // 40
    std::uint8_t Byte41;     // 41
    std::uint8_t Byte42;     // 42
    std::uint8_t Byte43;     // 43
    std::uint64_t Word48;    // 48
    std::uint8_t Byte56;     // 56
    std::uint64_t Word64;    // 64
    std::uint8_t Byte72;     // 72
    std::uint8_t Byte73;     // 73
    std::uint8_t Byte74;     // 74
    std::uint8_t Byte75;     // 75
    std::uint8_t Byte76;     // 76
    std::uint32_t Word80;    // 80
    std::uint8_t Byte84;     // 84
    std::uint8_t Byte85;     // 85
    std::uint64_t Word88;    // 88
    std::uint32_t Word96;    // 96
    std::uint8_t Byte100;    // 100
    std::uint8_t Byte101;    // 101
};

static_assert(offsetof(DefaultsSettings, Byte12) == 12);
static_assert(offsetof(DefaultsSettings, EmptySet) == 16);
static_assert(offsetof(DefaultsSettings, EmptyArray) == 32);
static_assert(offsetof(DefaultsSettings, Byte40) == 40);
static_assert(offsetof(DefaultsSettings, Word48) == 48);
static_assert(offsetof(DefaultsSettings, Word64) == 64);
static_assert(offsetof(DefaultsSettings, Word80) == 80);
static_assert(offsetof(DefaultsSettings, Word88) == 88);
static_assert(offsetof(DefaultsSettings, Byte101) == 101);
static_assert(sizeof(DefaultsSettings) == 104);

// The settings of a customer install.
DefaultsSettings CustomerDefaultsSettings();

// The settings the Defaults singleton holds in this process: a customer install's, whose observer
// is null, so its bytes are read plainly.
const DefaultsSettings& SharedDefaultsSettings();

} // namespace Glassier::Material::Recipe
