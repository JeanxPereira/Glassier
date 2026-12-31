#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>

// Apple's BOM container (the storage of an asset catalog) over bytes already in memory, read where they lie: a block is
// a view into the bytes, never a copy. Notes\CoreUI\AssetCatalog26B131.md, section 2.
namespace Glassier::Asset {

using Bytes = std::span<const std::uint8_t>;

class BomStore {
public:
    // Nothing (and *error set) when the header, the block table or the variables table is not a BOM's.
    static std::optional<BomStore> Open(Bytes file, std::string* error);

    // Block `id`; empty for the null block, an id past the table or a block outside the file.
    Bytes Block(std::uint32_t id) const;
    // The block id a variable names; 0 when there is no such variable.
    std::uint32_t Variable(std::string_view name) const;

private:
    Bytes file_, index_, variables_;
    std::uint32_t blockCount_ = 0;
};

class BomTree {
public:
    // The tree whose header is block `header`; nothing (and *error set) when it is not a tree's.
    static std::optional<BomTree> Open(const BomStore& store, std::uint32_t header, std::string* error);

    // The value stored under `key`; nothing when the key is absent. Keys compare as bytes (memcmp over the shorter
    // length, the shorter key first on a tie); a numeric tree compares the key as a big-endian u32.
    std::optional<Bytes> Find(Bytes key) const;

    // Every pair in the order of the keys, for a tool that lists them; of a tree whose keys are blocks.
    void Each(const std::function<void(Bytes key, Bytes value)>& with) const;

    std::uint32_t EntryCount() const { return entries_; }

private:
    const BomStore* store_ = nullptr;
    std::uint32_t root_ = 0, pageSize_ = 0, entries_ = 0, keySize_ = 0;
    bool numeric_ = false;
};

} // namespace Glassier::Asset
