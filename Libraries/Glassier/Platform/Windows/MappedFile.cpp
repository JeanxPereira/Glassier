#include <Glassier/Platform/MappedFile.h>

#include <windows.h>

namespace Glassier::Platform {

//@re D CoreUI BOMStorageOpenWithSys
std::unique_ptr<MappedFile> MappedFile::Open(const std::filesystem::path& path, std::string* error) {
    // The whole file, read-only and private, the handle closed once the view exists (Notes\CoreUI\AssetCatalog26B131.md, R1).
    const auto fail = [&](const char* what) -> std::unique_ptr<MappedFile> {
        if (error != nullptr) *error = std::string(what) + ": " + path.string() + " (error " + std::to_string(GetLastError()) + ")";
        return nullptr;
    };
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return fail("cannot open");
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file, &size)) {
        CloseHandle(file);
        return fail("cannot size");
    }
    std::unique_ptr<MappedFile> mapped(new MappedFile());
    if (size.QuadPart == 0) {
        CloseHandle(file);
        return mapped;
    }
    HANDLE mapping = CreateFileMappingW(file, nullptr, PAGE_READONLY, 0, 0, nullptr);
    CloseHandle(file);
    if (mapping == nullptr) return fail("cannot map");
    void* view = MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0);
    CloseHandle(mapping);
    if (view == nullptr) return fail("cannot view");
    mapped->data_ = static_cast<const std::uint8_t*>(view);
    mapped->size_ = static_cast<std::size_t>(size.QuadPart);
    mapped->mapping_ = view;
    return mapped;
}

//@own: unmaps the view
MappedFile::~MappedFile() {
    if (mapping_ != nullptr) UnmapViewOfFile(mapping_);
}

} // namespace Glassier::Platform
