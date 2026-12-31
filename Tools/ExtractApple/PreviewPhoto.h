#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// The reader of the photograph AppearancePreferencesFramework keeps inside its binary (Notes Settings\LiquidGlassPreview.md,
// "The embedded photograph"): a base64 literal of 853872 characters at 0x2612f6130 whose data is a HEIF file with every byte
// 16 more than the file's (sub_2612D6674 makes Data(base64Encoded:), sub_2612D24FC subtracts 16 from each byte, sub_2612D28CC
// makes the NSImage). The literal is found in the shared cache file that holds the framework's strings, and decoded here.
namespace PreviewPhoto {

// The literal's first 32 characters and its length, as read at 0x2612f6130 (the length is the immediate 0xD0770 of sub_2612D6674).
inline constexpr const char* kLiteralPrefix = "EBAQKHaEiYB4dXmIEBAQEHh1eYh9eXZB";
inline constexpr std::size_t kLiteralLength = 853872;

// The first run of `length` characters in `file` that begins with `prefix`; false when there is none.
bool FindLiteral(const std::vector<std::uint8_t>& file, const std::string& prefix, std::size_t length, std::string* literal);

// base64 decoded, then each byte less 16 (the framework's own decoding). False, with the reason, for a character outside base64.
bool DecodeLiteral(const std::string& literal, std::vector<std::uint8_t>* bytes, std::string* error);

// Whether `bytes` begin as a HEIF file does: a box of size at least 8 whose type is "ftyp".
bool LooksLikeHeif(const std::vector<std::uint8_t>& bytes);

// The photograph decoded to straight 8-bit sRGB PNG at `path` with the platform's HEIF decoder (WIC on Windows). False, with the
// reason, when the decoder is absent or refuses it.
bool WriteHeifAsPng(const std::vector<std::uint8_t>& heif, const std::string& path, std::string* error);

} // namespace PreviewPhoto
