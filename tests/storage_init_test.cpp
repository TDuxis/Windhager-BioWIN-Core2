#include "../src/StorageInit.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>

using storage::Contents;

int main() {
    std::vector<uint8_t> partition(2051, 0xff);
    size_t readBytes = 0;
    const auto read = [&](size_t offset, uint8_t* data, size_t length) {
        assert(offset == readBytes && length > 0);
        assert(offset <= partition.size() && length <= partition.size() - offset);
        memcpy(data, partition.data() + offset, length);
        readBytes += length;
        return true;
    };

    assert(storage::inspect(partition.size(), read) == Contents::Erased);
    assert(readBytes == partition.size());

    partition.back() = 0;
    readBytes = 0;
    assert(storage::inspect(partition.size(), read) == Contents::Data);
    assert(readBytes == partition.size());

    partition.back() = 0xff;
    partition[1024] = 0x7f;
    readBytes = 0;
    assert(storage::inspect(partition.size(), read) == Contents::Data);
    assert(readBytes == 2048);

    partition[1024] = 0xff;
    readBytes = 0;
    const auto failAtEnd = [&](size_t offset, uint8_t* data, size_t length) {
        return offset < 2048 && read(offset, data, length);
    };
    assert(storage::inspect(partition.size(), failAtEnd) == Contents::Unreadable);
    assert(readBytes == 2048);

    readBytes = 0;
    assert(storage::inspect(0, read) == Contents::Unreadable);
    assert(readBytes == 0);
    std::puts("LittleFS: empty, populated and unreadable partition checks passed");
}
