#include <Shard/Crypto.h>

#include <windows.h>

#include <bcrypt.h>

#include <algorithm>
#include <cstring>

namespace Shard::Crypto {

namespace {

PUCHAR In(Bytes bytes) { return const_cast<PUCHAR>(bytes.data()); }
ULONG Size(Bytes bytes) { return static_cast<ULONG>(bytes.size()); }

// An AES key in one of its modes.
struct Aes {
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_KEY_HANDLE key = nullptr;

    Aes(Bytes from, const wchar_t* mode, ULONG modeSize) {
        if (!BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_AES_ALGORITHM, nullptr, 0))) return;
        if (!BCRYPT_SUCCESS(BCryptSetProperty(algorithm, BCRYPT_CHAINING_MODE, reinterpret_cast<PUCHAR>(const_cast<wchar_t*>(mode)), modeSize, 0))) return;
        if (!BCRYPT_SUCCESS(BCryptGenerateSymmetricKey(algorithm, &key, nullptr, 0, In(from), Size(from), 0))) key = nullptr;
    }
    ~Aes() {
        if (key != nullptr) BCryptDestroyKey(key);
        if (algorithm != nullptr) BCryptCloseAlgorithmProvider(algorithm, 0);
    }
    Aes(const Aes&) = delete;
    Aes& operator=(const Aes&) = delete;
};

// A P-256 key brought in from its numbers.
BCRYPT_KEY_HANDLE Curve(ULONG magic, Bytes point, Bytes secret, const wchar_t* kind) {
    const BCRYPT_ECCKEY_BLOB head{magic, 32};
    Buffer blob(sizeof head);
    std::memcpy(blob.data(), &head, sizeof head);
    blob.insert(blob.end(), point.begin(), point.end());
    blob.insert(blob.end(), secret.begin(), secret.end());
    BCRYPT_KEY_HANDLE key = nullptr;
    return BCRYPT_SUCCESS(BCryptImportKeyPair(BCRYPT_ECDH_P256_ALG_HANDLE, nullptr, kind, &key, blob.data(), Size(blob), 0)) ? key : nullptr;
}

} // namespace

Digest Sha256(Bytes data) {
    Digest digest{};
    BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, In(data), Size(data), digest.data(), static_cast<ULONG>(digest.size()));
    return digest;
}

Digest Hmac(Bytes key, Bytes data) {
    Digest digest{};
    BCryptHash(BCRYPT_HMAC_SHA256_ALG_HANDLE, In(key), Size(key), In(data), Size(data), digest.data(), static_cast<ULONG>(digest.size()));
    return digest;
}

bool Counter(Bytes key, Bytes start, std::span<std::uint8_t> data) {
    const Aes aes(key, BCRYPT_CHAIN_MODE_ECB, sizeof BCRYPT_CHAIN_MODE_ECB);
    if (aes.key == nullptr || start.size() != 16) return false;
    // The counters, a big-endian number each, then closed all at once: what they give is laid over the data.
    Buffer stream((data.size() + 15) / 16 * 16);
    std::uint8_t counter[16];
    std::memcpy(counter, start.data(), 16);
    for (std::size_t at = 0; at < stream.size(); at += 16) {
        std::memcpy(stream.data() + at, counter, 16);
        for (int i = 15; i >= 0 && ++counter[i] == 0; --i) {}
    }
    ULONG written = 0;
    if (!BCRYPT_SUCCESS(BCryptEncrypt(aes.key, stream.data(), Size(stream), nullptr, nullptr, 0, stream.data(), Size(stream), &written, 0)) || written != stream.size()) return false;
    for (std::size_t i = 0; i < data.size(); ++i) data[i] ^= stream[i];
    return true;
}

std::optional<Buffer> Unseal(Bytes key, Bytes nonce, Bytes sealed) {
    const Aes aes(key, BCRYPT_CHAIN_MODE_GCM, sizeof BCRYPT_CHAIN_MODE_GCM);
    if (aes.key == nullptr || sealed.size() < 16) return std::nullopt;
    BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO info;
    BCRYPT_INIT_AUTH_MODE_INFO(info);
    info.pbNonce = In(nonce);
    info.cbNonce = Size(nonce);
    info.pbTag = In(sealed.last(16));
    info.cbTag = 16;
    const Bytes closed = sealed.first(sealed.size() - 16);
    Buffer open(closed.size());
    ULONG written = 0;
    if (!BCRYPT_SUCCESS(BCryptDecrypt(aes.key, In(closed), Size(closed), &info, nullptr, 0, open.data(), Size(open), &written, 0))) return std::nullopt;
    return open;
}

std::optional<Buffer> Shared(Bytes secret, Bytes point, Bytes other) {
    if (secret.size() != 32 || point.size() != 64 || other.size() != 64) return std::nullopt;
    const BCRYPT_KEY_HANDLE mine = Curve(BCRYPT_ECDH_PRIVATE_P256_MAGIC, point, secret, BCRYPT_ECCPRIVATE_BLOB), theirs = Curve(BCRYPT_ECDH_PUBLIC_P256_MAGIC, other, {}, BCRYPT_ECCPUBLIC_BLOB);
    BCRYPT_SECRET_HANDLE agreed = nullptr;
    Buffer raw(32);
    ULONG written = 0;
    const bool made = mine != nullptr && theirs != nullptr && BCRYPT_SUCCESS(BCryptSecretAgreement(mine, theirs, &agreed, 0)) &&
                      BCRYPT_SUCCESS(BCryptDeriveKey(agreed, BCRYPT_KDF_RAW_SECRET, nullptr, raw.data(), Size(raw), &written, 0)) && written == raw.size();
    if (agreed != nullptr) BCryptDestroySecret(agreed);
    if (mine != nullptr) BCryptDestroyKey(mine);
    if (theirs != nullptr) BCryptDestroyKey(theirs);
    if (!made) return std::nullopt;
    std::ranges::reverse(raw);   // it is given with its smallest byte first
    return raw;
}

} // namespace Shard::Crypto
