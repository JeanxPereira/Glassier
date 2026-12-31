#include <Shard/Archive.h>

#include <Glassier/Asset/Json.h>

#include <lzfse.h>
extern "C" {
#include <lzvn_decode_base.h>
}

#include <algorithm>
#include <cstring>
#include <map>
#include <string_view>

namespace Shard {

namespace {

using Crypto::Buffer;
using Crypto::Bytes;

template <typename T> T Little(Bytes from, std::size_t at) {
    T number{};
    std::memcpy(&number, from.data() + at, sizeof number);
    return number;
}

Bytes Text(std::string_view text) { return {reinterpret_cast<const std::uint8_t*>(text.data()), text.size()}; }

// The pieces one after the other.
Buffer Joined(std::initializer_list<Bytes> pieces) {
    Buffer all;
    for (const Bytes piece : pieces) all.insert(all.end(), piece.begin(), piece.end());
    return all;
}

template <typename T> Bytes Raw(const T& number) { return {reinterpret_cast<const std::uint8_t*>(&number), sizeof number}; }

// A key of the archive's: of the one above it, a label and a number.
Buffer Derived(Bytes key, std::string_view label, std::optional<std::uint32_t> number, std::size_t size) {
    return Crypto::Expand(Crypto::Extract({}, key), number ? Joined({Text(label), Raw(*number)}) : Joined({Text(label)}), size);
}

// A piece of the archive opened with its 80 bytes: the check's key, the cipher's and the counter's start.
bool Opened(Bytes key, std::span<std::uint8_t> data, Bytes beside, Bytes check) {
    const std::uint64_t length = beside.size();
    const Digest made = Crypto::Hmac(key.first(32), Joined({beside, data, Raw(length)}));
    return std::ranges::equal(made, check) && Crypto::Counter(key.subspan(32, 32), key.subspan(64, 16), data);
}

std::optional<Buffer> Base64(std::string_view text) {
    Buffer bytes;
    std::uint32_t held = 0;
    int bits = 0;
    for (const char c : text) {
        static constexpr std::string_view kFigures = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        if (c == '=' || c == '\n' || c == '\r') continue;
        const std::size_t figure = kFigures.find(c);
        if (figure == kFigures.npos) return std::nullopt;
        held = held << 6 | static_cast<std::uint32_t>(figure);
        if ((bits += 6) >= 8) bits -= 8, bytes.push_back(static_cast<std::uint8_t>(held >> bits));
    }
    return bytes;
}

// HPKE's labelled steps (RFC 9180, section 4).
constexpr std::string_view kVersion = "HPKE-v1";
Digest LabelledExtract(Bytes suite, Bytes salt, std::string_view label, Bytes secret) { return Crypto::Extract(salt, Joined({Text(kVersion), suite, Text(label), secret})); }
Buffer LabelledExpand(Bytes suite, Bytes key, std::string_view label, Bytes info, std::uint8_t size) {
    const std::uint8_t length[2] = {0, size};
    return Crypto::Expand(key, Joined({length, Text(kVersion), suite, Text(label), info}), size);
}

// What was closed for a P-256 key (HPKE's base mode, HKDF-SHA256, AES-256-GCM): `encapsulated` is the other side's point, with its leading 4.
std::optional<Buffer> Received(Bytes secret, Bytes point, Bytes encapsulated, Bytes sealed) {
    if (encapsulated.size() != 65 || encapsulated[0] != 4) return std::nullopt;
    const std::optional<Buffer> agreed = Crypto::Shared(secret, point, encapsulated.subspan(1));
    if (!agreed) return std::nullopt;
    static constexpr std::uint8_t kKem[] = {'K', 'E', 'M', 0, 0x10}, kSuite[] = {'H', 'P', 'K', 'E', 0, 0x10, 0, 1, 0, 2}, kUncompressed[] = {4}, kBase[] = {0};
    const Buffer shared = LabelledExpand(kKem, LabelledExtract(kKem, {}, "eae_prk", *agreed), "shared_secret", Joined({encapsulated, kUncompressed, point}), 32);
    const Digest identity = LabelledExtract(kSuite, {}, "psk_id_hash", {}), info = LabelledExtract(kSuite, {}, "info_hash", {});
    const Buffer context = Joined({kBase, identity, info});
    const Digest made = LabelledExtract(kSuite, shared, "secret", {});
    return Crypto::Unseal(LabelledExpand(kSuite, made, "key", context, 32), LabelledExpand(kSuite, made, "base_nonce", context, 12), sealed);
}

// The numbers of a P-256 private key as a PEM has them (PKCS #8): the secret, an octet string of 32 bytes, and its public point.
bool PrivateKey(std::string_view pem, Buffer* secret, Buffer* point) {
    static constexpr std::string_view kBegin = "-----BEGIN PRIVATE KEY-----", kEnd = "-----END";
    const std::size_t from = pem.find(kBegin), to = pem.find(kEnd);
    if (from == pem.npos || to == pem.npos || to < from) return false;
    const std::optional<Buffer> key = Base64(pem.substr(from + kBegin.size(), to - from - kBegin.size()));
    if (!key) return false;
    static constexpr std::uint8_t kSecret[] = {0x02, 0x01, 0x01, 0x04, 0x20}, kPoint[] = {0x03, 0x42, 0x00, 0x04};
    const auto one = std::ranges::search(*key, kSecret).end(), other = std::ranges::search(*key, kPoint).end();
    if (key->end() - one < 32 || key->end() - other < 64) return false;
    secret->assign(one, one + 32);
    point->assign(other, other + 64);
    return true;
}

constexpr std::size_t kHead = 12, kSalt = 32, kRootHeader = 48, kEntry = 40;

} // namespace

std::unique_ptr<Archive> Archive::Open(const Remote& remote, std::uint64_t at, std::string* error) {
    const auto refuse = [&](const char* why) {
        if (error != nullptr) *error = std::string("the system's archive ") + why;
        return nullptr;
    };
    const std::optional<Buffer> read = remote.Part(at, 1 << 16, error);
    if (!read) return nullptr;
    const Bytes head(*read);
    if (std::memcmp(head.data(), "AEA1", 4) != 0) return refuse("is not one");
    const std::uint32_t length = Little<std::uint32_t>(head, 8);
    if (length > head.size() - kHead - kSalt - 2 * sizeof(Digest) - kRootHeader) return refuse("has too long a beginning");
    const Bytes told = head.subspan(kHead, length);

    // What it tells of itself: names and values, each pair led by its length.
    std::map<std::string, std::string, std::less<>> fields;
    for (std::size_t i = 0; i + 4 <= told.size();) {
        const std::uint32_t size = Little<std::uint32_t>(told, i);
        if (size < 5 || size > told.size() - i) return refuse("tells nothing readable of itself");
        const std::string_view pair(reinterpret_cast<const char*>(told.data()) + i + 4, size - 4);
        const std::size_t cut = std::min(pair.find('\0'), pair.size() - 1);
        fields.emplace(pair.substr(0, cut), pair.substr(cut + 1));
        i += size;
    }
    const std::string& where = fields["com.apple.wkms.fcs-key-url"];
    if (!where.starts_with("https://") || where.substr(8, where.find('/', 8) - 8) != "wkms-public.apple.com") return refuse("names no key of Apple's");
    const std::unique_ptr<Remote> keys = Remote::Open(where, error);
    const std::optional<Buffer> pem = keys ? keys->Whole(1 << 14, error) : std::nullopt;
    if (!pem) return nullptr;
    Glassier::Asset::Value response;
    std::string ignored;
    if (!Glassier::Asset::ParseJson(fields["com.apple.wkms.fcs-response"], &response, &ignored)) return refuse("has no closed key");
    const Glassier::Asset::Value *const request = response.Find("enc-request"), *const wrapped = response.Find("wrapped-key");
    if (request == nullptr || wrapped == nullptr) return refuse("has no closed key");
    const std::optional<Buffer> encapsulated = Base64(request->text), sealed = Base64(wrapped->text);
    Buffer secret, point;
    if (!encapsulated || !sealed || !PrivateKey({reinterpret_cast<const char*>(pem->data()), pem->size()}, &secret, &point)) return refuse("has a key that cannot be read");
    const std::optional<Buffer> key = Received(secret, point, *encapsulated, *sealed);
    if (!key) return refuse("does not open with its key");

    // The salt, the check of the header, the header and the check of the first cluster's.
    std::size_t next = kHead + length;
    const Bytes salt = head.subspan(next, kSalt), check = head.subspan(next + kSalt, sizeof(Digest));
    Buffer header(head.begin() + static_cast<std::ptrdiff_t>(next + kSalt + sizeof(Digest)), head.begin() + static_cast<std::ptrdiff_t>(next + kSalt + sizeof(Digest) + kRootHeader));
    next += kSalt + sizeof(Digest) + kRootHeader;
    const Bytes first = head.subspan(next, sizeof(Digest));
    std::unique_ptr<Archive> archive(new Archive());
    archive->main_ = Crypto::Expand(Crypto::Extract(salt, *key), Joined({Text("AEA_AMK"), head.subspan(4, 4)}), 32);
    if (!Opened(Derived(archive->main_, "AEA_RHEK", std::nullopt, 80), header, Joined({first, told}), check)) return refuse("does not answer to its key");
    if (Little<std::uint32_t>(header, 16) != kBlockSize || header[24] != 'e' || header[25] != 2) return refuse("is packed in another way");
    std::ranges::copy(first, archive->first_.begin());
    archive->at_ = at;
    archive->clusters_ = at + next + sizeof(Digest);
    archive->size_ = Little<std::uint64_t>(header, 0);
    archive->perCluster_ = Little<std::uint32_t>(header, 20);
    if (archive->perCluster_ == 0 || archive->perCluster_ > 4096) return refuse("is packed in another way");
    return archive;
}

std::optional<Buffer> Archive::Unpack(const Block& block, Buffer packed, std::string* error) const {
    const auto refuse = [&](const char* why) {
        if (error != nullptr) *error = "block " + std::to_string(block.index) + " of the system's archive " + why;
        return std::nullopt;
    };
    const Buffer cluster = Derived(main_, "AEA_CK", block.index / perCluster_, 32), key = Derived(cluster, "AEA_SK", block.index % perCluster_, 80);
    if (!Crypto::Counter(Bytes(key).subspan(32, 32), Bytes(key).subspan(64, 16), packed)) return refuse("does not open");
    if (block.packed != block.raw) {
        Buffer raw(block.raw + 1);   // one more, by which a longer one is told
        if (lzfse_decode_buffer(raw.data(), raw.size(), packed.data(), packed.size(), nullptr) != block.raw) return refuse("does not unpack");
        raw.resize(block.raw);
        packed = std::move(raw);
    }
    if (Crypto::MarkOf(packed) != block.mark) return refuse("is not what it should be");
    return packed;
}

std::optional<std::vector<Block>> Archive::Index(const Remote& remote, std::string* error) const {
    std::vector<Block> blocks;
    const std::size_t entries = kEntry * perCluster_, checks = sizeof(Digest) * (1 + std::size_t(perCluster_));
    Digest check = first_;
    std::uint64_t at = clusters_, left = size_;
    for (std::uint32_t cluster = 0; left != 0; ++cluster) {
        std::optional<Buffer> read = remote.Part(at, entries + checks, error);
        if (!read) return std::nullopt;
        const std::span<std::uint8_t> header = std::span(*read).first(entries);
        const Bytes beside = Bytes(*read).subspan(entries);
        if (!Opened(Derived(Derived(main_, "AEA_CK", cluster, 32), "AEA_CHEK", std::nullopt, 80), header, beside, check)) {
            if (error != nullptr) *error = "cluster " + std::to_string(cluster) + " of the system's archive does not answer to its key";
            return std::nullopt;
        }
        at += read->size();
        for (std::uint32_t i = 0; i < perCluster_ && left != 0; ++i) {
            Block& block = blocks.emplace_back();
            block.index = cluster * perCluster_ + i;
            block.at = at;
            block.raw = Little<std::uint32_t>(header, kEntry * i);
            block.packed = Little<std::uint32_t>(header, kEntry * i + 4);
            std::ranges::copy(header.subspan(kEntry * i + 8, sizeof(Mark)), block.mark.begin());
            at += block.packed;
            left -= std::min<std::uint64_t>(left, block.raw);
        }
        std::ranges::copy(beside.first(sizeof(Digest)), check.begin());
    }
    return blocks;
}

std::optional<Buffer> UnpackChunk(Bytes packed, std::size_t size, std::string* error) {
    if (packed.size() == size + 1) return Buffer(packed.begin() + 1, packed.end());   // led by a mark that says it is not packed
    // The library's own LZVN, below its public face, which wants a stream ended in a way the volume does not always end one. It reads a little past
    // the last piece, so the end it knows is laid after.
    static constexpr std::uint8_t kEnd[] = {6, 0, 0, 0, 0, 0, 0, 0};
    const Buffer stream = Joined({packed, kEnd});
    Buffer made(size);
    lzvn_decoder_state state{};
    state.src = stream.data(), state.src_end = stream.data() + stream.size();
    state.dst = state.dst_begin = made.data(), state.dst_end = made.data() + made.size();
    lzvn_decode(&state);
    if (state.dst != state.dst_end) {
        if (error != nullptr) *error = "a piece of a file does not unpack (" + std::to_string(packed.size()) + " bytes, led by " + std::to_string(packed.empty() ? 0 : packed[0]) + ", for " + std::to_string(size) + ")";
        return std::nullopt;
    }
    return made;
}

} // namespace Shard
