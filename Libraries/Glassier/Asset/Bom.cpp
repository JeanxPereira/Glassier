#include <Glassier/Asset/Bom.h>

#include <algorithm>
#include <cstring>

namespace Glassier::Asset {

namespace {

//@own: a big-endian u32 at `at`, the BOM's own integers
std::uint32_t Big32(Bytes bytes, std::size_t at) {
    return std::uint32_t(bytes[at]) << 24 | std::uint32_t(bytes[at + 1]) << 16 | std::uint32_t(bytes[at + 2]) << 8 | std::uint32_t(bytes[at + 3]);
}

//@own: a big-endian u16 at `at`
std::uint16_t Big16(Bytes bytes, std::size_t at) { return std::uint16_t(bytes[at] << 8 | bytes[at + 1]); }

//@own: sets *error and returns nothing
template <typename T> std::optional<T> Refuse(std::string* error, const char* why) {
    if (error != nullptr) *error = why;
    return std::nullopt;
}

//@re D CoreUI _findIndexForKey
int CompareKeys(Bytes a, Bytes b) {
    // memcmp over the shorter length; on a tie the shorter key is the smaller (no callback, no collation).
    const std::size_t common = std::min(a.size(), b.size());
    if (const int order = common == 0 ? 0 : std::memcmp(a.data(), b.data(), common); order != 0) return order;
    return a.size() < b.size() ? -1 : a.size() > b.size() ? 1 : 0;
}

} // namespace

//@re D CoreUI BOMStorageOpenWithSys
std::optional<BomStore> BomStore::Open(Bytes file, std::string* error) {
    // "BOMStore", version 1, numberOfBlocks, index offset and length, variables offset and length (big endian).
    if (file.size() < 32 || std::memcmp(file.data(), "BOMStore", 8) != 0) return Refuse<BomStore>(error, "not a BOM store (no BOMStore magic)");
    if (Big32(file, 8) != 1) return Refuse<BomStore>(error, "BOM store version is not 1");
    const std::uint64_t indexAt = Big32(file, 16), indexLength = Big32(file, 20), varsAt = Big32(file, 24), varsLength = Big32(file, 28);
    if (indexAt + indexLength > file.size() || varsAt + varsLength > file.size()) return Refuse<BomStore>(error, "BOM tables lie past the file");
    BomStore store;
    store.file_ = file;
    store.index_ = file.subspan(indexAt, indexLength);
    store.variables_ = file.subspan(varsAt, varsLength);
    // _ReadBlockTable: u32 count, refused when count >> 29 or 8 * count exceeds the table.
    if (store.index_.size() < 4) return Refuse<BomStore>(error, "BOM block table is empty");
    const std::uint32_t count = Big32(store.index_, 0);
    if ((count >> 29) != 0 || 8ull * count > store.index_.size()) return Refuse<BomStore>(error, "BOM block table count is out of range");
    store.blockCount_ = count;
    if (store.variables_.size() < 4) return Refuse<BomStore>(error, "BOM variables table is empty");
    return store;
}

//@re D CoreUI BOMStorageReadFromBlock
Bytes BomStore::Block(std::uint32_t id) const {
    // Entry i at index + 4 + 8 i: (offset, length); refused past the file and for an all-ones free entry.
    if (id == 0 || id >= blockCount_) return {};
    const std::uint64_t at = Big32(index_, 4 + 8 * std::size_t(id)), length = Big32(index_, 8 + 8 * std::size_t(id));
    if (at == 0xffffffffu || at + length > file_.size()) return {};
    return file_.subspan(at, length);
}

//@re D CoreUI _tocGet
std::uint32_t BomStore::Variable(std::string_view name) const {
    // u32 count, then per variable u32 block id, u8 name length, the name; a linear scan, strncmp up to 255.
    const std::uint32_t count = Big32(variables_, 0);
    std::size_t at = 4;
    for (std::uint32_t i = 0; i < count && at + 5 <= variables_.size(); ++i) {
        const std::uint32_t block = Big32(variables_, at);
        const std::size_t length = variables_[at + 4];
        if (at + 5 + length > variables_.size()) return 0;
        const std::string_view candidate(reinterpret_cast<const char*>(variables_.data() + at + 5), length);
        if (candidate == name.substr(0, 255)) return block < blockCount_ ? block : 0;
        at += 5 + length;
    }
    return 0;
}

//@re D CoreUI _BOMTreeOpen
std::optional<BomTree> BomTree::Open(const BomStore& store, std::uint32_t header, std::string* error) {
    // 'tree', version 1, root block, page size, entry count, u8 flags (bit 0 numeric keys), u32 key size.
    const Bytes bytes = store.Block(header);
    if (bytes.size() < 25 || std::memcmp(bytes.data(), "tree", 4) != 0) return Refuse<BomTree>(error, "not a BOM tree header");
    if (Big32(bytes, 4) != 1) return Refuse<BomTree>(error, "BOM tree version is not 1");
    BomTree tree;
    tree.store_ = &store;
    tree.root_ = Big32(bytes, 8);
    tree.pageSize_ = Big32(bytes, 12);
    tree.entries_ = Big32(bytes, 16);
    tree.numeric_ = (bytes[20] & 1) != 0;
    tree.keySize_ = Big32(bytes, 21);
    if (tree.pageSize_ < 16) return Refuse<BomTree>(error, "BOM tree page size is below 16");
    return tree;
}

//@re D CoreUI BOMTreeGetValue
std::optional<Bytes> BomTree::Find(Bytes key) const {
    // _ReadPage: u16 isLeaf, u16 count, u32 forward, u32 backward, count pairs (a, b), a trailing u32, then (mapped,
    // not numeric, keySize >= 1) count inline keys of keySize bytes. A leaf pair is (value block, key block); a branch
    // pair is (child, its largest key) and the trailing u32 is the last child. _findPagesForKey descends with the
    // binary search of _findIndexForKey: the first index whose key is >= the target.
    const std::uint32_t capacity = (pageSize_ - 16) / 8;
    const bool inlineKeys = !numeric_ && keySize_ >= 1 && keySize_ != 0xffffffffu;
    std::uint32_t numericKey = 0;
    if (numeric_) {
        if (key.size() != 4) return std::nullopt;
        numericKey = Big32(key, 0);
        if (numericKey == 0) return std::nullopt;
    }
    std::uint32_t pageId = root_;
    for (int depth = 0; depth < 64; ++depth) {
        const Bytes page = store_->Block(pageId);
        if (page.size() < 16) return std::nullopt;
        const bool leaf = Big16(page, 0) != 0;
        const std::uint32_t count = Big16(page, 2);
        if (count > capacity || 12 + 8ull * count + 4 > page.size()) return std::nullopt;
        if (inlineKeys && 16 + 8ull * count + std::uint64_t(keySize_) * count > page.size()) return std::nullopt;
        const auto compareAt = [&](std::uint32_t i) {
            const std::uint32_t b = Big32(page, 12 + 8 * std::size_t(i) + 4);
            if (numeric_) return b < numericKey ? -1 : b > numericKey ? 1 : 0;
            const Bytes stored = inlineKeys ? page.subspan(16 + 8 * std::size_t(count) + std::size_t(keySize_) * i, keySize_) : store_->Block(b);
            return CompareKeys(stored, key);
        };
        std::uint32_t lo = 0, hi = count;
        while (lo < hi) {
            const std::uint32_t mid = lo + (hi - lo) / 2;
            if (compareAt(mid) < 0) lo = mid + 1;
            else hi = mid;
        }
        if (leaf) {
            if (lo >= count || compareAt(lo) != 0) return std::nullopt;
            return store_->Block(Big32(page, 12 + 8 * std::size_t(lo)));
        }
        pageId = lo < count ? Big32(page, 12 + 8 * std::size_t(lo)) : Big32(page, 12 + 8 * std::size_t(count));
    }
    return std::nullopt;
}

//@own: a build tool lists a catalog's names; CoreUI looks them up and never enumerates
void BomTree::Each(const std::function<void(Bytes key, Bytes value)>& with) const {
    // The first leaf by the first child of each branch, then the leaves by their forward links.
    std::uint32_t pageId = root_;
    Bytes page = store_->Block(pageId);
    for (int depth = 0; depth < 64 && page.size() >= 20 && Big16(page, 0) == 0; ++depth) page = store_->Block(Big32(page, 12));
    for (std::uint32_t seen = 0; seen < entries_ && page.size() >= 16;) {
        const std::uint32_t count = Big16(page, 2);
        if (count == 0 || 12 + 8ull * count > page.size()) return;
        for (std::uint32_t i = 0; i < count; ++i, ++seen) with(store_->Block(Big32(page, 16 + 8 * std::size_t(i))), store_->Block(Big32(page, 12 + 8 * std::size_t(i))));
        page = store_->Block(Big32(page, 4));
    }
}

} // namespace Glassier::Asset
