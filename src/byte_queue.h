#pragma once
#include <stddef.h>
#include <stdint.h>

namespace retro {

// A small queue. When it is full, new entries are dropped.
template <size_t Size> class ByteQueue {
public:
    bool empty() const { return _head == _tail; }
    void push(uint8_t v) {
        const size_t next = (_head + 1) % Size;
        if (next == _tail) return;
        _data[_head] = v;
        _head = next;
    }
    uint8_t pop() { // only when not empty
        const uint8_t v = _data[_tail];
        _tail = (_tail + 1) % Size;
        return v;
    }

private:
    uint8_t _data[Size];
    size_t _head = 0, _tail = 0;
};

using TtyQueue = ByteQueue<256>;

} // namespace retro
