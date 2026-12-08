#include "../src/StorageInit.h"
#include "../src/AlarmHistory.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>

using storage::Contents;

void testAlarmChanges() {
    AlarmHistory history;
    history.update(0, 10);
    assert(!history.dirty && history.count == 0);

    history.update(171, 20);
    assert(history.dirty && history.count == 1 && history.newest(0).start == 20);
    history.dirty = false;
    history.update(171, 30);
    assert(!history.dirty && history.count == 1 && history.newest(0).end == 0);

    history.update(187, 40);
    assert(history.dirty && history.count == 2 && history.newest(0).code == 187);
    assert(history.newest(1).code == 171 && history.newest(1).end == 40);

    history.dirty = false;
    history.update(0, 0);
    assert(history.dirty && history.count == 2 && history.newest(0).end == 1);
    history.dirty = false;
    history.update(0, 50);
    assert(!history.dirty);

    for (unsigned i = 0; i < ALARM_CAPACITY + 1; ++i) history.update(i + 1, i + 100);
    assert(history.count == ALARM_CAPACITY);
    assert(history.newest(0).code == ALARM_CAPACITY + 1 && !history.newest(0).end);
    assert(history.newest(ALARM_CAPACITY - 1).code == 2);
}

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
    testAlarmChanges();
    std::puts("LittleFS partition checks and alarm history change tests passed");
}
