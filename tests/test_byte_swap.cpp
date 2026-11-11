#include "TestFramework.h"
#include "ByteSwap.h"

#include <cstdint>
#include <cstring>

void test_swap_16bit()
{
    uint8_t data[] = {0x01, 0x02, 0x03, 0x04};
    SwapEndian(data, sizeof(data), 2);
    ASSERT_EQ(data[0], 0x02u);
    ASSERT_EQ(data[1], 0x01u);
    ASSERT_EQ(data[2], 0x04u);
    ASSERT_EQ(data[3], 0x03u);
}

void test_swap_16bit_known_pcm()
{
    // 256 as S16LE is bytes {00, 01}; as S16BE it is {01, 00}
    uint8_t data[] = {0x00, 0x01};
    SwapEndian(data, sizeof(data), 2);
    ASSERT_EQ(data[0], 0x01u);
    ASSERT_EQ(data[1], 0x00u);
}

void test_swap_24bit()
{
    uint8_t data[] = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06};
    SwapEndian(data, sizeof(data), 3);
    ASSERT_EQ(data[0], 0x03u);
    ASSERT_EQ(data[1], 0x02u);
    ASSERT_EQ(data[2], 0x01u);
    ASSERT_EQ(data[3], 0x06u);
    ASSERT_EQ(data[4], 0x05u);
    ASSERT_EQ(data[5], 0x04u);
}

void test_swap_32bit()
{
    uint8_t data[] = {0x01, 0x02, 0x03, 0x04};
    SwapEndian(data, sizeof(data), 4);
    ASSERT_EQ(data[0], 0x04u);
    ASSERT_EQ(data[1], 0x03u);
    ASSERT_EQ(data[2], 0x02u);
    ASSERT_EQ(data[3], 0x01u);
}

void test_swap_single_byte_noop()
{
    uint8_t data[] = {0xAA, 0xBB, 0xCC};
    uint8_t orig[3];
    memcpy(orig, data, sizeof(data));
    SwapEndian(data, sizeof(data), 1);
    ASSERT_MEM_EQ(data, orig, sizeof(data));
}

void test_swap_zero_sample_bytes_noop()
{
    uint8_t data[] = {0x01, 0x02};
    uint8_t orig[2];
    memcpy(orig, data, sizeof(data));
    SwapEndian(data, sizeof(data), 0);
    ASSERT_MEM_EQ(data, orig, sizeof(data));
}

void test_swap_trailing_bytes_untouched()
{
    // 5 bytes with 2-byte samples: only first 4 bytes are swapped.
    uint8_t data[] = {0x01, 0x02, 0x03, 0x04, 0xFF};
    SwapEndian(data, sizeof(data), 2);
    ASSERT_EQ(data[0], 0x02u);
    ASSERT_EQ(data[1], 0x01u);
    ASSERT_EQ(data[2], 0x04u);
    ASSERT_EQ(data[3], 0x03u);
    ASSERT_EQ(data[4], 0xFFu);
}

void test_swap_empty()
{
    uint8_t data[1] = {0x42};
    SwapEndian(data, 0, 2);
    ASSERT_EQ(data[0], 0x42u);
}

void test_swap_roundtrip()
{
    uint8_t orig[] = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08};
    uint8_t data[8];
    memcpy(data, orig, sizeof(orig));

    SwapEndian(data, sizeof(data), 2);
    SwapEndian(data, sizeof(data), 2);
    ASSERT_MEM_EQ(data, orig, sizeof(orig));
}

void test_swap_stereo_frame()
{
    // Stereo S16LE frame: L=0x1234 R=0x5678 (LE: 34 12 78 56)
    uint8_t data[] = {0x34, 0x12, 0x78, 0x56};
    SwapEndian(data, sizeof(data), 2);
    // BE: L=12 34 R=56 78
    ASSERT_EQ(data[0], 0x12u);
    ASSERT_EQ(data[1], 0x34u);
    ASSERT_EQ(data[2], 0x56u);
    ASSERT_EQ(data[3], 0x78u);
}

TEST_MAIN_BEGIN()
    RUN_TEST(test_swap_16bit);
    RUN_TEST(test_swap_16bit_known_pcm);
    RUN_TEST(test_swap_24bit);
    RUN_TEST(test_swap_32bit);
    RUN_TEST(test_swap_single_byte_noop);
    RUN_TEST(test_swap_zero_sample_bytes_noop);
    RUN_TEST(test_swap_trailing_bytes_untouched);
    RUN_TEST(test_swap_empty);
    RUN_TEST(test_swap_roundtrip);
    RUN_TEST(test_swap_stereo_frame);
TEST_MAIN_END()
