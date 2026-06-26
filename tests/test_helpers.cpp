#include "TestFramework.h"
#include "Helpers.h"

#include <cstdint>
#include <string>

// ---- NodeName tests ----

void test_node_name_alphanumeric()
{
    ASSERT_EQ(NodeName("abc123"), std::string("openhome.abc123"));
}

void test_node_name_empty()
{
    ASSERT_EQ(NodeName(""), std::string("openhome."));
}

void test_node_name_special_chars()
{
    ASSERT_EQ(NodeName("a-b.c d"), std::string("openhome.a_b_c_d"));
}

void test_node_name_uuid()
{
    ASSERT_EQ(NodeName("4c494e4e-0026-0f21-5a5e-01234567890a"),
              std::string("openhome.4c494e4e_0026_0f21_5a5e_01234567890a"));
}

void test_node_name_all_special()
{
    ASSERT_EQ(NodeName("---"), std::string("openhome.___"));
}

// ---- Sanitise tests ----

void test_sanitise_alphanumeric()
{
    ASSERT_EQ(Sanitise("abc123"), std::string("abc123"));
}

void test_sanitise_empty()
{
    ASSERT_EQ(Sanitise(""), std::string(""));
}

void test_sanitise_special_chars()
{
    ASSERT_EQ(Sanitise("a.b_c d"), std::string("a-b-c-d"));
}

void test_sanitise_uuid()
{
    ASSERT_EQ(Sanitise("4c494e4e-0026-0f21"),
              std::string("4c494e4e-0026-0f21"));
}

void test_sanitise_preserves_case()
{
    ASSERT_EQ(Sanitise("AbCdEf"), std::string("AbCdEf"));
}

// ---- DottedQuad tests ----

void test_dotted_quad_loopback()
{
    ASSERT_EQ(DottedQuad(0x0100007F), std::string("127.0.0.1"));
}

void test_dotted_quad_zero()
{
    ASSERT_EQ(DottedQuad(0u), std::string("0.0.0.0"));
}

void test_dotted_quad_broadcast()
{
    ASSERT_EQ(DottedQuad(0xFFFFFFFF), std::string("255.255.255.255"));
}

void test_dotted_quad_192_168_1_100()
{
    uint32_t addr = 192u | (168u << 8) | (1u << 16) | (100u << 24);
    ASSERT_EQ(DottedQuad(addr), std::string("192.168.1.100"));
}

TEST_MAIN_BEGIN()
    RUN_TEST(test_node_name_alphanumeric);
    RUN_TEST(test_node_name_empty);
    RUN_TEST(test_node_name_special_chars);
    RUN_TEST(test_node_name_uuid);
    RUN_TEST(test_node_name_all_special);
    RUN_TEST(test_sanitise_alphanumeric);
    RUN_TEST(test_sanitise_empty);
    RUN_TEST(test_sanitise_special_chars);
    RUN_TEST(test_sanitise_uuid);
    RUN_TEST(test_sanitise_preserves_case);
    RUN_TEST(test_dotted_quad_loopback);
    RUN_TEST(test_dotted_quad_zero);
    RUN_TEST(test_dotted_quad_broadcast);
    RUN_TEST(test_dotted_quad_192_168_1_100);
TEST_MAIN_END()
