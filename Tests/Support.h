#pragma once

// What the test files share: the bytes of a reference and the words it is written in, and a label measure without a font.
#include <Glassier/Components/LabelMeasure.h>

#include <bit>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

inline std::vector<std::uint8_t> ReadAll(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

inline std::vector<float> ReadFloats(const std::filesystem::path& path) {
    const std::vector<std::uint8_t> bytes = ReadAll(path);
    std::vector<float> values(bytes.size() / sizeof(float));
    std::memcpy(values.data(), bytes.data(), values.size() * sizeof(float));
    return values;
}

// The bytes two hexadecimal digits each write.
inline std::vector<std::uint8_t> FromHex(const std::string& hex) {
    std::vector<std::uint8_t> bytes;
    for (std::size_t i = 0; i + 1 < hex.size(); i += 2) bytes.push_back(static_cast<std::uint8_t>(std::stoul(hex.substr(i, 2), nullptr, 16)));
    return bytes;
}

// A double and the word a reference writes it as.
inline std::uint64_t Bits(double value) {
    return std::bit_cast<std::uint64_t>(value);
}
inline double FromBits(const std::string& hex) {
    return std::bit_cast<double>(static_cast<std::uint64_t>(std::stoull(hex, nullptr, 16)));
}

// A line of text as wide as its bytes times the advance and 16 points tall.
template <int kAdvance>
class Monospaced : public Glassier::Components::LabelMeasure {
public:
    Glassier::Size Measure(const std::string& utf8, double, double, std::vector<std::string>&) const override {
        return {static_cast<double>(kAdvance) * static_cast<double>(utf8.size()), 16.0};
    }
};
using FixedMeasure = Monospaced<7>;
using WideMeasure = Monospaced<10>;
