#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>

namespace Glassier::Platform {

// A whole file mapped read-only: its bytes are the system's pages, never copied.
class MappedFile {
public:
    // Nothing (and *error set) when the file cannot be opened or mapped. An empty file maps to no bytes.
    static std::unique_ptr<MappedFile> Open(const std::filesystem::path& path, std::string* error);
    ~MappedFile();
    MappedFile(const MappedFile&) = delete;
    MappedFile& operator=(const MappedFile&) = delete;

    std::span<const std::uint8_t> Bytes() const { return {data_, size_}; }

private:
    MappedFile() = default;
    const std::uint8_t* data_ = nullptr;
    std::size_t size_ = 0;
    void* mapping_ = nullptr;
};

} // namespace Glassier::Platform
