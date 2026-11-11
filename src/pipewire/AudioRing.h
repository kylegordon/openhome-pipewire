#pragma once
// Single-producer / single-consumer byte ring over spa_ringbuffer. The PipeWire
// RT process callback is the producer; the SenderPump thread is the consumer.
// Lock-free and RT-safe on the producer side.

#include <cstdint>
#include <cstring>
#include <vector>

#include <spa/utils/ringbuffer.h>

class AudioRing {
public:
    // aSize must be a power of two (spa_ringbuffer requirement).
    explicit AudioRing(uint32_t aSize = 1u << 18) : iSize(aSize), iBuf(aSize)
    {
        spa_ringbuffer_init(&iRb);
    }

    uint32_t Size() const { return iSize; }

    // Producer: write up to aLen bytes; returns bytes actually written (drops
    // the tail if the ring is full rather than blocking the RT thread).
    uint32_t Write(const uint8_t* aData, uint32_t aLen)
    {
        uint32_t index;
        int32_t filled = spa_ringbuffer_get_write_index(&iRb, &index);
        uint32_t avail = iSize - static_cast<uint32_t>(filled);
        uint32_t n = aLen < avail ? aLen : avail;
        if (n == 0) {
            return 0;
        }
        spa_ringbuffer_write_data(&iRb, iBuf.data(), iSize,
                                  index & (iSize - 1), aData, n);
        spa_ringbuffer_write_update(&iRb, index + n);
        return n;
    }

    // Consumer: read up to aLen bytes; returns bytes actually read.
    uint32_t Read(uint8_t* aOut, uint32_t aLen)
    {
        uint32_t index;
        int32_t avail = spa_ringbuffer_get_read_index(&iRb, &index);
        if (avail <= 0) {
            return 0;
        }
        uint32_t n = aLen < static_cast<uint32_t>(avail) ? aLen
                                                         : static_cast<uint32_t>(avail);
        spa_ringbuffer_read_data(&iRb, iBuf.data(), iSize,
                                 index & (iSize - 1), aOut, n);
        spa_ringbuffer_read_update(&iRb, index + n);
        return n;
    }

    uint32_t Available()
    {
        uint32_t index;
        int32_t avail = spa_ringbuffer_get_read_index(&iRb, &index);
        return avail > 0 ? static_cast<uint32_t>(avail) : 0;
    }

    // Consumer: discard everything buffered; returns the bytes discarded.
    uint32_t Drop()
    {
        uint32_t index;
        int32_t avail = spa_ringbuffer_get_read_index(&iRb, &index);
        if (avail <= 0) {
            return 0;
        }
        spa_ringbuffer_read_update(&iRb, index + static_cast<uint32_t>(avail));
        return static_cast<uint32_t>(avail);
    }

    void Reset() { spa_ringbuffer_init(&iRb); }

private:
    spa_ringbuffer iRb;
    uint32_t iSize;
    std::vector<uint8_t> iBuf;
};
