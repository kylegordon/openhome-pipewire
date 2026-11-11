#include "TestFramework.h"
#include "pipewire/AudioRing.h"

#include <cstdint>
#include <cstring>
#include <numeric>
#include <vector>

void test_empty_read()
{
    AudioRing ring(256);
    uint8_t buf[64];
    ASSERT_EQ(ring.Read(buf, sizeof(buf)), 0u);
    ASSERT_EQ(ring.Available(), 0u);
}

void test_write_read_roundtrip()
{
    AudioRing ring(256);
    uint8_t src[32];
    std::iota(src, src + sizeof(src), 0);

    uint32_t written = ring.Write(src, sizeof(src));
    ASSERT_EQ(written, 32u);
    ASSERT_EQ(ring.Available(), 32u);

    uint8_t dst[32] = {};
    uint32_t read = ring.Read(dst, sizeof(dst));
    ASSERT_EQ(read, 32u);
    ASSERT_MEM_EQ(src, dst, sizeof(src));
    ASSERT_EQ(ring.Available(), 0u);
}

void test_partial_read()
{
    AudioRing ring(256);
    uint8_t src[64];
    std::iota(src, src + sizeof(src), 0);
    ring.Write(src, sizeof(src));

    uint8_t dst[16] = {};
    uint32_t read = ring.Read(dst, 16);
    ASSERT_EQ(read, 16u);
    ASSERT_MEM_EQ(src, dst, 16);
    ASSERT_EQ(ring.Available(), 48u);

    read = ring.Read(dst, 16);
    ASSERT_EQ(read, 16u);
    ASSERT_MEM_EQ(src + 16, dst, 16);
    ASSERT_EQ(ring.Available(), 32u);
}

void test_overflow_drops()
{
    AudioRing ring(64);
    uint8_t src[128];
    std::iota(src, src + sizeof(src), 0);

    uint32_t written = ring.Write(src, sizeof(src));
    ASSERT_EQ(written, 64u);
    ASSERT_EQ(ring.Available(), 64u);

    uint32_t more = ring.Write(src, 1);
    ASSERT_EQ(more, 0u);
}

void test_wrap_around()
{
    AudioRing ring(64);
    uint8_t fill[48];
    memset(fill, 0xAA, sizeof(fill));
    ring.Write(fill, sizeof(fill));

    uint8_t discard[48];
    ring.Read(discard, sizeof(discard));
    ASSERT_EQ(ring.Available(), 0u);

    uint8_t src[32];
    std::iota(src, src + sizeof(src), 0);
    uint32_t written = ring.Write(src, sizeof(src));
    ASSERT_EQ(written, 32u);

    uint8_t dst[32] = {};
    uint32_t read = ring.Read(dst, sizeof(dst));
    ASSERT_EQ(read, 32u);
    ASSERT_MEM_EQ(src, dst, sizeof(src));
}

void test_reset()
{
    AudioRing ring(256);
    uint8_t src[64];
    memset(src, 0x42, sizeof(src));
    ring.Write(src, sizeof(src));
    ASSERT_EQ(ring.Available(), 64u);

    ring.Reset();
    ASSERT_EQ(ring.Available(), 0u);

    uint8_t dst[64];
    ASSERT_EQ(ring.Read(dst, sizeof(dst)), 0u);
}

void test_fill_drain_cycles()
{
    AudioRing ring(128);
    uint8_t src[128];
    uint8_t dst[128];

    for (int cycle = 0; cycle < 10; cycle++) {
        memset(src, static_cast<uint8_t>(cycle), sizeof(src));
        uint32_t written = ring.Write(src, sizeof(src));
        ASSERT_EQ(written, 128u);

        uint32_t read = ring.Read(dst, sizeof(dst));
        ASSERT_EQ(read, 128u);
        ASSERT_MEM_EQ(src, dst, sizeof(src));
        ASSERT_EQ(ring.Available(), 0u);
    }
}

void test_many_small_writes()
{
    AudioRing ring(256);
    uint8_t byte;

    for (uint32_t i = 0; i < 100; i++) {
        byte = static_cast<uint8_t>(i);
        ASSERT_EQ(ring.Write(&byte, 1), 1u);
    }
    ASSERT_EQ(ring.Available(), 100u);

    uint8_t dst[100];
    ASSERT_EQ(ring.Read(dst, 100), 100u);
    for (uint32_t i = 0; i < 100; i++) {
        ASSERT_EQ(dst[i], static_cast<uint8_t>(i));
    }
}

void test_size()
{
    AudioRing ring(512);
    ASSERT_EQ(ring.Size(), 512u);

    AudioRing ring2;
    ASSERT_EQ(ring2.Size(), 1u << 18);
}

// spa_ringbuffer indices are free-running uint32 counters. Push more than
// 2^32 bytes through so both indices wrap, and check data and fill level
// stay correct across the wrap.
void test_index_wraps_past_32_bits()
{
    const uint32_t ringSize = 1u << 16;
    const uint32_t chunk = 1u << 15;
    AudioRing ring(ringSize);
    std::vector<uint8_t> src(chunk);
    std::vector<uint8_t> dst(chunk);
    std::iota(src.begin(), src.end(), 0);

    const uint64_t cycles = (1ull << 32) / chunk + 8;
    for (uint64_t i = 0; i < cycles; ++i) {
        memcpy(src.data(), &i, sizeof(i)); // stamp each chunk
        ASSERT_EQ(ring.Write(src.data(), chunk), chunk);
        ASSERT_EQ(ring.Available(), chunk);
        ASSERT_EQ(ring.Read(dst.data(), chunk), chunk);
        ASSERT_MEM_EQ(src.data(), dst.data(), chunk);
        ASSERT_EQ(ring.Available(), 0u);
    }
}

TEST_MAIN_BEGIN()
    RUN_TEST(test_empty_read);
    RUN_TEST(test_write_read_roundtrip);
    RUN_TEST(test_partial_read);
    RUN_TEST(test_overflow_drops);
    RUN_TEST(test_wrap_around);
    RUN_TEST(test_reset);
    RUN_TEST(test_fill_drain_cycles);
    RUN_TEST(test_many_small_writes);
    RUN_TEST(test_size);
    RUN_TEST(test_index_wraps_past_32_bits);
TEST_MAIN_END()
