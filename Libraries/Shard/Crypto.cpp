#include <Shard/Crypto.h>

#include <algorithm>

namespace Shard::Crypto {

Mark MarkOf(Bytes data) {
    const Digest digest = Sha256(data);
    Mark mark{};
    std::copy_n(digest.begin(), mark.size(), mark.begin());
    return mark;
}

Digest Extract(Bytes salt, Bytes secret) {
    static constexpr Digest kNone{};
    return Hmac(salt.empty() ? Bytes(kNone) : salt, secret);
}

Buffer Expand(Bytes key, Bytes info, std::size_t size) {
    Buffer made, turn;
    for (std::uint8_t i = 1; made.size() < size; ++i) {
        turn.insert(turn.end(), info.begin(), info.end());
        turn.push_back(i);
        const Digest next = Hmac(key, turn);
        turn.assign(next.begin(), next.end());
        made.insert(made.end(), next.begin(), next.end());
    }
    made.resize(size);
    return made;
}

} // namespace Shard::Crypto
