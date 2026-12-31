// R14 (Matrix26B131.md): CA::Mat4Impl::mat4_invert, mat4_unapply_inverse_to_point2, mat4_unapply_inverse_to_rect, the three
// predicates and CA::Rect::unapply_transform through a matrix. The expected values are Apple's own code under the emulator
// (`re judge QuartzCore`, build 26B131), written as bit patterns: a plain `a * b + c` instead of a fused operation fails them.

#include <doctest/doctest.h>

#include <Glassier/Material/Transform.h>
#include <Glassier/Render/Filter.h>

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <stdexcept>

namespace {

namespace F = Glassier::Material::Filter;
namespace M4 = Glassier::Material::Filter::Mat4Impl;

using Bits16 = std::array<std::uint64_t, 16>;
using Bits4 = std::array<std::uint64_t, 4>;
using Bits2 = std::array<std::uint64_t, 2>;

template <std::size_t N>
std::array<double, N> Doubles(const std::array<std::uint64_t, N>& bits) {
    std::array<double, N> out {};
    for (std::size_t i = 0; i < N; ++i) out[i] = std::bit_cast<double>(bits[i]);
    return out;
}

// Equal bit for bit; a NaN matches any NaN (the hardware's default NaN carries a sign the judge's does not).
template <std::size_t N>
bool Same(const std::array<double, N>& got, const std::array<std::uint64_t, N>& want) {
    for (std::size_t i = 0; i < N; ++i) {
        const double w = std::bit_cast<double>(want[i]);
        if (std::isnan(w) ? !std::isnan(got[i]) : std::bit_cast<std::uint64_t>(got[i]) != want[i]) return false;
    }
    return true;
}

// Generated from re judge QuartzCore on 26B131: Apple's own code under the emulator (mat4_invert 0x18dd0b80c, mat4_unapply_inverse_to_point2 0x18dd0bcb8,
// mat4_unapply_inverse_to_rect 0x18dd0bb7c, Rect::unapply_transform 0x18dd924e0). Doubles as bit patterns.
struct InvertCase { const char* name; Bits16 in; unsigned result; Bits16 out; };
const InvertCase kInvert[] = {
    {"affine a", {0xc000517c99fc6a30ull, 0x4007d28d9b64af1cull, 0x0000000000000000ull, 0x0000000000000000ull, 0xc005ef37eef2a22dull, 0xc005c335313f4bc2ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x3ff0000000000000ull, 0x0000000000000000ull, 0x40426592a67cbce6ull, 0x402454b5d5cae950ull, 0x0000000000000000ull, 0x3ff0000000000000ull}, 1, {0xbfc9642421aba452ull, 0xbfcbcb6a46f05667ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x3fc9977d78146dcdull, 0xbfc30a0892d58f87ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x3ff0000000000000ull, 0x0000000000000000ull, 0x401510a2c3d41c96ull, 0x402300d028964575ull, 0x0000000000000000ull, 0x3ff0000000000000ull}},
    {"affine b", {0xbfd12028cd72c2e0ull, 0x3fe5cb71b005f0b0ull, 0x0000000000000000ull, 0x0000000000000000ull, 0xc0048ba66131a722ull, 0x3fea66a307c06c90ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x3ff0000000000000ull, 0x0000000000000000ull, 0x4022015fdceb4980ull, 0xc04ade6557578b92ull, 0x0000000000000000ull, 0x3ff0000000000000ull}, 1, {0x3fe14613652e45c5ull, 0xbfdc85184bb75a90ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x3ffae29f2abde112ull, 0xbfc668fb1717eb32ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x3ff0000000000000ull, 0x0000000000000000ull, 0x40555bf58c80e799ull, 0xc01595ff4f0f640dull, 0x0000000000000000ull, 0x3ff0000000000000ull}},
    {"affine with negative zeros", {0xbfd99752d1eefde0ull, 0x40043e8984a23ddaull, 0x8000000000000000ull, 0x0000000000000000ull, 0xbff0046652ec5eb7ull, 0x3fbf161c7ac906c0ull, 0x0000000000000000ull, 0x8000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x3ff0000000000000ull, 0x0000000000000000ull, 0xc053a9945aa3aa19ull, 0xc0535b5b449a5a84ull, 0x8000000000000000ull, 0x3ff0000000000000ull}, 1, {0x3fa905b238dbdfafull, 0xbff04b900156484aull, 0x8000000000000000ull, 0x0000000000000000ull, 0x3fd9c90ad7d98f1dull, 0xbfc49955ce69289full, 0x0000000000000000ull, 0x8000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x3ff0000000000000ull, 0x0000000000000000ull, 0x404184fb2f045082ull, 0xc05723e6a99a02ccull, 0x8000000000000000ull, 0x3ff0000000000000ull}},
    {"general 0", {0x3fe86e7b050116f0ull, 0x3fedd7d17e6e7e1cull, 0x3fff6e1beefa820cull, 0xbff36a3b3afaa689ull, 0xc001444219d80655ull, 0xbfeab9ce11122fa8ull, 0x3fc62efb3a492f10ull, 0x3feffa3db769d250ull, 0xbfebe49bd093bb80ull, 0x3ff3baf55491b6b8ull, 0xc00486e491e8393aull, 0xc006b0de7447ef98ull, 0xbff0b966799e82c2ull, 0x40006fe4a9dd277cull, 0xc005844b1b7af92aull, 0xbff69a8833d4f6b8ull}, 1, {0xbfc2ce32e7a5f00eull, 0xbfdcf3b0cf142c87ull, 0xbfabdcdaf37de713ull, 0xbfb5a4351375e01eull, 0x3fd1a0b4335858e4ull, 0xbf98d66cb6c32d26ull, 0xbfdb88d2032845c4ull, 0x3fe3856d87332531ull, 0x3fd60efae5255a50ull, 0x3fc5e65454ed5228ull, 0xbfb00721789d4833ull, 0xbfa9406f27d3366eull, 0xbfc2cd801e6a11d6ull, 0xbf9aee2f95be6268ull, 0xbfddd7045ae35bfbull, 0x3fd57e0779d9fb50ull}},
    {"general 1", {0xc00435fe26510c31ull, 0x4001280e8c7bb722ull, 0xc002a9bb3b6f6d82ull, 0xc00738783fb0cd38ull, 0xbffbd26390d7fa51ull, 0x3fe2c188d2152ff8ull, 0xbff3c554f7c81d88ull, 0x3ff7a891f80162f8ull, 0xbffe4f83e59c9503ull, 0x4007a9134af996c2ull, 0xbfe872a7be9af8f0ull, 0xbfe430cf384ba844ull, 0x3fe74291793935fcull, 0xbffe6ec76e923125ull, 0xc00610913d843dbbull, 0x3ff10d12736ab320ull}, 1, {0xbfd34bec013b96c4ull, 0xbfe3922433b802eaull, 0x3fe278a73e1d3eedull, 0x3fd79fec68c67195ull, 0xbfd00d8980cc9312ull, 0xbfd4443208305f44ull, 0x3fe6032b606b8f2eull, 0x3fc4ecf4aa6d0c8dull, 0xbf7ea961768d6768ull, 0x3fc0d8841c4b389bull, 0xbfcf412e835a4571ull, 0xbfd63e7aa607eb0aull, 0xbfd0babf3d2ffa37ull, 0x3fc8a6673191264aull, 0x3fc9ddd88ffc1614ull, 0x3fb42f066e768054ull}},
    {"general 2", {0xbff24f3efb8c7de7ull, 0xbfe4f540663b7f38ull, 0xbfe41498f4252470ull, 0xbff53b42ff0ccb98ull, 0xc00098beafd88118ull, 0xc000c1f58f49a496ull, 0x3fdcf1b8820c3600ull, 0x400456107a9c2feeull, 0x400400f9b5c01f4cull, 0xbfe8f341619dae8cull, 0x3ffa475c9c109f94ull, 0x3ff8c2d6003148a8ull, 0x3fb99f231668aa40ull, 0x400650f239da6240ull, 0xbff6d66a3e532e8eull, 0xbff09b6fba29a921ull}, 1, {0x3ff88d4271cf3f32ull, 0x3fd88c5fa4cffb79ull, 0x3ff6109019608ff2ull, 0x3ff08a43e958c213ull, 0xbffb87c9a2344b81ull, 0xbfdf6b8bbfabd670ull, 0xbff2a4857405f40eull, 0xbfe7acaa80e5f2acull, 0xc00ccdfbeb5e3761ull, 0xbff52c2cbe80b192ull, 0xc00523e894b9addbull, 0xc0049f06ccef43aeull, 0x3fde66df47e327cfull, 0x3fe1319016affd04ull, 0x3fe455af2827c2b7ull, 0x3fe629e594a7ceb0ull}},
    {"general near affine", {0x3ffc90c131417478ull, 0xbffa5e72d15252b3ull, 0xbff1cfe63e810b85ull, 0x3f50624dd2f1a9fcull, 0x3ff1bd579dbdab94ull, 0xbfbfd62959e5cda0ull, 0xc0068382da321558ull, 0xbf60624dd2f1a9fcull, 0x400016463ad11dacull, 0x3fee3b0826febad8ull, 0x3ff15b79a6fe4a14ull, 0x3f33a92a30553261ull, 0x3ff5bd07f9178090ull, 0x3ff1b564a60e3fe8ull, 0xbfead1f84958421cull, 0x3ff0000000000000ull}, 1, {0x3fc678d75139ea2dull, 0x3faa49bd05eb9f92ull, 0x3fd40bea182d6791ull, 0xbf25de54d9e1050eull, 0xbfde89ba4fc0f4fdull, 0x3fd28db5caeea455ull, 0x3fd0d74242961400ull, 0x3f500615d0e82530ull, 0x3fb709cff7d89f2eull, 0xbfd63c68c657b2b5ull, 0x3fbcba4ad9a541b7ull, 0xbf4ad25a16d1e46dull, 0x3fd75c486fdf4279ull, 0xbfe5d16859210361ull, 0xbfe3ed932974ccf5ull, 0x3feff35e9895ab2aull}},
    {"general singular z row zero", {0x4000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x4000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x3ff0000000000000ull}, 0, {0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull}},
    {"affine singular", {0x3ff0000000000000ull, 0x4000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x4000000000000000ull, 0x4010000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x3ff0000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x3ff0000000000000ull}, 0, {0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull}},
};
struct PointCase { const char* name; Bits16 matrix; Bits2 in; Bits2 out; };
const PointCase kPoint[] = {
    {"general", {0x3ff93062fd3323e8ull, 0x4007b79a124819b8ull, 0x3fe8be6adeaefad8ull, 0x3f847ae147ae147bull, 0xbfb90249bb8e7b60ull, 0xbfcc9efd4df56800ull, 0x3ff6bf51202f097cull, 0x3f947ae147ae147bull, 0xc001651992194d12ull, 0xc00594f8a2a8489cull, 0x40094133e840c7fcull, 0x3f747ae147ae147bull, 0xbffc9ed0835d22efull, 0x4006ef9d60f1b5ceull, 0xbfe057258b7d4cccull, 0x3ff0000000000000ull}, {0x3ff8000000000000ull, 0xc002000000000000ull}, {0xbfefa86365c595cfull, 0x4017277519909ae9ull}},
    {"translation: w is exactly 1", {0x3ff0000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x3ff0000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x3ff0000000000000ull, 0x0000000000000000ull, 0x4008000000000000ull, 0x4010000000000000ull, 0x0000000000000000ull, 0x3ff0000000000000ull}, {0x4014000000000000ull, 0x4018000000000000ull}, {0x4020000000000000ull, 0x4024000000000000ull}},
    {"negative w gives infinity", {0x3ff0000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x3fe0000000000000ull, 0x0000000000000000ull, 0x3ff0000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x3ff0000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x3ff0000000000000ull}, {0xc024000000000000ull, 0x4008000000000000ull}, {0xfff0000000000000ull, 0x7ff0000000000000ull}},
    {"w within 1e-6 of 1 multiplies by w", {0x3ff0013a92a30553ull, 0x3fb999999999999aull, 0x0000000000000000ull, 0x3e9421f5f40d8376ull, 0x3fc999999999999aull, 0x3ff0000000000000ull, 0x0000000000000000ull, 0x3e9ad7f29abcaf48ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x3ff0000000000000ull, 0x0000000000000000ull, 0x401c000000000000ull, 0x4020000000000000ull, 0x0000000000000000ull, 0x3ff0000000000000ull}, {0x400c000000000000ull, 0x4012000000000000ull}, {0x4026cd522aac3c9full, 0x4029b32e665b378bull}},
    {"m10 zero", {0x3ff0000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x3ff0000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x3ff0000000000000ull, 0x4000000000000000ull, 0x0000000000000000ull, 0x3ff0000000000000ull}, {0x3ff0000000000000ull, 0x3ff0000000000000ull}, {0x7ff8000000000000ull, 0x7ff8000000000000ull}},
    {"projective", {0x3ff3333333333333ull, 0x3fd3333333333333ull, 0x3fb999999999999aull, 0x3f847ae147ae147bull, 0xbfc999999999999aull, 0x3feccccccccccccdull, 0x3fc999999999999aull, 0xbf947ae147ae147bull, 0x3fb999999999999aull, 0x0000000000000000ull, 0x3ff6666666666666ull, 0x3f689374bc6a7efaull, 0x4014000000000000ull, 0xc018000000000000ull, 0x3fe0000000000000ull, 0x3ff199999999999aull}, {0x4029000000000000ull, 0xc01f000000000000ull}, {0x402f388b552c9d76ull, 0xc01abf58098b1818ull}},
};
struct RectCase { const char* name; Bits16 matrix; Bits4 in; Bits4 out; };
const RectCase kRect[] = {
    {"turned and slightly projective", {0x3ff8000000000000ull, 0x3fe0000000000000ull, 0x0000000000000000ull, 0x3f3a36e2eb1c432dull, 0xbfe0000000000000ull, 0x3ff4000000000000ull, 0x0000000000000000ull, 0x3f2a36e2eb1c432dull, 0x0000000000000000ull, 0x0000000000000000ull, 0x3ff0000000000000ull, 0x0000000000000000ull, 0x4008000000000000ull, 0xc010000000000000ull, 0x0000000000000000ull, 0x3ff0000000000000ull}, {0x4024000000000000ull, 0x4034000000000000ull, 0x403e000000000000ull, 0x4044000000000000ull}, {0xc0279f3e7cf9f3e8ull, 0x4039cb2cb2cb2cb3ull, 0x404fe2ca9a3977f5ull, 0x404f5d26e957ac64ull}},
    {"scaled and translated", {0x3fe0000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x3fd0000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x3ff0000000000000ull, 0x0000000000000000ull, 0x401c000000000000ull, 0x4022000000000000ull, 0x0000000000000000ull, 0x3ff0000000000000ull}, {0x3ff0000000000000ull, 0x4000000000000000ull, 0x4008000000000000ull, 0x4010000000000000ull}, {0x401e000000000000ull, 0x4023000000000000ull, 0x3ff8000000000000ull, 0x3ff0000000000000ull}},
    {"a width of DBL_MAX is left as it is", {0x3ff8000000000000ull, 0x3fe0000000000000ull, 0x0000000000000000ull, 0x3f3a36e2eb1c432dull, 0xbfe0000000000000ull, 0x3ff4000000000000ull, 0x0000000000000000ull, 0x3f2a36e2eb1c432dull, 0x0000000000000000ull, 0x0000000000000000ull, 0x3ff0000000000000ull, 0x0000000000000000ull, 0x4008000000000000ull, 0xc010000000000000ull, 0x0000000000000000ull, 0x3ff0000000000000ull}, {0x4024000000000000ull, 0x4034000000000000ull, 0x7fefffffffffffffull, 0x4044000000000000ull}, {0x4024000000000000ull, 0x4034000000000000ull, 0x7fefffffffffffffull, 0x4044000000000000ull}},
    {"an infinite width is left as it is", {0x3ff8000000000000ull, 0x3fe0000000000000ull, 0x0000000000000000ull, 0x3f3a36e2eb1c432dull, 0xbfe0000000000000ull, 0x3ff4000000000000ull, 0x0000000000000000ull, 0x3f2a36e2eb1c432dull, 0x0000000000000000ull, 0x0000000000000000ull, 0x3ff0000000000000ull, 0x0000000000000000ull, 0x4008000000000000ull, 0xc010000000000000ull, 0x0000000000000000ull, 0x3ff0000000000000ull}, {0x4024000000000000ull, 0x4034000000000000ull, 0x7ff0000000000000ull, 0x4044000000000000ull}, {0x4024000000000000ull, 0x4034000000000000ull, 0x7ff0000000000000ull, 0x4044000000000000ull}},
    {"a corner behind the plane: infinite result", {0x3ff0000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x3f847ae147ae147bull, 0x0000000000000000ull, 0x3ff0000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x3ff0000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x3ff0000000000000ull}, {0xc069000000000000ull, 0x0000000000000000ull, 0x4072c00000000000ull, 0x4044000000000000ull}, {0xffdfffffffffffffull, 0xffdfffffffffffffull, 0x7fefffffffffffffull, 0x7fefffffffffffffull}},
    {"m10 zero: not finite", {0x3ff0000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x3ff0000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x3ff0000000000000ull}, {0x3ff0000000000000ull, 0x4000000000000000ull, 0x4008000000000000ull, 0x4010000000000000ull}, {0xffdfffffffffffffull, 0xffdfffffffffffffull, 0x7fefffffffffffffull, 0x7fefffffffffffffull}},
    {"turned", {0x3ff0000000000000ull, 0x4000000000000000ull, 0x0000000000000000ull, 0x3f50624dd2f1a9fcull, 0xc000000000000000ull, 0x3ff0000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x3ff0000000000000ull, 0x0000000000000000ull, 0x3ff0000000000000ull, 0x3ff0000000000000ull, 0x0000000000000000ull, 0x3ff0000000000000ull}, {0xc014000000000000ull, 0xc014000000000000ull, 0x4024000000000000ull, 0x4024000000000000ull}, {0xc02c2405254e78ecull, 0xc02c2405254e78ecull, 0x403dfda1c6df46a7ull, 0x403dfda1c6df46a7ull}},
};
const RectCase kTransform[] = {
    {"through a Transform with the matrix bit", {0x3ff8000000000000ull, 0x3fe0000000000000ull, 0x0000000000000000ull, 0x3f3a36e2eb1c432dull, 0xbfe0000000000000ull, 0x3ff4000000000000ull, 0x0000000000000000ull, 0x3f2a36e2eb1c432dull, 0x0000000000000000ull, 0x0000000000000000ull, 0x3ff0000000000000ull, 0x0000000000000000ull, 0x4008000000000000ull, 0xc010000000000000ull, 0x0000000000000000ull, 0x3ff0000000000000ull}, {0x4024000000000000ull, 0x4034000000000000ull, 0x403e000000000000ull, 0x4044000000000000ull}, {0x4023ad8965fcd8d5ull, 0x4020973be23db694ull, 0x403bd501ac5042b2ull, 0x4041f32ac9002e73ull}},
    {"a translation matrix", {0x3ff0000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x3ff0000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x0000000000000000ull, 0x3ff0000000000000ull, 0x0000000000000000ull, 0x4008000000000000ull, 0x4010000000000000ull, 0x0000000000000000ull, 0x3ff0000000000000ull}, {0x4024000000000000ull, 0x4034000000000000ull, 0x403e000000000000ull, 0x4044000000000000ull}, {0x401c000000000000ull, 0x4030000000000000ull, 0x403e000000000000ull, 0x4044000000000000ull}},
};

constexpr std::size_t kLast = 16;

std::array<double, 16> Identity() {
    return {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
}

} // namespace

TEST_CASE("mat4_invert: bit for bit with Apple's, affine and general paths, and a singular matrix writes nothing") {
    for (const InvertCase& c : kInvert) {
        INFO(c.name);
        const std::array<double, 16> in = Doubles(c.in);
        std::array<double, 16> out {};   // zeroed as the judge gave it
        const unsigned result = M4::mat4_invert(out.data(), in.data());
        CHECK(result == c.result);
        CHECK(Same(out, c.out));
    }
}

TEST_CASE("mat4_unapply_inverse_to_point2: forward through the matrix at the z that makes z' zero, bit for bit") {
    for (const PointCase& c : kPoint) {
        INFO(c.name);
        const std::array<double, 16> m = Doubles(c.matrix);
        std::array<double, 2> p = Doubles(c.in);
        M4::mat4_unapply_inverse_to_point2(m.data(), p.data());
        CHECK(Same(p, c.out));
    }
}

TEST_CASE("mat4_unapply_inverse_to_rect: the four corners' bounds, the DBL_MAX and infinite rectangles and the infinite result") {
    for (const RectCase& c : kRect) {
        INFO(c.name);
        const std::array<double, 16> m = Doubles(c.matrix);
        std::array<double, 4> r = Doubles(c.in);
        M4::mat4_unapply_inverse_to_rect(m.data(), r.data());
        CHECK(Same(r, c.out));
    }
}

TEST_CASE("Rect::unapply_transform through a matrix: mat4_invert, then mat4_unapply_inverse_to_rect, no translation and no kind bits") {
    for (const RectCase& c : kTransform) {
        INFO(c.name);
        F::Transform t;
        t.flags = F::Transform::kMatrix | F::Transform::kScale | F::Transform::kFlipX;   // ignored under the matrix bit
        t.scale = t.scale_recip = 3.0;
        const std::array<double, 16> m = Doubles(c.matrix);
        std::memcpy(t.m, m.data(), sizeof t.m);
        const std::array<double, 4> in = Doubles(c.in);
        F::Rect r {in[0], in[1], in[2], in[3]};
        r.unapply_transform(t);
        CHECK(Same(std::array<double, 4> {r.x, r.y, r.w, r.h}, c.out));
    }
}

TEST_CASE("Rect::unapply_transform through a singular matrix is a named seam (Matrix26B131 Open 1)") {
    F::Transform t;
    t.flags = F::Transform::kMatrix;
    const std::array<double, 16> m = {2, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1};
    std::memcpy(t.m, m.data(), sizeof t.m);
    F::Rect r {1, 2, 3, 4};
    CHECK_THROWS_WITH_AS(r.unapply_transform(t), doctest::Contains("NOT VERIFIED"), std::logic_error);
    CHECK_THROWS_WITH_AS(r.unapply_transform(t), doctest::Contains("Matrix26B131 Open 1"), std::logic_error);
    // An infinite side is left as it is before anything is inverted.
    F::Rect infinite {1, 2, std::numeric_limits<double>::max(), std::numeric_limits<double>::max()};
    CHECK_NOTHROW(infinite.unapply_transform(t));
}

TEST_CASE("the predicates: exact comparisons on the elements each reads, nothing on the others") {
    using Predicate = bool (*)(const double*);
    struct Row {
        const char* name;
        Predicate test;
        std::array<int, kLast> read;   // 0: not read, 1: must be 0, 2: must be 1
    };
    const Row rows[] = {
        {"mat4_is_affine", M4::mat4_is_affine, {0, 0, 1, 1, 0, 0, 1, 1, 1, 1, 2, 1, 0, 0, 1, 2}},
        {"mat4_is_affine_with_z_translate", M4::mat4_is_affine_with_z_translate, {0, 0, 1, 1, 0, 0, 1, 1, 1, 1, 2, 1, 0, 0, 0, 2}},
        {"mat4_is_fixed_z_with_z_translate", M4::mat4_is_fixed_z_with_z_translate, {0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 2, 0, 0, 0, 0, 2}},
    };
    for (const Row& row : rows) {
        INFO(row.name);
        std::array<double, 16> base = Identity();
        base[0] = 3.5, base[1] = -2, base[4] = 0.25, base[5] = 9, base[12] = 100, base[13] = -7;   // never tested
        CHECK(row.test(base.data()));
        for (int i = 0; i < 16; ++i) {
            INFO("element " << i);
            std::array<double, 16> m = base;
            m[i] = 0.5;
            const bool reads = row.read[i] != 0;
            CHECK(row.test(m.data()) == !reads);
            m[i] = std::numeric_limits<double>::quiet_NaN();
            CHECK(row.test(m.data()) == !reads);   // a NaN fails the exact comparison
            m[i] = std::numeric_limits<double>::epsilon();   // no epsilon
            CHECK(row.test(m.data()) == !reads);
        }
        std::array<double, 16> negative = base;
        for (int i : {2, 3, 6, 7, 8, 9, 11}) negative[std::size_t(i)] = -0.0;
        negative[14] = -0.0;
        CHECK(row.test(negative.data()));   // -0.0 equals 0.0
    }
    // The translation z: free for the second and the third, not for mat4_is_affine.
    std::array<double, 16> z = Identity();
    z[14] = 5;
    CHECK_FALSE(M4::mat4_is_affine(z.data()));
    CHECK(M4::mat4_is_affine_with_z_translate(z.data()));
    CHECK(M4::mat4_is_fixed_z_with_z_translate(z.data()));
}

TEST_CASE("Rect::unapply_transform leaves a rectangle with a side of DBL_MAX or more as it is: the larger side decides (0x18dd92508)") {
    // Judged on 26B131 with a translation (10, 20) and no kind bit: both rectangles come back untouched.
    F::Transform t;
    t.m[12] = 10, t.m[13] = 20;
    F::Rect wide {1, 2, std::numeric_limits<double>::max(), 5};
    wide.unapply_transform(t);
    CHECK(wide.x == 1);
    CHECK(wide.y == 2);
    CHECK(wide.h == 5);
    F::Rect tall {1, 2, 5, std::numeric_limits<double>::infinity()};
    tall.unapply_transform(t);
    CHECK(tall.x == 1);
    CHECK(tall.y == 2);
    CHECK(tall.w == 5);
    F::Rect plain {1, 2, 5, 6};
    plain.unapply_transform(t);
    CHECK(plain.x == -9);
    CHECK(plain.y == -18);
}

TEST_CASE("test_source_requirement 2 and 3: the matrix must pass mat4_is_affine_with_z_translate and mat4_is_affine") {
    F::Transform flags;   // not a full matrix: always passes
    CHECK(Glassier::Render::TestSourceRequirement(2, flags));
    CHECK(Glassier::Render::TestSourceRequirement(3, flags));
    F::Transform t;
    t.flags = F::Transform::kMatrix;
    const std::array<double, 16> id = Identity();
    std::memcpy(t.m, id.data(), sizeof t.m);
    CHECK(Glassier::Render::TestSourceRequirement(2, t));
    CHECK(Glassier::Render::TestSourceRequirement(3, t));
    t.m[14] = 5;   // a translation z: affine with a z translate, not affine
    CHECK(Glassier::Render::TestSourceRequirement(2, t));
    CHECK_FALSE(Glassier::Render::TestSourceRequirement(3, t));
    t.m[14] = 0, t.m[3] = 0.001;
    CHECK_FALSE(Glassier::Render::TestSourceRequirement(2, t));
    CHECK_FALSE(Glassier::Render::TestSourceRequirement(3, t));
}
