#pragma once

#include <Shard/Recipe.h>

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

// The primitives Apple's archives are closed with, from the system's own library. Each gives nothing when the system refuses.
namespace Shard::Crypto {

using Bytes = std::span<const std::uint8_t>;
using Buffer = std::vector<std::uint8_t>;

Digest Sha256(Bytes data);
Mark MarkOf(Bytes data);
Digest Hmac(Bytes key, Bytes data);
// HKDF over SHA-256 (RFC 5869): its two steps.
Digest Extract(Bytes salt, Bytes secret);
Buffer Expand(Bytes key, Bytes info, std::size_t size);
// AES-256 in counter mode, both ways.
bool Counter(Bytes key, Bytes start, std::span<std::uint8_t> data);
// AES-256-GCM, the tag at the end of what is sealed.
std::optional<Buffer> Unseal(Bytes key, Bytes nonce, Bytes sealed);
// The secret P-256 shares between a private key (32 bytes, with its public point) and another's public point (x and y, 64 bytes).
std::optional<Buffer> Shared(Bytes secret, Bytes point, Bytes other);

} // namespace Shard::Crypto
