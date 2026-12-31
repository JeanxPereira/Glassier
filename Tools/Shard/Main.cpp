// Shard: what a program over Glassier must have of macOS, and nothing else.
//   Shard Fetch <recipe or map> [assets root]                     what is missing of it, from Apple's server
//   Shard Recipe <program> <map> <assets root> <recipe>           what the program uses of the map, read from the program itself
//   Shard Show <recipe or map>                                   what it says, in words
//   Shard List <map> <depth> <folder>...                          the files the map's release has in its folders, `depth` folders down
//   Shard Take <map> <folder here> <path>...                      files of it, and folders whole, to read them: put at their paths under the folder
//   Shard Map <release's address> <build> <assets root> <map>     where a release has each file of an assets root

#include "Disk.h"
#include "Program.h"

#include <Shard/Catalog.h>
#include <Shard/Shard.h>

#include <Glassier/Platform/MappedFile.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <fstream>
#include <functional>
#include <iostream>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <system_error>
#include <thread>

namespace {

namespace fs = std::filesystem;
using namespace Shard;

int Fail(const std::string& why) {
    std::fprintf(stderr, "Shard: %s\n", why.c_str());
    return 1;
}

double Megabytes(std::uint64_t bytes) { return static_cast<double>(bytes) / 1e6; }

int FetchAll(const fs::path& from, const fs::path& root) {
    std::string error;
    const std::optional<Recipe> recipe = Read(from, &error);
    if (!recipe) return Fail(error);
    const Recipe missing = Missing(*recipe, root);
    if (Nothing(missing)) return std::printf("Shard: nothing is missing in %s\n", root.string().c_str()), 0;
    const std::uint64_t weight = Weight(missing);
    std::printf("Shard: %zu files of macOS %s, %.1f MB from Apple, into %s\n", missing.files.size(), recipe->build.c_str(), Megabytes(weight), root.string().c_str());
    Progress progress;
    const auto start = std::chrono::steady_clock::now();
    const bool made = Fetch(missing, root, &progress, &error);
    if (!made) return Fail(error);
    std::printf("Shard: done in %.1f s\n", std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
    return 0;
}

int MakeRecipe(const fs::path& program, const fs::path& from, const fs::path& root, const fs::path& to) {
    std::string error;
    const std::optional<Recipe> map = Read(from, &error);
    if (!map) return Fail(error);
    const std::optional<Uses> uses = UsesOf(program, &error);
    if (!uses) return Fail(error);
    Recipe recipe;
    recipe.build = map->build, recipe.url = map->url, recipe.archive = map->archive;
    std::set<std::string> taken, folders;
    const std::string name = program.stem().string();
    for (const std::string& use : uses->files) {
        const std::size_t star = use.find("*.lproj");
        const std::string_view folder = std::string_view(use).substr(0, star == use.npos ? use.size() : star);
        const bool all = star == use.npos && use.ends_with('/');
        bool found = false;
        for (const std::string& empty : map->folders)
            if (empty.starts_with(folder) && (all || (star != use.npos && empty.ends_with(".lproj") && empty.find('/', folder.size()) == empty.npos))) folders.insert(empty), found = true;
        for (const File& file : map->files) {
            const std::string_view path = file.path;
            if (star != use.npos) {
                // The languages a bundle has are its folders' names.
                const std::size_t end = path.starts_with(folder) ? path.find('/', folder.size()) : path.npos;
                if (end != path.npos && path.substr(0, end).ends_with(".lproj")) folders.emplace(path.substr(0, end)), found = true;
            } else if (all ? path.starts_with(folder) : path == folder) {
                found = true;
                if (std::ranges::contains(recipe.files, file.path, &File::path)) continue;
                File& took = recipe.files.emplace_back(file);
                if (!path.contains("/SFSymbols.framework/")) continue;
                const fs::path catalog = root / file.path;
                took.cut = TakeSymbols(catalog, catalog.parent_path() / "name_aliases.strings", uses->symbols, &taken, &error);
                if (!took.cut) return Fail(error);
                std::set<std::uint32_t> needed;
                for (const Drawing& drawing : took.cut->drawings)
                    for (std::uint64_t i = drawing.from / kChunkSize; i <= (drawing.from + drawing.size - 1) / kChunkSize; ++i) needed.insert(static_cast<std::uint32_t>(i));
                std::erase_if(took.chunks, [&](const Chunk& chunk) { return !needed.contains(chunk.index); });
            }
        }
        if (!found) std::printf("%s: %s is not in the system's image, and has to be brought another way\n", name.c_str(), use.c_str());
    }
    for (const std::string& symbol : uses->symbols)
        if (!taken.empty() && !taken.contains(symbol)) std::printf("%s: no catalog has the symbol %s\n", name.c_str(), symbol.c_str());
    recipe.folders.assign(folders.begin(), folders.end());
    for (const std::uint32_t index : BlocksOf(recipe.files)) {
        const Block* const block = map->Find(index);
        if (block == nullptr) return Fail("the map has no block " + std::to_string(index));
        recipe.blocks.push_back(*block);
    }
    if (!Write(recipe, to, &error)) return Fail(error);
    std::printf("%s: %zu files and %zu symbols of macOS %s, %.1f MB from Apple\n", name.c_str(), recipe.files.size(), taken.size(), recipe.build.c_str(), Megabytes(Weight(recipe)));
    return 0;
}

int MakeMap(const std::string& url, const std::string& build, const fs::path& root, const fs::path& to) {
    std::string error;
    const std::unique_ptr<Remote> remote = Remote::Open(url, &error);
    const std::optional<std::uint64_t> at = remote ? ArchiveIn(*remote, &error) : std::nullopt;
    const std::unique_ptr<Archive> archive = at ? Archive::Open(*remote, *at, &error) : nullptr;
    std::optional<std::vector<Block>> blocks = archive ? archive->Index(*remote, &error) : std::nullopt;
    if (!blocks) return Fail(error);
    Image image(*remote, *archive, std::move(*blocks));
    Volume volume(image);
    Recipe map;
    map.build = build, map.url = url, map.archive = *at;
    std::vector<std::string> paths;
    for (const auto& entry : fs::recursive_directory_iterator(root / "System")) {
        const std::string path = fs::relative(entry.path(), root).generic_string();
        if (entry.is_regular_file()) paths.push_back(path);
        else if (entry.is_directory() && fs::is_empty(entry.path())) map.folders.push_back(path);
    }
    std::ranges::sort(map.folders);
    std::ranges::sort(paths);
    for (const std::string& path : paths) {
        std::optional<File> file = volume.Locate(path);
        if (!file) {
            std::printf("Shard: %s is not in the system's image\n", path.c_str());
            continue;
        }
        const std::unique_ptr<Glassier::Platform::MappedFile> here = Glassier::Platform::MappedFile::Open(root / path, &error);
        if (!here) return Fail(error);
        if (here->Bytes().size() != file->size) return Fail(path + " is of another release: it is not of the image's size");
        file->mark = Crypto::MarkOf(here->Bytes());
        map.files.push_back(std::move(*file));
    }
    for (const std::uint32_t index : BlocksOf(map.files)) map.blocks.push_back(image.Blocks()[index]);
    if (!Write(map, to, &error)) return Fail(error);
    std::printf("Shard: %zu files of macOS %s in %zu blocks, %.1f MB from Apple\n", map.files.size(), build.c_str(), map.blocks.size(), Megabytes(Weight(map)));
    return 0;
}

template <typename Bytes> std::string Hex(const Bytes& bytes) {
    std::string text;
    for (const std::uint8_t byte : bytes) text += "0123456789abcdef"[byte >> 4], text += "0123456789abcdef"[byte & 15];
    return text;
}

int Show(const fs::path& from) {
    std::string error;
    const std::optional<Recipe> recipe = Read(from, &error);
    if (!recipe) return Fail(error);
    std::ostream& out = std::cout;
    out << "image " << recipe->build << ' ' << recipe->archive << ' ' << recipe->url << '\n';
    for (const Block& block : recipe->blocks) out << "block " << block.index << ' ' << block.at << ' ' << block.packed << ' ' << block.raw << ' ' << Hex(block.mark) << '\n';
    for (const std::string& folder : recipe->folders) out << "folder " << folder << '\n';
    for (const File& file : recipe->files) {
        out << "file " << file.size << ' ' << (file.packed ? 1 : 0) << ' ' << Hex(file.mark) << ' ' << file.path << '\n';
        for (const Chunk& chunk : file.chunks) {
            out << "at " << chunk.index;
            for (const Span& span : chunk.spans) out << ' ' << span.at << ' ' << span.size;
            out << '\n';
        }
        if (!file.cut) continue;
        out << "format " << Hex(file.cut->format) << '\n';
        for (const auto& [name, value] : file.cut->names) out << "name " << Hex(value) << ' ' << name << '\n';
        for (const Drawing& drawing : file.cut->drawings) out << "drawing " << drawing.from << ' ' << drawing.size << ' ' << Hex(drawing.key) << '\n';
    }
    return 0;
}

// A release open to be read from Apple's server.
struct Release {
    std::unique_ptr<Remote> remote;
    std::unique_ptr<Archive> archive;
    std::unique_ptr<Image> image;
    std::unique_ptr<Volume> volume;
};

Release OpenRelease(const fs::path& from) {
    std::string error;
    Release release;
    const std::optional<Recipe> map = Read(from, &error);
    if (map) release.remote = Remote::Open(map->url, &error);
    if (release.remote) release.archive = Archive::Open(*release.remote, map->archive, &error);
    std::optional<std::vector<Block>> blocks = release.archive ? release.archive->Index(*release.remote, &error) : std::nullopt;
    if (!blocks) throw std::runtime_error(error);
    release.image = std::make_unique<Image>(*release.remote, *release.archive, std::move(*blocks));
    release.volume = std::make_unique<Volume>(*release.image);
    return release;
}

// `each` is told every file under `path`, folders `depth` down told themselves with a slash.
void Walk(Volume& volume, const std::string& path, int depth, const std::function<void(const std::string&)>& each) {
    const auto names = volume.Names(path);
    if (!names) throw std::runtime_error(path + " is not in the system's image");
    for (const Volume::Name& name : *names) {
        const std::string whole = path.empty() ? name.name : path + "/" + name.name;
        if (!name.folder) each(whole);
        else if (depth > 0) Walk(volume, whole, depth - 1, each);
        else each(whole + "/");
    }
}

int List(const std::vector<std::string>& words) {
    const Release release = OpenRelease(words[1]);
    for (std::size_t i = 3; i < words.size(); ++i) Walk(*release.volume, words[i], std::atoi(words[2].c_str()), [](const std::string& path) { std::printf("%s\n", path.c_str()); });
    return 0;
}

int Take(const std::vector<std::string>& words) {
    const Release release = OpenRelease(words[1]);
    const fs::path root = words[2];
    const auto take = [&](const std::string& path) {
        const std::optional<File> file = release.volume->Locate(path);
        if (!file) throw std::runtime_error(path + " is not in the system's image");
        std::string why;
        fs::create_directories((root / path).parent_path());
        std::ofstream out(root / path, std::ios::binary);
        for (const Chunk& chunk : file->chunks) {
            Crypto::Buffer bytes;
            for (const Span& span : chunk.spans) {
                const Crypto::Buffer more = release.image->Read(span.at, span.size);
                bytes.insert(bytes.end(), more.begin(), more.end());
            }
            const std::uint64_t size = std::min(kChunkSize, file->size - chunk.index * kChunkSize);
            std::optional<Crypto::Buffer> piece = file->packed ? UnpackChunk(bytes, size, &why) : std::optional(std::move(bytes));
            if (!piece) throw std::runtime_error(path + ": " + why);
            out.write(reinterpret_cast<const char*>(piece->data()), static_cast<std::streamsize>(piece->size()));
        }
        out.close();
        if (!out) throw std::runtime_error("cannot write " + (root / path).string());
        std::printf("%10llu %s\n", static_cast<unsigned long long>(file->size), path.c_str());
    };
    for (std::size_t i = 3; i < words.size(); ++i) {
        const std::string& path = words[i];
        const std::size_t slash = path.rfind('/');
        const auto beside = release.volume->Names(slash == path.npos ? "" : path.substr(0, slash));
        const auto one = beside ? std::ranges::find(*beside, path.substr(slash == path.npos ? 0 : slash + 1), &Volume::Name::name) : decltype(beside->begin()){};
        if (!beside || one == beside->end()) return Fail(path + " is not in the system's image");
        if (one->folder) Walk(*release.volume, path, 64, take);
        else take(path);
    }
    return 0;
}

} // namespace

int main(int argc, char** argv) try {
    const std::vector<std::string> words(argv + 1, argv + argc);
    const std::string command = words.empty() ? "" : words[0];
    if (command == "Map" && words.size() == 5) return MakeMap(words[1], words[2], words[3], words[4]);
    if (command == "Recipe" && words.size() == 5) return MakeRecipe(words[1], words[2], words[3], words[4]);
    if (command == "Show" && words.size() == 2) return Show(words[1]);
    if (command == "List" && words.size() > 3) return List(words);
    if (command == "Take" && words.size() > 3) return Take(words);
    if (command == "Fetch" && (words.size() == 2 || words.size() == 3)) {
        const char* const local = std::getenv("LOCALAPPDATA");
        if (words.size() == 2 && local == nullptr) return Fail("there is no LOCALAPPDATA: name the assets root");
        return FetchAll(words[1], words.size() == 3 ? fs::path(words[2]) : fs::path(local) / "Glassier/Assets");
    }
    std::fprintf(stderr, "Shard Fetch <recipe or map> [assets root]\nShard Recipe <program> <map> <assets root> <recipe>\nShard Show <recipe or map>\nShard List <map> <depth> <folder>...\nShard Take <map> <folder here> <path>...\nShard Map <release's address> <build> <assets root> <map>\n");
    return 2;
} catch (const std::exception& failed) {
    return Fail(failed.what());
}
