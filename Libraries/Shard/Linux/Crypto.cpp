#include <Shard/Crypto.h>

#include <algorithm>
#include <memory>

#include <openssl/core_names.h>
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/param_build.h>

namespace Shard::Crypto {

namespace {

template <auto Destroy>
struct Released {
    template <class T>
    void operator()(T* object) const { Destroy(object); }
};
template <class T, auto Destroy>
using Owned = std::unique_ptr<T, Released<Destroy>>;
using Cipher = Owned<EVP_CIPHER_CTX, EVP_CIPHER_CTX_free>;
using Key = Owned<EVP_PKEY, EVP_PKEY_free>;
using KeyWork = Owned<EVP_PKEY_CTX, EVP_PKEY_CTX_free>;
using Number = Owned<BIGNUM, BN_clear_free>;

int Size(std::size_t bytes) { return static_cast<int>(bytes); }

// A P-256 key brought in from its numbers; without a secret, a public one.
Key Curve(Bytes point, Bytes secret) {
    Buffer whole{4};   // a point with both its numbers
    whole.insert(whole.end(), point.begin(), point.end());
    const Owned<OSSL_PARAM_BLD, OSSL_PARAM_BLD_free> build(OSSL_PARAM_BLD_new());
    const Number number(secret.empty() ? nullptr : BN_bin2bn(secret.data(), Size(secret.size()), nullptr));
    if (!build || !OSSL_PARAM_BLD_push_utf8_string(build.get(), OSSL_PKEY_PARAM_GROUP_NAME, "prime256v1", 0) ||
        !OSSL_PARAM_BLD_push_octet_string(build.get(), OSSL_PKEY_PARAM_PUB_KEY, whole.data(), whole.size()) || (number && !OSSL_PARAM_BLD_push_BN(build.get(), OSSL_PKEY_PARAM_PRIV_KEY, number.get())))
        return nullptr;
    const Owned<OSSL_PARAM, OSSL_PARAM_free> parts(OSSL_PARAM_BLD_to_param(build.get()));
    const KeyWork work(EVP_PKEY_CTX_new_from_name(nullptr, "EC", nullptr));
    EVP_PKEY* key = nullptr;
    if (!parts || !work || EVP_PKEY_fromdata_init(work.get()) != 1 || EVP_PKEY_fromdata(work.get(), &key, secret.empty() ? EVP_PKEY_PUBLIC_KEY : EVP_PKEY_KEYPAIR, parts.get()) != 1) return nullptr;
    return Key(key);
}

} // namespace

Digest Sha256(Bytes data) {
    Digest digest{};
    EVP_Digest(data.data(), data.size(), digest.data(), nullptr, EVP_sha256(), nullptr);
    return digest;
}

Digest Hmac(Bytes key, Bytes data) {
    Digest digest{};
    unsigned int size = 0;
    HMAC(EVP_sha256(), key.data(), Size(key.size()), data.data(), data.size(), digest.data(), &size);
    return digest;
}

bool Counter(Bytes key, Bytes start, std::span<std::uint8_t> data) {
    const Cipher cipher(EVP_CIPHER_CTX_new());
    if (key.size() != 32 || start.size() != 16 || !cipher || EVP_EncryptInit_ex(cipher.get(), EVP_aes_256_ctr(), nullptr, key.data(), start.data()) != 1) return false;
    // A piece at a time: the sizes OpenSSL takes are ints.
    for (std::size_t at = 0; at < data.size();) {
        const std::size_t piece = std::min<std::size_t>(data.size() - at, 1u << 30);
        int written = 0;
        if (EVP_EncryptUpdate(cipher.get(), data.data() + at, &written, data.data() + at, Size(piece)) != 1 || written != Size(piece)) return false;
        at += piece;
    }
    return true;
}

std::optional<Buffer> Unseal(Bytes key, Bytes nonce, Bytes sealed) {
    const Cipher cipher(EVP_CIPHER_CTX_new());
    if (key.size() != 32 || sealed.size() < 16 || !cipher || EVP_DecryptInit_ex(cipher.get(), EVP_aes_256_gcm(), nullptr, nullptr, nullptr) != 1 ||
        EVP_CIPHER_CTX_ctrl(cipher.get(), EVP_CTRL_GCM_SET_IVLEN, Size(nonce.size()), nullptr) != 1 || EVP_DecryptInit_ex(cipher.get(), nullptr, nullptr, key.data(), nonce.data()) != 1)
        return std::nullopt;
    const Bytes closed = sealed.first(sealed.size() - 16);
    Buffer open(closed.size()), tag(sealed.end() - 16, sealed.end());
    int written = 0, last = 0;
    std::uint8_t none[16];
    if (!closed.empty() && EVP_DecryptUpdate(cipher.get(), open.data(), &written, closed.data(), Size(closed.size())) != 1) return std::nullopt;
    if (EVP_CIPHER_CTX_ctrl(cipher.get(), EVP_CTRL_GCM_SET_TAG, 16, tag.data()) != 1 || EVP_DecryptFinal_ex(cipher.get(), none, &last) != 1) return std::nullopt;
    return open;
}

std::optional<Buffer> Shared(Bytes secret, Bytes point, Bytes other) {
    if (secret.size() != 32 || point.size() != 64 || other.size() != 64) return std::nullopt;
    const Key mine = Curve(point, secret), theirs = Curve(other, {});
    if (!mine || !theirs) return std::nullopt;
    const KeyWork work(EVP_PKEY_CTX_new_from_pkey(nullptr, mine.get(), nullptr));
    Buffer raw(32);
    std::size_t size = raw.size();
    if (!work || EVP_PKEY_derive_init(work.get()) != 1 || EVP_PKEY_derive_set_peer(work.get(), theirs.get()) != 1 || EVP_PKEY_derive(work.get(), raw.data(), &size) != 1 || size != raw.size()) return std::nullopt;
    return raw;
}

} // namespace Shard::Crypto
