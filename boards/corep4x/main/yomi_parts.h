#pragma once
#include <cstdint>
#include <cstring>

// Model order differs from physical order. Reject missing or misplaced partitions.
namespace yomi_store {
struct Part { const char *label; uint32_t address, capacity; };
constexpr Part parts[] = {
    {"chibi_yomi_0", 0x830000, 0x200000},
    {"chibi_yomi_1", 0x520000, 0x300000},
    {"chibi_yomi_2", 0xe30000, 0x1d0000},
};

template <class Reader>
bool read(int offset, void *dst, int bytes, Reader reader) {
    if (!dst || offset < 0 || bytes <= 0) return false;
    auto out = static_cast<uint8_t *>(dst);
    uint32_t skip = offset, left = bytes;
    for (const auto &part : parts) {
        if (skip >= part.capacity) {
            skip -= part.capacity;
            continue;
        }
        const uint32_t n = left < part.capacity - skip ? left : part.capacity - skip;
        if (!reader(part, skip, out, n)) return false;
        left -= n;
        if (!left) return true;
        out += n;
        skip = 0;
    }
    return false;
}
}
