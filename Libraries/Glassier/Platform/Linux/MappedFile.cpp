#include <Glassier/Platform/MappedFile.h>

#include <cerrno>
#include <cstring>

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace Glassier::Platform {

//@re D CoreUI BOMStorageOpenWithSys
std::unique_ptr<MappedFile> MappedFile::Open(const std::filesystem::path& path, std::string* error) {
    // The whole file, read-only and private, the descriptor closed once the mapping exists (Notes\CoreUI\AssetCatalog26B131.md, R1).
    const auto fail = [&](const char* what) -> std::unique_ptr<MappedFile> {
        if (error != nullptr) *error = std::string(what) + ": " + path.string() + " (" + std::strerror(errno) + ")";
        return nullptr;
    };
    const int file = open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (file < 0) return fail("cannot open");
    struct stat about{};
    if (fstat(file, &about) != 0) {
        fail("cannot size");
        close(file);
        return nullptr;
    }
    std::unique_ptr<MappedFile> mapped(new MappedFile());
    if (about.st_size == 0) {
        close(file);
        return mapped;
    }
    void* view = mmap(nullptr, static_cast<std::size_t>(about.st_size), PROT_READ, MAP_PRIVATE, file, 0);
    close(file);
    if (view == MAP_FAILED) return fail("cannot map");
    mapped->data_ = static_cast<const std::uint8_t*>(view);
    mapped->size_ = static_cast<std::size_t>(about.st_size);
    mapped->mapping_ = view;
    return mapped;
}

//@own: unmaps the view
MappedFile::~MappedFile() {
    if (mapping_ != nullptr) munmap(mapping_, size_);
}

} // namespace Glassier::Platform
