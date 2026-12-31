#include "Program.h"

#include <Glassier/Platform/MappedFile.h>

#include <algorithm>
#include <cstring>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

namespace Shard {

namespace {

using Bytes = std::span<const std::uint8_t>;

// A number at `at`; 0 past the end.
template <typename T> std::uint64_t Little(Bytes from, std::uint64_t at) {
    T number{};
    if (at <= from.size() && sizeof(T) <= from.size() - at) std::memcpy(&number, from.data() + at, sizeof number);
    return number;
}

std::set<std::string> Words(Bytes section) {
    std::set<std::string> words;
    for (auto at = section.begin(); at != section.end();) {
        const auto end = std::find(at, section.end(), std::uint8_t(0));
        if (end != at) words.emplace(at, end);
        at = std::find_if(end, section.end(), [](std::uint8_t byte) { return byte != 0; });
    }
    return words;
}

// A program of Linux, of 64 bits: the sections' names are in a section of their own.
Uses UsesOfElf(Bytes bytes) {
    Uses uses;
    const std::uint64_t table = Little<std::uint64_t>(bytes, 40), each = Little<std::uint16_t>(bytes, 58), count = Little<std::uint16_t>(bytes, 60);
    const std::uint64_t names = Little<std::uint64_t>(bytes, table + each * Little<std::uint16_t>(bytes, 62) + 24);
    for (std::uint64_t i = 0; i < count; ++i) {
        const std::uint64_t at = table + each * i, name = names + Little<std::uint32_t>(bytes, at), from = Little<std::uint64_t>(bytes, at + 24), size = Little<std::uint64_t>(bytes, at + 32);
        if (name >= bytes.size() || from > bytes.size() || size > bytes.size() - from) continue;
        const std::uint8_t* const first = bytes.data() + name;
        const std::string_view called(reinterpret_cast<const char*>(first), static_cast<std::size_t>(std::find(first, bytes.data() + bytes.size(), std::uint8_t(0)) - first));
        if (called == "glsym") uses.symbols = Words(bytes.subspan(from, size));
        if (called == "glfile") uses.files = Words(bytes.subspan(from, size));
    }
    return uses;
}

} // namespace

std::optional<Uses> UsesOf(const std::filesystem::path& program, std::string* error) {
    const std::unique_ptr<Glassier::Platform::MappedFile> file = Glassier::Platform::MappedFile::Open(program, error);
    if (!file) return std::nullopt;
    const Bytes bytes = file->Bytes();
    if (Little<std::uint32_t>(bytes, 0) == 0x464c457f) return UsesOfElf(bytes);
    const std::uint64_t head = Little<std::uint32_t>(bytes, 60);
    if (Little<std::uint32_t>(bytes, head) != 0x4550) {   // "PE"
        if (error != nullptr) *error = program.string() + " is not a program of Windows nor of Linux";
        return std::nullopt;
    }
    Uses uses;
    const std::uint64_t count = Little<std::uint16_t>(bytes, head + 6), table = head + 24 + Little<std::uint16_t>(bytes, head + 20);
    for (std::uint64_t i = 0; i < count; ++i) {
        const std::uint64_t at = table + 40 * i;
        if (at + 40 > bytes.size()) break;
        const std::string_view name(reinterpret_cast<const char*>(bytes.data() + at), 8);
        const std::uint64_t size = std::min(Little<std::uint32_t>(bytes, at + 8), Little<std::uint32_t>(bytes, at + 16)), from = Little<std::uint32_t>(bytes, at + 20);
        if (from > bytes.size() || size > bytes.size() - from) continue;
        if (name.starts_with(".glsym")) uses.symbols = Words(bytes.subspan(from, size));
        if (name.starts_with(".glfile")) uses.files = Words(bytes.subspan(from, size));
    }
    return uses;
}

std::optional<std::uint64_t> ArchiveIn(const Remote& remote, std::string* error) {
    const auto refuse = [&](const char* why) {
        if (error != nullptr && error->empty()) *error = why;
        return std::nullopt;
    };
    const std::uint64_t size = remote.Size(error);
    if (size < 1 << 16) return refuse("the release's file does not say its size");
    // The end of the zip leads to its end in 64 bits, and that to its table.
    const std::optional<std::vector<std::uint8_t>> end = remote.Part(size - (1 << 16), 1 << 16, error);
    if (!end) return std::nullopt;
    static constexpr std::uint8_t kLocator[] = {'P', 'K', 6, 7};
    const auto locator = std::ranges::find_end(*end, kLocator);
    if (locator.empty()) return refuse("the release's file is not a zip of 64 bits");
    const std::optional<std::vector<std::uint8_t>> record = remote.Part(Little<std::uint64_t>(*end, static_cast<std::uint64_t>(locator.begin() - end->begin()) + 8), 56, error);
    if (!record) return std::nullopt;
    const std::uint64_t length = Little<std::uint64_t>(*record, 40);
    if (length > 1 << 24) return refuse("the release's file has too long a table");
    const std::optional<std::vector<std::uint8_t>> table = remote.Part(Little<std::uint64_t>(*record, 48), length, error);
    if (!table) return std::nullopt;
    std::uint64_t largest = 0, where = 0;
    for (std::uint64_t at = 0; Little<std::uint32_t>(*table, at) == 0x02014b50;) {
        std::uint64_t packed = Little<std::uint32_t>(*table, at + 20), raw = Little<std::uint32_t>(*table, at + 24), local = Little<std::uint32_t>(*table, at + 42);
        const std::uint64_t name = Little<std::uint16_t>(*table, at + 28), extra = Little<std::uint16_t>(*table, at + 30), comment = Little<std::uint16_t>(*table, at + 32);
        // Those too large for 32 bits are in the extra field of kind 1, in this order.
        for (std::uint64_t field = at + 46 + name; field + 4 <= at + 46 + name + extra; field += 4 + Little<std::uint16_t>(*table, field + 2)) {
            if (Little<std::uint16_t>(*table, field) != 1) continue;
            std::uint64_t next = field + 4;
            for (std::uint64_t* const number : {&raw, &packed, &local})
                if (*number == 0xffffffff) *number = Little<std::uint64_t>(*table, next), next += 8;
        }
        if (Little<std::uint16_t>(*table, at + 10) == 0 && raw > largest) largest = raw, where = local;
        at += 46 + name + extra + comment;
    }
    if (largest == 0) return refuse("the release's file has no image stored as it is");
    const std::optional<std::vector<std::uint8_t>> local = remote.Part(where, 30, error);
    if (!local) return std::nullopt;
    return where + 30 + Little<std::uint16_t>(*local, 26) + Little<std::uint16_t>(*local, 28);
}

} // namespace Shard
