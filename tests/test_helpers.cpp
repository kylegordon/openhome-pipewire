#include "TestFramework.h"
#include "Helpers.h"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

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

// ---- SelectReceiverIndex tests ----

using SourceList = std::vector<std::pair<std::string, std::string>>;

// Product source list from a DSM with Songcast hidden in Konfig.
static const SourceList kStudySources = {
    {"Playlist", "Playlist"}, {"Radio", "Radio"}, {"UpnpAv", "UPnP AV"},
    {"Receiver", "Songcast"}, {"AirPlay", "AirPlay"}, {"Analog", "Analog"},
    {"Digital", "TOSLINK"}, {"Hdmi", "HDMI1"}, {"Hdmi", "HDMI2"},
    {"Hdmi", "HDMI3"}, {"Hdmi", "HDMI4"}, {"Digital", "ARC"}, {"Usb", "USB"},
    {"Spotify", "Spotify"}, {"RAAT", "Roon Ready"}, {"Bluetooth", "Bluetooth"},
    {"Private", "SpeakerTest"}, {"Private", "Mix"},
};

void test_select_receiver_study_list()
{
    ASSERT_EQ(SelectReceiverIndex(kStudySources), 3);
}

void test_select_receiver_type_case()
{
    ASSERT_EQ(SelectReceiverIndex({{"Radio", "Radio"}, {"RECEIVER", "x"}}), 1);
    ASSERT_EQ(SelectReceiverIndex({{"receiver", "x"}}), 0);
}

void test_select_receiver_type_exact()
{
    ASSERT_EQ(SelectReceiverIndex({{"ReceiverX", "a"}}), -1);
}

void test_select_receiver_name_fallback()
{
    ASSERT_EQ(SelectReceiverIndex({{"Radio", "Radio"}, {"Private", "My SONGCAST"}}), 1);
}

void test_select_receiver_prefers_type()
{
    ASSERT_EQ(SelectReceiverIndex({{"Private", "Songcast Sender"}, {"Receiver", "Songcast"}}), 1);
}

void test_select_receiver_none()
{
    SourceList noReceiver;
    for (const auto& src : kStudySources) {
        if (src.first != "Receiver") {
            noReceiver.push_back(src);
        }
    }
    ASSERT_EQ(SelectReceiverIndex(noReceiver), -1);
}

void test_select_receiver_empty()
{
    ASSERT_EQ(SelectReceiverIndex({}), -1);
    ASSERT_EQ(SelectReceiverIndex({{"", ""}}), -1);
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
    RUN_TEST(test_select_receiver_study_list);
    RUN_TEST(test_select_receiver_type_case);
    RUN_TEST(test_select_receiver_type_exact);
    RUN_TEST(test_select_receiver_name_fallback);
    RUN_TEST(test_select_receiver_prefers_type);
    RUN_TEST(test_select_receiver_none);
    RUN_TEST(test_select_receiver_empty);
TEST_MAIN_END()
