#include "TestFramework.h"
#include "ohnet/AdapterSelect.h"

#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace {

// ohNet layout: first octet in the low byte.
uint32_t Ip(unsigned a, unsigned b, unsigned c, unsigned d)
{
    return a | (b << 8) | (c << 16) | (d << 24);
}

AdapterCandidate Cand(uint32_t aAddress, uint32_t aSubnet, AdapterKind aKind)
{
    AdapterCandidate c;
    c.iAddress = aAddress;
    c.iSubnet = aSubnet;
    c.iKind = aKind;
    return c;
}

// A throwaway /sys/class/net look-alike.
class FakeSysNet {
public:
    FakeSysNet()
    {
        char tmpl[] = "/tmp/ohp-sysnet-XXXXXX";
        const char* dir = mkdtemp(tmpl);
        iOk = dir != nullptr;
        iRoot = iOk ? dir : "";
    }
    ~FakeSysNet()
    {
        if (!iRoot.empty()) {
            const std::string cmd = "rm -rf '" + iRoot + "'";
            if (system(cmd.c_str()) != 0) {
                fprintf(stderr, "could not remove %s\n", iRoot.c_str());
            }
        }
    }
    // False if any part of the tree could not be created.
    bool Ok() const { return iOk; }
    const std::string& Root() const { return iRoot; }

    void Add(const std::string& aName, const char* aOperstate, bool aDevice,
             const std::vector<std::string>& aLowers = {}, const char* aCarrier = nullptr)
    {
        if (!iOk) {
            return;
        }
        const std::string base = iRoot + "/" + aName;
        iOk = mkdir(base.c_str(), 0700) == 0;
        if (aOperstate != nullptr) {
            WriteFile(base + "/operstate", aOperstate);
        }
        if (aCarrier != nullptr) {
            WriteFile(base + "/carrier", aCarrier);
        }
        if (aDevice && symlink("../../devices/fake", (base + "/device").c_str()) != 0) {
            iOk = false;
        }
        for (const std::string& lower : aLowers) {
            if (symlink(("../" + lower).c_str(), (base + "/lower_" + lower).c_str()) != 0) {
                iOk = false;
            }
        }
    }

private:
    void WriteFile(const std::string& aPath, const char* aText)
    {
        std::ofstream f(aPath);
        f << aText << "\n";
        f.close();
        if (!f) {
            iOk = false;
        }
    }

    bool iOk = false;
    std::string iRoot;
};

} // namespace

// ---- ParseDottedQuad ----

void test_parse_valid()
{
    uint32_t out = 0;
    ASSERT_TRUE(ParseDottedQuad("192.168.1.0", out));
    ASSERT_EQ(out, Ip(192, 168, 1, 0));
    ASSERT_TRUE(ParseDottedQuad("255.255.255.255", out));
    ASSERT_EQ(out, 0xffffffffu);
    // First octet in the low byte, independent of the Ip() helper.
    ASSERT_TRUE(ParseDottedQuad("1.2.3.4", out));
    ASSERT_EQ(out, 0x04030201u);
}

void test_parse_rejects_bad_input()
{
    uint32_t out = 0;
    ASSERT_TRUE(!ParseDottedQuad(nullptr, out));
    ASSERT_TRUE(!ParseDottedQuad("", out));
    ASSERT_TRUE(!ParseDottedQuad("192.168.1", out));
    ASSERT_TRUE(!ParseDottedQuad("192.168.1.256", out));
    ASSERT_TRUE(!ParseDottedQuad("192.168.1.0/24", out));
    ASSERT_TRUE(!ParseDottedQuad("192.168.1.0 ", out));
    ASSERT_TRUE(!ParseDottedQuad("eth0", out));
    ASSERT_TRUE(!ParseDottedQuad(" 192.168.1.0", out));
    ASSERT_TRUE(!ParseDottedQuad("+192.168.1.0", out));
    ASSERT_TRUE(!ParseDottedQuad("192. 168.1.0", out));
    ASSERT_TRUE(!ParseDottedQuad("-0.0.0.0", out));
    ASSERT_TRUE(!ParseDottedQuad("4294967488.168.1.0", out));
    ASSERT_TRUE(!ParseDottedQuad("1.2.3.4.5", out));
}

// ---- SelectAdapter ----

void test_select_first_physical()
{
    const std::vector<AdapterCandidate> c = {
        Cand(Ip(172, 17, 0, 1), Ip(172, 17, 0, 0), AdapterKind::kOther),
        Cand(Ip(192, 168, 1, 5), Ip(192, 168, 1, 0), AdapterKind::kPhysical),
        Cand(Ip(10, 0, 0, 5), Ip(10, 0, 0, 0), AdapterKind::kPhysical),
    };
    ASSERT_EQ(SelectAdapter(c, nullptr, 0), 1);
}

void test_select_physical_beats_stacked()
{
    const std::vector<AdapterCandidate> c = {
        Cand(Ip(10, 0, 0, 5), Ip(10, 0, 0, 0), AdapterKind::kStacked),
        Cand(Ip(192, 168, 1, 5), Ip(192, 168, 1, 0), AdapterKind::kPhysical),
    };
    ASSERT_EQ(SelectAdapter(c, nullptr, 0), 1);
}

void test_select_stacked_when_no_physical()
{
    const std::vector<AdapterCandidate> c = {
        Cand(Ip(172, 17, 0, 1), Ip(172, 17, 0, 0), AdapterKind::kOther),
        Cand(Ip(192, 168, 1, 5), Ip(192, 168, 1, 0), AdapterKind::kStacked),
    };
    ASSERT_EQ(SelectAdapter(c, nullptr, 0), 1);
}

void test_select_none_usable()
{
    const std::vector<AdapterCandidate> c = {
        Cand(Ip(172, 17, 0, 1), Ip(172, 17, 0, 0), AdapterKind::kOther),
    };
    ASSERT_EQ(SelectAdapter(c, nullptr, 0), -1);
    ASSERT_EQ(SelectAdapter({}, nullptr, 0), -1);
    // The current adapter going down with nothing to replace it.
    ASSERT_EQ(SelectAdapter(c, nullptr, Ip(172, 17, 0, 0)), -1);
}

void test_select_keeps_current_subnet()
{
    // A second physical adapter appearing earlier in the list must not move
    // a working setup.
    const std::vector<AdapterCandidate> c = {
        Cand(Ip(10, 0, 0, 5), Ip(10, 0, 0, 0), AdapterKind::kPhysical),
        Cand(Ip(192, 168, 1, 5), Ip(192, 168, 1, 0), AdapterKind::kPhysical),
    };
    ASSERT_EQ(SelectAdapter(c, nullptr, Ip(192, 168, 1, 0)), 1);
}

void test_select_keeps_current_stacked_subnet()
{
    const std::vector<AdapterCandidate> c = {
        Cand(Ip(10, 0, 0, 5), Ip(10, 0, 0, 0), AdapterKind::kPhysical),
        Cand(Ip(192, 168, 1, 5), Ip(192, 168, 1, 0), AdapterKind::kStacked),
    };
    ASSERT_EQ(SelectAdapter(c, nullptr, Ip(192, 168, 1, 0)), 1);
}

void test_select_current_subnet_skips_unusable_entry()
{
    const std::vector<AdapterCandidate> c = {
        Cand(Ip(10, 0, 0, 5), Ip(10, 0, 0, 0), AdapterKind::kPhysical),
        Cand(Ip(192, 168, 1, 5), Ip(192, 168, 1, 0), AdapterKind::kOther),
        Cand(Ip(192, 168, 1, 6), Ip(192, 168, 1, 0), AdapterKind::kPhysical),
    };
    ASSERT_EQ(SelectAdapter(c, nullptr, Ip(192, 168, 1, 0)), 2);
}

void test_select_leaves_current_when_down_or_gone()
{
    const std::vector<AdapterCandidate> down = {
        Cand(Ip(192, 168, 1, 5), Ip(192, 168, 1, 0), AdapterKind::kOther),
        Cand(Ip(10, 0, 0, 5), Ip(10, 0, 0, 0), AdapterKind::kPhysical),
    };
    ASSERT_EQ(SelectAdapter(down, nullptr, Ip(192, 168, 1, 0)), 1);

    const std::vector<AdapterCandidate> gone = {
        Cand(Ip(10, 0, 0, 5), Ip(10, 0, 0, 0), AdapterKind::kPhysical),
    };
    ASSERT_EQ(SelectAdapter(gone, nullptr, Ip(192, 168, 1, 0)), 0);
}

void test_select_pinned_by_subnet_or_address()
{
    const std::vector<AdapterCandidate> c = {
        Cand(Ip(192, 168, 1, 5), Ip(192, 168, 1, 0), AdapterKind::kPhysical),
        Cand(Ip(10, 8, 0, 2), Ip(10, 8, 0, 0), AdapterKind::kOther),
    };
    const uint32_t subnet = Ip(10, 8, 0, 0);
    const uint32_t address = Ip(10, 8, 0, 2);
    ASSERT_EQ(SelectAdapter(c, &subnet, 0), 1);
    ASSERT_EQ(SelectAdapter(c, &address, 0), 1);
    // The pin wins over the current subnet too.
    ASSERT_EQ(SelectAdapter(c, &subnet, Ip(192, 168, 1, 0)), 1);
}

void test_select_pinned_no_match_does_not_fall_back()
{
    const std::vector<AdapterCandidate> c = {
        Cand(Ip(192, 168, 1, 5), Ip(192, 168, 1, 0), AdapterKind::kPhysical),
    };
    const uint32_t pin = Ip(10, 8, 0, 0);
    ASSERT_EQ(SelectAdapter(c, &pin, Ip(192, 168, 1, 0)), -1);
}

// ---- ClassifyAdapter ----

void test_classify_from_sysfs()
{
    FakeSysNet sys;
    sys.Add("eth0", "up", true);
    sys.Add("eth1", "down", true);
    // Tunnels and loopback report "unknown" with the carrier up.
    sys.Add("wg0", "unknown", false, {}, "1");
    sys.Add("lo", "unknown", false, {}, "1");
    sys.Add("veth1", "up", false);
    sys.Add("docker0", "up", false, {"veth1"});
    sys.Add("enslaved", "up", true);
    sys.Add("br0", "up", false, {"enslaved"});
    sys.Add("br1", "down", false, {"enslaved"});
    sys.Add("eth0.10", "up", false, {"eth0"});
    sys.Add("bond0", "up", false, {"enslaved"});
    sys.Add("brbond", "up", false, {"veth1", "bond0"});
    sys.Add("nostate", nullptr, true);
    // bridge over bond over VLAN over NIC, and one level too many
    sys.Add("nic", "up", true);
    sys.Add("nic.10", "up", false, {"nic"});
    sys.Add("bond1", "up", false, {"nic.10"});
    sys.Add("br2", "up", false, {"bond1"});
    sys.Add("deep1", "up", false, {"br2"});
    sys.Add("deep2", "up", false, {"deep1"});
    // drivers that leave operstate "unknown": the carrier flag decides
    sys.Add("usb0", "unknown", true, {}, "1");
    sys.Add("usb1", "unknown", true, {}, "0");
    sys.Add("usb2", "unknown", true);
    sys.Add("dormant0", "dormant", true, {}, "1");
    ASSERT_TRUE(sys.Ok());

    const std::string& root = sys.Root();
    ASSERT_TRUE(ClassifyAdapter(root, "eth0") == AdapterKind::kPhysical);
    ASSERT_TRUE(ClassifyAdapter(root, "eth1") == AdapterKind::kOther);
    ASSERT_TRUE(ClassifyAdapter(root, "wg0") == AdapterKind::kOther);
    ASSERT_TRUE(ClassifyAdapter(root, "lo") == AdapterKind::kOther);
    ASSERT_TRUE(ClassifyAdapter(root, "veth1") == AdapterKind::kOther);
    ASSERT_TRUE(ClassifyAdapter(root, "docker0") == AdapterKind::kOther);
    ASSERT_TRUE(ClassifyAdapter(root, "br0") == AdapterKind::kStacked);
    ASSERT_TRUE(ClassifyAdapter(root, "br1") == AdapterKind::kOther);
    ASSERT_TRUE(ClassifyAdapter(root, "eth0.10") == AdapterKind::kStacked);
    ASSERT_TRUE(ClassifyAdapter(root, "bond0") == AdapterKind::kStacked);
    ASSERT_TRUE(ClassifyAdapter(root, "brbond") == AdapterKind::kStacked);
    ASSERT_TRUE(ClassifyAdapter(root, "nostate") == AdapterKind::kOther);
    ASSERT_TRUE(ClassifyAdapter(root, "missing") == AdapterKind::kOther);
    ASSERT_TRUE(ClassifyAdapter(root, "br2") == AdapterKind::kStacked);
    ASSERT_TRUE(ClassifyAdapter(root, "deep1") == AdapterKind::kStacked);
    ASSERT_TRUE(ClassifyAdapter(root, "deep2") == AdapterKind::kOther);
    ASSERT_TRUE(ClassifyAdapter(root, "usb0") == AdapterKind::kPhysical);
    ASSERT_TRUE(ClassifyAdapter(root, "usb1") == AdapterKind::kOther);
    ASSERT_TRUE(ClassifyAdapter(root, "usb2") == AdapterKind::kOther);
    ASSERT_TRUE(ClassifyAdapter(root, "dormant0") == AdapterKind::kOther);
}

void test_classify_rejects_odd_names()
{
    FakeSysNet sys;
    sys.Add("eth0", "up", true);
    sys.Add("x", "up", false);
    ASSERT_TRUE(sys.Ok());
    // The first four would resolve to eth0 without the guard.
    ASSERT_TRUE(ClassifyAdapter(sys.Root(), "x/../eth0") == AdapterKind::kOther);
    ASSERT_TRUE(ClassifyAdapter(sys.Root(), "eth0/../eth0") == AdapterKind::kOther);
    ASSERT_TRUE(ClassifyAdapter(sys.Root() + "/eth0", ".") == AdapterKind::kOther);
    ASSERT_TRUE(ClassifyAdapter(sys.Root() + "/x", "../eth0") == AdapterKind::kOther);
    ASSERT_TRUE(ClassifyAdapter(sys.Root() + "/x", "..") == AdapterKind::kOther);
    ASSERT_TRUE(ClassifyAdapter(sys.Root(), "") == AdapterKind::kOther);
}

void test_classify_survives_lower_loop()
{
    FakeSysNet sys;
    sys.Add("a", "up", false, {"b"});
    sys.Add("b", "up", false, {"a"});
    ASSERT_TRUE(sys.Ok());
    ASSERT_TRUE(ClassifyAdapter(sys.Root(), "a") == AdapterKind::kOther);
}

TEST_MAIN_BEGIN()
    RUN_TEST(test_parse_valid);
    RUN_TEST(test_parse_rejects_bad_input);
    RUN_TEST(test_select_first_physical);
    RUN_TEST(test_select_physical_beats_stacked);
    RUN_TEST(test_select_stacked_when_no_physical);
    RUN_TEST(test_select_none_usable);
    RUN_TEST(test_select_keeps_current_subnet);
    RUN_TEST(test_select_keeps_current_stacked_subnet);
    RUN_TEST(test_select_current_subnet_skips_unusable_entry);
    RUN_TEST(test_select_leaves_current_when_down_or_gone);
    RUN_TEST(test_select_pinned_by_subnet_or_address);
    RUN_TEST(test_select_pinned_no_match_does_not_fall_back);
    RUN_TEST(test_classify_from_sysfs);
    RUN_TEST(test_classify_rejects_odd_names);
    RUN_TEST(test_classify_survives_lower_loop);
TEST_MAIN_END()
