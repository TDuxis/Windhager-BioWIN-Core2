#pragma once
#include <stddef.h>
#include <stdint.h>

namespace storage {
enum class Contents { Erased, Data, Unreadable };

// Every byte must be erased before a failed filesystem mount can be repaired automatically.
template<class Read>
Contents inspect(size_t size, Read read) {
    if (!size) return Contents::Unreadable;
    alignas(4) uint8_t block[1024];
    for (size_t offset = 0; offset < size;) {
        const size_t remaining = size - offset;
        const size_t length = remaining < sizeof block ? remaining : sizeof block;
        if (!read(offset, block, length)) return Contents::Unreadable;
        for (size_t i = 0; i < length; ++i) {
            if (block[i] != 0xff) return Contents::Data;
        }
        offset += length;
    }
    return Contents::Erased;
}
}
